#include "auth_device.hpp"

#include <algorithm>
#include <array>

#include "config_per_interface.hpp"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "psa/crypto.h"

namespace auth {
namespace {

constexpr const char *kTag = "auth";
constexpr const char *kName = "auth.users";

constexpr const char *kTimeoutName = "auth.timeout";    /* seconds */

constexpr auto kItems = cfg::join_items(
    std::array{cfg::Item{.key = "users", .type = cfg::Type::Blob, .max = kMaxSavedBytes}},
    cfg::per_interface<"timeout", nexus::kFirstRadioInterface, nexus::kLastTelnetInterface>(
        {.type = cfg::Type::Int,
         .def_int = kDefaultIdleTimeout.count(),
         .min = 0,
         .max = kMaxIdleTimeout.count()}));

class ConfigStorage final : public AuthStorage {
public:
    std::vector<uint8_t> load() override
    {
        return cfg::store().get<cfg::Bytes>(kName).value_or(cfg::Bytes{});
    }
    bool save(const std::vector<uint8_t> &data) override
    {
        const auto result = cfg::store().set(kName, data);
        if (!result) {
            ESP_LOGE(kTag, "%s", result.error().message.c_str());
        }
        return result.has_value();
    }
    std::chrono::seconds load_timeout(nexus::InterfaceId interface) override
    {
        const auto name = cfg::interface_setting(kTimeoutName, interface);
        return std::chrono::seconds(
            cfg::store().get<int32_t>(name).value_or(kDefaultIdleTimeout.count()));
    }
    bool save_timeout(nexus::InterfaceId interface, std::chrono::seconds timeout) override
    {
        const auto name = cfg::interface_setting(kTimeoutName, interface);
        return cfg::store().set(name, static_cast<int32_t>(timeout.count())).has_value();
    }
};

/* salt, then SHA-256 of salt and password. A short numeric password can be
 * guessed from its hash, whatever the hash: this only avoids storing it. */
class PsaHasher final : public PasswordHasher {
public:
    std::string hash(std::string_view password) override
    {
        Salt salt;
        if (psa_generate_random(salt.data(), salt.size()) != PSA_SUCCESS) {
            return {};
        }
        return salted(salt, password);
    }
    bool matches(std::string_view password, std::string_view stored) override
    {
        Salt salt;
        if (stored.size() < salt.size()) {
            return false;
        }
        std::copy_n(stored.begin(), salt.size(), salt.begin());
        const std::string actual = salted(salt, password);
        if (actual.size() != stored.size()) {
            return false;
        }
        unsigned difference = 0;    /* same time wherever they differ */
        for (size_t i = 0; i < actual.size(); i++) {
            difference |= static_cast<unsigned char>(actual[i] ^ stored[i]);
        }
        return difference == 0;
    }

private:
    using Salt = std::array<uint8_t, 16>;

    static std::string salted(const Salt &salt, std::string_view password)
    {
        std::vector<uint8_t> input(salt.begin(), salt.end());
        input.insert(input.end(), password.begin(), password.end());
        std::array<uint8_t, 32> digest;
        size_t length = 0;
        if (psa_hash_compute(PSA_ALG_SHA_256, input.data(), input.size(), digest.data(),
                             digest.size(), &length) != PSA_SUCCESS) {
            return {};
        }
        std::string result(salt.begin(), salt.end());
        result.append(digest.begin(), digest.begin() + length);
        return result;
    }
};

}  // namespace

Auth &start()
{
    ESP_ERROR_CHECK(cfg::store().add_module({.name = "auth", .items = kItems}));
    if (psa_crypto_init() != PSA_SUCCESS) {
        ESP_LOGE(kTag, "Cannot start crypto: passwords will not work");
    }
    static ConfigStorage storage;
    static PsaHasher hasher;
    static Auth instance(
        hasher, [] { return std::chrono::milliseconds(esp_timer_get_time() / 1000); }, storage);
    return instance;
}

}  // namespace auth
