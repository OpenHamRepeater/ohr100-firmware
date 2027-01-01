#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>

#include "config_store.hpp"
#include "network.hpp"
#include "nexus.hpp"
#include "radio.hpp"
#include "timekeeping.hpp"

namespace cfg {
namespace {
std::map<std::string, std::string> values;
}

Store &store()
{
    static Store instance;
    return instance;
}

Result<std::string> Store::get_text(std::string_view name) const
{
    const auto it = values.find(std::string(name));
    if (it != values.end()) {
        return it->second;
    }
    if (name == "wifi.ap_mode") {
        return std::string("3");
    }
    if (name == "wifi.ap_password") {
        return std::string("openhamrepeater");
    }
    if (name == "wifi.ssid" || name == "wifi.password" || name == "wifi.ip" ||
        name == "wifi.netmask" || name == "wifi.gateway" || name == "wifi.dns" ||
        name == "time.ntp_server") {
        return std::string();
    }
    return std::unexpected(Error{1, "Unknown setting"});
}

Result<> Store::set_text(std::string_view name, std::string_view value)
{
    values[std::string(name)] = std::string(value);
    return {};
}

Result<> Store::reset(std::string_view name)
{
    values.erase(std::string(name));
    return {};
}
}  // namespace cfg

namespace net::radio {
Status test_status;

Status status()
{
    return test_status;
}

std::string test_ip, test_dns;
int test_prefix;

int station_prefix()
{
    return test_prefix;
}

std::string station_address()
{
    return test_ip;
}

std::string dns_address()
{
    return test_dns;
}
}  // namespace net::radio

namespace {
struct TestLock final : nexus::ExecutionLock {
    std::timed_mutex mutex;
    bool try_lock_for(std::chrono::milliseconds timeout) override
    {
        return mutex.try_lock_for(timeout);
    }
    void unlock() override { mutex.unlock(); }
};

struct AllowAll final : nexus::Authorizer {
    bool may_run(nexus::InterfaceId, nexus::CommandId) override { return true; }
};
}  // namespace

int main()
{
    nexus::CommandRegistry registry;
    if (!net::register_cli_commands(registry)) {
        return 1;
    }
    TestLock lock;
    AllowAll authorizer;
    nexus::Nexus nexus(4, registry, lock, authorizer);
    const auto run = [&](std::string_view line) {
        return nexus.submit_cli(line);
    };

    auto result = run("wifi set ap_mode 2");
    if (!result.ok() || result.message != "OK\n") return 2;
    result = run("wifi get ap_mode");
    if (!result.ok() || result.message != "OK 2\n") return 3;
    result = run("wifi set ssid office repeater");
    if (!result.ok()) return 4;
    result = run("wifi get ssid");
    if (!result.ok() || result.message != "OK office repeater\n") return 5;
    result = run("wifi reset ap_mode");
    if (!result.ok()) return 6;
    result = run("wifi get ap_mode");
    if (!result.ok() || result.message != "OK 3\n") return 7;
    result = run("wifi set missing nope");
    if (result.errorCode != static_cast<uint8_t>(nexus::ErrorCode::InvalidArgument)) return 8;
    result = run("wifi help");
    if (!result.ok() || result.message.find("wifi get") == std::string::npos) return 9;

    net::radio::test_status.ap_enabled = true;
    net::radio::test_status.station_enabled = true;
    net::radio::test_status.station_connected = true;
    net::radio::test_status.rssi = -53;
    if (!cfg::store().set_text(net::kSsid, "test \"station\"")) return 10;
    result = run("wifi status");
    if (!result.ok() || result.message.find("Mode: AP + Station") == std::string::npos ||
        result.message.find("RSSI: -53 dBm") == std::string::npos) return 10;
    result = run("wifi status --json");
    if (!result.ok() || result.message !=
        "{\"mode\":\"AP + Station\",\"rssi\":-53,"
        "\"connected_station_ssid\":\"test \\\"station\\\"\"}\n") return 11;
    result = run("wifi status --bad");
    if (result.errorCode != static_cast<uint8_t>(nexus::ErrorCode::InvalidArgument)) return 12;

    nexus::Nexus radio(1, registry, lock, authorizer);
    result = radio.submit_cli("wifi get ap_mode");
    if (result.errorCode != static_cast<uint8_t>(nexus::ErrorCode::InvalidState)) return 13;

    result = run("network status");
    if (!result.ok() || result.message !=
        "Connection mode: none\nIP address: none\nDNS server: none\nNTP server: none\n") return 14;
    net::radio::test_ip = "192.168.1.50";
    net::radio::test_dns = "192.168.1.1";
    net::radio::test_prefix = 24;
    if (!cfg::store().set_text(timekeeping::kNtpServer, "192.0.2.10")) return 15;
    result = run("network status");
    if (!result.ok() || result.message !=
        "Connection mode: wifi\nIP address: 192.168.1.50/24\nDNS server: 192.168.1.1\n"
        "NTP server: 192.0.2.10\n") return 15;
    result = run("network status --json");
    if (!result.ok() || result.message !=
        "{\"connection_mode\":\"wifi\",\"ip\":\"192.168.1.50\",\"netmask\":24,"
        "\"dns_server\":\"192.168.1.1\",\"ntp_server\":\"192.0.2.10\"}\n") return 16;

    /* Not connected: no stray "/", and still valid JSON. */
    net::radio::test_ip = "";
    result = run("network status --json");
    if (!result.ok() || result.message !=
        "{\"connection_mode\":null,\"ip\":null,\"netmask\":null,"
        "\"dns_server\":null,\"ntp_server\":\"192.0.2.10\"}\n") return 17;

    std::puts("Wi-Fi CLI test passed");
    return 0;
}
