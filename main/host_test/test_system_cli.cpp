#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "freertos/task.h"
#include "nexus.hpp"
#include "system_cli.hpp"

namespace {

const TaskStatus_t kTasks[] = {
    {"main", eRunning, 5, 128},
    {"network", eBlocked, 4, 96},
};

const esp_partition_t kPartitions[] = {
    {ESP_PARTITION_SUBTYPE_APP_OTA_0},
    {ESP_PARTITION_SUBTYPE_APP_OTA_1},
};

}  // namespace

UBaseType_t uxTaskGetNumberOfTasks()
{
    return 2;
}

UBaseType_t uxTaskGetSystemState(TaskStatus_t *tasks, UBaseType_t capacity,
                                 uint32_t *total_runtime)
{
    if (total_runtime) {
        *total_runtime = 0;
    }
    const UBaseType_t count = std::min<UBaseType_t>(capacity, 2);
    std::copy_n(kTasks, count, tasks);
    return count;
}

size_t heap_caps_get_total_size(uint32_t capabilities)
{
    return (capabilities & MALLOC_CAP_INTERNAL) ? 1000 : 2000;
}

size_t heap_caps_get_free_size(uint32_t capabilities)
{
    return (capabilities & MALLOC_CAP_INTERNAL) ? 400 : 900;
}

const esp_partition_t *esp_partition_find_first(int, esp_partition_subtype_t subtype,
                                                const char *)
{
    if (subtype == kPartitions[0].subtype) {
        return &kPartitions[0];
    }
    if (subtype == kPartitions[1].subtype) {
        return &kPartitions[1];
    }
    return nullptr;
}

const esp_partition_t *esp_ota_get_running_partition()
{
    return &kPartitions[0];
}

esp_err_t esp_ota_get_partition_description(const esp_partition_t *partition,
                                             esp_app_desc_t *description)
{
    std::memset(description, 0, sizeof(*description));
    if (partition->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) {
        std::strcpy(description->version, "1.2.3");
        std::strcpy(description->date, "Dec 30 2026");
        std::strcpy(description->time, "00:34:00");
        return ESP_OK;
    }
    if (partition->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) {
        std::strcpy(description->version, "1.2.2");
        std::strcpy(description->date, "Dec 29 2026");
        std::strcpy(description->time, "23:15:42");
        return ESP_OK;
    }
    return 1;
}

namespace {

struct TestLock final : nexus::ExecutionLock {
    std::timed_mutex mutex;

    bool try_lock_for(std::chrono::milliseconds timeout) override
    {
        return mutex.try_lock_for(timeout);
    }

    void unlock() override
    {
        mutex.unlock();
    }
};

struct DenyAll final : nexus::Authorizer {
    bool may_run(nexus::InterfaceId, nexus::CommandId) override
    {
        return false;
    }
};

}  // namespace

int main()
{
    nexus::CommandRegistry registry;
    if (!system_cli::register_commands(registry)) {
        return 1;
    }

    TestLock lock;
    DenyAll authorizer;
    nexus::Nexus cli(4, registry, lock, authorizer);
    const auto run = [&](std::string_view command) {
        return cli.submit_cli(command, [] {
            return nexus::CommandResult::failure(nexus::ErrorCode::UnknownCommand, "fallback");
        });
    };

    auto result = run("ps");
    if (!result.ok() ||
        result.message.find("Internal RAM: 600 (60%) used") == std::string::npos ||
        result.message.find("PSRAM: 1100 (55%) used") == std::string::npos ||
        result.message.find("main | Running | 5 | 128") == std::string::npos ||
        result.message.find("Min Free Stack (bytes)") == std::string::npos) {
        return 2;
    }

    result = run("ps --json");
    if (!result.ok() ||
        result.message.find("\"used_percent\":60") == std::string::npos ||
        result.message.find("\"used_percent\":55") == std::string::npos ||
        result.message.find("\"stack_min_free_bytes\":128") == std::string::npos) {
        return 3;
    }

    result = run("ota status");
    if (!result.ok() ||
        result.message.find("ota_0 compile timestamp: Dec 30 2026 00:34:00 UTC") == std::string::npos ||
        result.message.find("ota_1 compile timestamp: Dec 29 2026 23:15:42 UTC") == std::string::npos) {
        return 4;
    }

    result = run("ota status --json");
    if (!result.ok() ||
        result.message.find("\"ota_0_compile_timestamp\":\"Dec 30 2026 00:34:00\"") == std::string::npos ||
        result.message.find("\"ota_1_compile_timestamp\":\"Dec 29 2026 23:15:42\"") == std::string::npos) {
        return 5;
    }

    std::puts("System CLI test passed");
    return 0;
}
