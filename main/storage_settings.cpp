#include "storage_settings.hpp"

#include "config_store.hpp"
#include "sd_log.hpp"

namespace storage {
namespace {

constexpr cfg::Item kItems[] = {
    {.id = kSdLog, .key = "sd_log", .type = cfg::Type::Bool, .def_int = 0},
};

void apply()
{
    sd::log_set_enabled(cfg::store().get<bool>(kSdLog).value());
}

}  // namespace

esp_err_t start()
{
    const esp_err_t err = cfg::store().add({.name = "storage", .items = kItems, .on_change = apply});
    if (err == ESP_OK) {
        apply();
    }
    return err;
}

}  // namespace storage
