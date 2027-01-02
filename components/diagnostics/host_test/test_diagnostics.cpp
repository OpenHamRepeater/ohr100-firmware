/* Runs on a PC. See tests/unit/test_diagnostics_host.py. */
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "diagnostics.hpp"
#include "esp_partition.h"
#include "log_forward.hpp"
#include "log_line.hpp"
#include "nexus.hpp"
#include "storage.hpp"

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

/* Fake flash: a partition that is not a whole number of chunks long. */
static std::vector<uint8_t> flash(10000, 0xff);
static esp_partition_t partition{10000};
static bool mounted = true;

const esp_partition_t *esp_partition_find_first(int, int, const char *) { return &partition; }

esp_err_t esp_partition_read(const esp_partition_t *, size_t offset, void *out, size_t size)
{
    CHECK(offset + size <= flash.size());
    std::memcpy(out, flash.data() + offset, size);
    return ESP_OK;
}

/* Fake card: files in the current directory. */
namespace storage {
bool available() { return mounted; }
FILE *open_file(std::string_view path, const char *mode)
{
    return std::fopen(std::string(path).c_str(), mode);
}
esp_err_t close_file(FILE *file) { return std::fclose(file) == 0 ? ESP_OK : ESP_FAIL; }
}  // namespace storage

/* Records what the commands ask of the forwarder. */
static std::string disk_path, udp_host;
static uint16_t udp_port;

namespace diagnostics {
esp_err_t set_disk_log(std::string_view path)
{
    if (!path.empty() && !mounted) {
        return ESP_ERR_INVALID_STATE;
    }
    disk_path = path;
    return ESP_OK;
}
esp_err_t set_udp_log(std::string_view host, uint16_t port)
{
    udp_host = host;
    udp_port = port;
    return ESP_OK;
}
}  // namespace diagnostics

struct TestLock final : nexus::ExecutionLock {
    bool try_lock_for(std::chrono::milliseconds) override { return true; }
    void unlock() override {}
};

struct AllowAll final : nexus::Authorizer {
    bool may_run(nexus::InterfaceId, nexus::CommandId) override { return true; }
};

static std::vector<uint8_t> contents(const char *path)
{
    std::vector<uint8_t> data;
    if (FILE *file = std::fopen(path, "rb")) {
        for (int c; (c = std::fgetc(file)) != EOF;) {
            data.push_back(static_cast<uint8_t>(c));
        }
        std::fclose(file);
    }
    return data;
}

static void test_commands()
{
    nexus::CommandRegistry registry;
    CHECK(diagnostics::register_cli_commands(registry));
    TestLock lock;
    AllowAll auth;
    nexus::Nexus nexus(4, registry, lock, auth);
    const auto run = [&](std::string_view line) {
        const auto result = nexus.submit_cli(line);
        return (result.ok() ? "" : "ERR ") + result.message;
    };

    CHECK(run("debug save-coredump") == "ERR Usage: debug save-coredump <filepath>");
    CHECK(run("debug save-coredump none.bin") == "ERR No core dump is stored");
    CHECK(contents("none.bin").empty());
    for (size_t i = 0; i < flash.size(); i++) {
        flash[i] = static_cast<uint8_t>(i % 251);
    }
    CHECK(run("debug save-coredump  my core.bin ") == "OK saved\n");
    CHECK(contents("my core.bin") == flash);
    CHECK(run("debug save-coredump no/such/dir") == "ERR Cannot write file");
    mounted = false;
    CHECK(run("debug save-coredump x") == "ERR SD card is not mounted");
    CHECK(run("debug log-to-disk x") == "ERR SD card is not mounted");
    mounted = true;

    CHECK(run("debug log-to-disk logs/my log.txt") == "OK disk logging on\n");
    CHECK(disk_path == "logs/my log.txt");
    CHECK(run("debug log-to-disk") == "OK disk logging off\n" && disk_path.empty());

    CHECK(run("debug log-to-udp  logs.example.com\t5514") == "OK UDP logging on\n");
    CHECK(udp_host == "logs.example.com" && udp_port == 5514);
    CHECK(run("debug log-to-udp 192.168.1.255 65535") == "OK UDP logging on\n");
    for (const char *bad : {"a_b 5", "999.1.1.1 5", "host 0", "host 65536", "host -1",
                            "host 5x", "host 5 6"}) {
        CHECK(run(std::string("debug log-to-udp ") + bad).starts_with("ERR "));
        CHECK(udp_host == "192.168.1.255" && udp_port == 65535);     /* unchanged */
    }
    for (const char *off : {"debug log-to-udp", "debug log-to-udp host",
                            "debug log-to-udp 5514"}) {
        udp_port = 1;
        CHECK(run(off) == "OK UDP logging off\n" && udp_port == 0 && udp_host.empty());
    }
    CHECK(run("debug log-to-udpx a 1").starts_with("ERR Unknown"));
    CHECK(run("debug log-to-diskx").starts_with("ERR Unknown"));
}

static void test_line_assembler()
{
    diagnostics::LineAssembler assembler;
    std::vector<std::string> lines;
    const auto feed = [&](std::string_view text) {
        assembler.feed(text, [&](std::string_view line) { lines.emplace_back(line); });
    };

    /* In pieces, with colour codes split between them. */
    feed("\x1b[0;3");
    feed("2mI (1) wifi:");
    CHECK(lines.empty());
    feed("connected\x1b[0m\r\n\nsecond\nthi");
    CHECK((lines == std::vector<std::string>{"I (1) wifi:connected\n", "second\n"}));
    lines.clear();
    feed("rd\n");
    CHECK(lines == std::vector<std::string>{"third\n"});

    lines.clear();
    feed(std::string(diagnostics::kMaxLogLine + 10, 'x') + "\n");
    CHECK(lines.size() == 2 && lines[0].size() == diagnostics::kMaxLogLine);
    CHECK(lines[1] == std::string(11, 'x') + "\n");
}

int main()
{
    test_commands();
    test_line_assembler();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
