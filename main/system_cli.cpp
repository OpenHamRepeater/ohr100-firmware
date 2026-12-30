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
    size_t used; // TODO remove from struct and just calculate when needed or make this a calculated field
};

HeapUse heap_use(uint32_t capabilities)
{
    const size_t total = heap_caps_get_total_size(capabilities);
    const size_t free = heap_caps_get_free_size(capabilities);
    return {total, free, total >= free ? total - free : 0};
}

std::string memory_json(const HeapUse &memory)
{
    return "{\"total_bytes\":" + std::to_string(memory.total) +
           ",\"used_bytes\":" + std::to_string(memory.used) +
           ",\"free_bytes\":" + std::to_string(memory.free) + "}";
}

CommandResult ps_command(nexus::InterfaceId, std::string_view args)
{
    bool json = false;
    if (!nexus::cli::parse_json_option(args, json)) {
        return invalid("Usage: ps [--json]");
    }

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
                      ",\"stack_high_watermark\":" +
                      std::to_string(task.usStackHighWaterMark) + "}";
        }
        output += "]}\n";
        return CommandResult::success(std::move(output));
    }

    std::string output =
        "Tasks: " + std::to_string(count) +
        "\nInternal RAM: " + std::to_string(internal.used) + " used / " +
            std::to_string(internal.total) + " bytes total (" +
            std::to_string(internal.free) + " free)"+
        "\nPSRAM: " + std::to_string(psram.used) + " used / " + std::to_string(psram.total) +
            " bytes total (" + std::to_string(psram.free) + " free)\n\n";
    // TODO can this get padded so the table is aligned?
    output += "Task | State | Priority | Stack HWM\n";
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

std::optional<std::string> partition_version(const esp_partition_t *partition)
{
    if (!partition) {
        return std::nullopt;
    }
    esp_app_desc_t description = {};
    if (esp_ota_get_partition_description(partition, &description) != ESP_OK) {
        return std::nullopt;
    }
    return std::string(description.version,
                       strnlen(description.version, sizeof(description.version)));
}

CommandResult ota_status_command(nexus::InterfaceId, std::string_view args)
{
    bool json = false;
    if (!nexus::cli::parse_json_option(args, json)) {
        return invalid("Usage: ota status [--json]");
    }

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

    const std::optional<std::string> version0 = partition_version(ota0);
    const std::optional<std::string> version1 = partition_version(ota1);
    if (json) {
        return CommandResult::success(
            "{\"running_slot\":" + nexus::cli::json_quote(running_slot) +
            ",\"ota_0_version\":" +
            (version0 ? nexus::cli::json_quote(*version0) : "null") +
            ",\"ota_1_version\":" +
            (version1 ? nexus::cli::json_quote(*version1) : "null") + "}\n");
    }

    return CommandResult::success(
        "Running slot: " + std::string(running_slot) +
        "\nota_0 version: " + (version0 ? *version0 : "not installed") +
        "\nota_1 version: " + (version1 ? *version1 : "not installed") + "\n");
}

}  // namespace

bool register_commands(nexus::CommandRegistry &registry)
{
    bool ok = true;
    ok &= registry.add_cli("ps", ps_command) == nexus::CliRegisterError::None;
    ok &= registry.add_cli("ota status", ota_status_command) == nexus::CliRegisterError::None;
    return ok;
}

}  // namespace system_cli
