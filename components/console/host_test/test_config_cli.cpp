/* Runs on a PC. See tests/unit/test_console_host.py. */
#include <cstdio>
#include <map>

#include "config_cli.hpp"
#include "config_store.hpp"
#include "storage.hpp"

using namespace nexus;

namespace cfg {
namespace {
std::map<std::string, std::string, std::less<>> values{{"wifi.channel", "6"}};
}

Store &store()
{
    static Store instance;
    return instance;
}

Result<std::string> Store::get_text(std::string_view name) const
{
    const auto it = values.find(name);
    if (it == values.end()) {
        return std::unexpected(Error{1, "Unknown setting"});
    }
    return it->second;
}

Result<> Store::set_text(std::string_view name, std::string_view value)
{
    values[std::string(name)] = std::string(value);
    return {};
}

Result<> Store::apply(std::span<const Change> changes)
{
    for (const Change &change : changes) {
        values.erase(change.name);    /* only reset gets here */
    }
    return {};
}

Result<std::string> Store::export_json(std::optional<std::string_view> module) const
{
    return "{" + std::string(module.value_or("all")) + "}";
}

std::vector<std::string> Store::list(std::optional<std::string_view> module) const
{
    if (module && *module != "wifi") {
        return {};
    }
    return {"wifi.channel int"};
}

Result<> Store::import_json(const std::string &)
{
    return {};
}
}  // namespace cfg

namespace storage {
namespace {
std::map<std::string, std::string, std::less<>> files;
}
esp_err_t write_file(std::string_view path, const void *data, size_t size)
{
    files[std::string(path)] = std::string(static_cast<const char *>(data), size);
    return ESP_OK;
}
esp_err_t read_file(std::string_view path, std::vector<uint8_t> &out, size_t)
{
    const auto it = files.find(path);
    if (it == files.end()) {
        return ESP_ERR_NOT_FOUND;
    }
    out.assign(it->second.begin(), it->second.end());
    return ESP_OK;
}
}  // namespace storage

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

struct NoLock final : ExecutionLock {
    bool try_lock_for(std::chrono::milliseconds) override { return true; }
    void unlock() override {}
};

struct Granted final : Authorizer {
    bool write = true;
    bool may_run(InterfaceId, CommandId id) override
    {
        return id == permission::kCliRead || (write && id == permission::kCliWrite);
    }
};

int main()
{
    CommandRegistry registry;
    CHECK(console::register_cli_commands(registry));
    NoLock lock;
    Granted auth;
    Nexus uart(kUartInterface, registry, lock, auth);
    const auto run = [&](std::string_view line) { return uart.submit_cli(line); };

    CHECK(run("config get wifi.channel").message == "OK 6\n");
    CHECK(run("config save my cfg.json").ok());
    CHECK(storage::files.at("my cfg.json") == "{all}");
    CHECK(run("config load my cfg.json").message == "OK loaded\n");
    CHECK(!run("config load missing.json").ok());
    CHECK(!run("config save").ok() && !run("config load").ok());
    CHECK(run("config set wifi.ssid my home net").message == "OK\n");
    CHECK(run("config get wifi.ssid").message == "OK my home net\n");
    CHECK(run("config reset wifi.ssid").message == "OK\n");
    CHECK(!run("config get wifi.ssid").ok());
    CHECK(run("config export").message == "{all}\n");
    CHECK(run("config export wifi").message == "{wifi}\n");
    CHECK(run("config list").message == "wifi.channel int\n");
    CHECK(run("config list wifi").ok() && !run("config list nope").ok());
    for (const char *bad : {"config get", "config get a b", "config set", "config set name",
                            "config reset", "config getx", "config bogus", "configx",
                            "get wifi.channel", "set wifi.channel 1", "export"}) {
        CHECK(!run(bad).ok());
    }
    CHECK(run("config").message == run("config help").message);
    CHECK(run("config help").message.find("config import\n") != std::string::npos);

    auth.write = false;
    CHECK(run("config get wifi.channel").ok() && run("config export").ok());
    CHECK(run("config help").ok());
    for (const char *write : {"config set wifi.channel 1", "config reset wifi.channel"}) {
        CHECK(run(write).errorCode == static_cast<uint8_t>(ErrorCode::NotAuthorized));
    }

    console::ConfigImport import;
    CHECK(import.import_json("{}") == "OK imported\n");

    std::printf("%d failures\n", failures);
    return failures != 0;
}
