#include "system_cli.hpp"

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cli_output.hpp"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace system_cli {
namespace {

using nexus::CommandResult;
using nexus::ErrorCode;

CommandResult invalid(std::string message)
{
    return CommandResult::failure(ErrorCode::InvalidArgument, std::move(message));
}

const char *task_state_name(eTaskState state)
{
    switch (state) {
    case eRunning:   return "Running";
    case eReady:     return "Ready";
    case eBlocked:   return "Blocked";
    case eSuspended: return "Suspended";
    case eDeleted:   return "Deleted";
    case eInvalid:   return "Invalid";
    }
    return "Unknown";
}

struct HeapUse {
    size_t total;
    size_t free;

    size_t used() const
    {
        return total >= free ? total - free : 0;
    }

    unsigned used_percent() const
    {
        return total == 0 ? 0 : static_cast<unsigned>((used() * 100) / total);
    }
};

HeapUse heap_use(uint32_t capabilities)
{
    const size_t total = heap_caps_get_total_size(capabilities);
    const size_t free = heap_caps_get_free_size(capabilities);
    return {total, free};
}

std::string memory_json(const HeapUse &memory)
{
    return "{\"total_bytes\":" + std::to_string(memory.total) +
           ",\"used_bytes\":" + std::to_string(memory.used()) +
           ",\"used_percent\":" + std::to_string(memory.used_percent()) +
           ",\"free_bytes\":" + std::to_string(memory.free) + "}";
}

CommandResult ps_command(nexus::InterfaceId, std::string_view args)
{
    const auto json_option = nexus::cli::parse_json_option(args);
    if (!json_option) {
        return invalid("Usage: ps [--json]");
    }
    const bool json = *json_option;

    const HeapUse internal = heap_use(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const HeapUse psram = heap_use(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const UBaseType_t capacity = uxTaskGetNumberOfTasks() + 4;
    std::vector<TaskStatus_t> tasks(capacity);
    const UBaseType_t count = uxTaskGetSystemState(
        tasks.data(), static_cast<UBaseType_t>(tasks.size()), nullptr);
    tasks.resize(count);

    if (json) {
        std::string output = "{\"task_count\":" + std::to_string(count) +
                             ",\"internal_ram\":" + memory_json(internal) +
                             ",\"psram\":" + memory_json(psram) +
                             ",\"tasks\":[";
        for (size_t i = 0; i < tasks.size(); ++i) {
            const TaskStatus_t &task = tasks[i];
            if (i != 0) {
                output += ',';
            }
            output += "{\"name\":" + nexus::cli::json_quote(task.pcTaskName) +
                      ",\"state\":" + nexus::cli::json_quote(task_state_name(task.eCurrentState)) +
                      ",\"priority\":" + std::to_string(task.uxCurrentPriority) +
                      ",\"stack_min_free_bytes\":" +
                      std::to_string(task.usStackHighWaterMark) + "}";
        }
        output += "]}\n";
        return CommandResult::success(std::move(output));
    }

    std::string output =
        "Tasks: " + std::to_string(count) +
        "\nInternal RAM: " + std::to_string(internal.used()) + " (" +
            std::to_string(internal.used_percent()) + "%) used / " +
            std::to_string(internal.total) + " bytes total (" +
            std::to_string(internal.free) + " free)" +
        "\nPSRAM: " + std::to_string(psram.used()) + " (" +
            std::to_string(psram.used_percent()) + "%) used / " +
            std::to_string(psram.total) + " bytes total (" +
            std::to_string(psram.free) + " free)\n\n";
    output += "Task | State | Priority | Min Free Stack (bytes)\n";
    for (const TaskStatus_t &task : tasks) {
        output += std::string(task.pcTaskName) + " | " + task_state_name(task.eCurrentState) +
                  " | " + std::to_string(task.uxCurrentPriority) + " | " +
                  std::to_string(task.usStackHighWaterMark) + "\n";
    }
    return CommandResult::success(std::move(output));
}

const esp_partition_t *ota_slot(esp_partition_subtype_t subtype)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, nullptr);
}

struct AppInfo {
    std::string version;
    std::string compile_timestamp;
};

std::optional<AppInfo> partition_info(const esp_partition_t *partition)
{
    if (!partition) {
        return std::nullopt;
    }
    esp_app_desc_t description = {};
    if (esp_ota_get_partition_description(partition, &description) != ESP_OK) {
        return std::nullopt;
    }

    const std::string date(description.date,
                           strnlen(description.date, sizeof(description.date)));
    const std::string time(description.time,
                           strnlen(description.time, sizeof(description.time)));
    return AppInfo{
        .version = std::string(description.version,
                               strnlen(description.version, sizeof(description.version))),
        .compile_timestamp = date.empty() || time.empty() ? "" : date + " " + time,
    };
}

CommandResult ota_status_command(nexus::InterfaceId, std::string_view args)
{
    const auto json_option = nexus::cli::parse_json_option(args);
    if (!json_option) {
        return invalid("Usage: ota status [--json]");
    }
    const bool json = *json_option;

    const esp_partition_t *ota0 = ota_slot(ESP_PARTITION_SUBTYPE_APP_OTA_0);
    const esp_partition_t *ota1 = ota_slot(ESP_PARTITION_SUBTYPE_APP_OTA_1);
    const esp_partition_t *running = esp_ota_get_running_partition();
    const char *running_slot = "unknown";
    if (running && running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) {
        running_slot = "ota_0";
    } else if (running && running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) {
        running_slot = "ota_1";
    } else if (running && running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        running_slot = "factory";
    }

    const std::optional<AppInfo> info0 = partition_info(ota0);
    const std::optional<AppInfo> info1 = partition_info(ota1);
    if (json) {
        const auto json_value = [](const std::optional<std::string> &value) {
            return value ? nexus::cli::json_quote(*value) : std::string("null");
        };
        const std::optional<std::string> version0 =
            info0 ? std::optional<std::string>(info0->version) : std::nullopt;
        const std::optional<std::string> version1 =
            info1 ? std::optional<std::string>(info1->version) : std::nullopt;
        const std::optional<std::string> timestamp0 =
            info0 && !info0->compile_timestamp.empty()
                ? std::optional<std::string>(info0->compile_timestamp) : std::nullopt;
        const std::optional<std::string> timestamp1 =
            info1 && !info1->compile_timestamp.empty()
                ? std::optional<std::string>(info1->compile_timestamp) : std::nullopt;
        return CommandResult::success(
            "{\"running_slot\":" + nexus::cli::json_quote(running_slot) +
            ",\"ota_0_version\":" + json_value(version0) +
            ",\"ota_0_compile_timestamp\":" + json_value(timestamp0) +
            ",\"ota_1_version\":" + json_value(version1) +
            ",\"ota_1_compile_timestamp\":" + json_value(timestamp1) + "}\n");
    }

    return CommandResult::success(
        "Running slot: " + std::string(running_slot) +
        "\nota_0 version: " + (info0 ? info0->version : "not installed") +
        "\nota_0 compile timestamp: " +
            (info0 ? (info0->compile_timestamp.empty() ? "unknown" : info0->compile_timestamp)
                   : "not installed") +
        " UTC\nota_1 version: " + (info1 ? info1->version : "not installed") +
        "\nota_1 compile timestamp: " +
            (info1 ? (info1->compile_timestamp.empty() ? "unknown" : info1->compile_timestamp)
                   : "not installed") + " UTC\n");
}

}  // namespace

bool register_cli_commands(nexus::CommandRegistry &registry)
{
    bool ok = true;
    ok &= registry.add_cli("ps", ps_command, {"ps [--json]"},
                           nexus::permission::kCliRead) == nexus::CliRegisterError::None;
    ok &= registry.add_cli("ota status", ota_status_command,
                           {"ota status [--json]"},
                           nexus::permission::kCliRead) == nexus::CliRegisterError::None;
    return ok;
}

}  // namespace system_cli
