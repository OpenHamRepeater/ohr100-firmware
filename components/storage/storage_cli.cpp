#include "storage.hpp"

#include <string>
#include <string_view>

#include "cli_output.hpp"
#include "nvs.h"

namespace storage {
namespace {
using nexus::CommandResult;
using nexus::ErrorCode;

CommandResult invalid(std::string message)
{
    return CommandResult::failure(ErrorCode::InvalidArgument, std::move(message));
}

CommandResult mount_command(nexus::InterfaceId, std::string_view args)
{
    if (!nexus::cli::trim(args).empty()) return invalid("Usage: mount");
    const esp_err_t err = mount();
    if (err != ESP_OK) {
        return CommandResult::failure(ErrorCode::InvalidArgument,
            "Unable to mount SD card: " + std::string(esp_err_to_name(err)));
    }
    return CommandResult::success("SD card mounted at /sdcard\n");
}

CommandResult umount_command(nexus::InterfaceId, std::string_view args)
{
    if (!nexus::cli::trim(args).empty()) return invalid("Usage: umount");
    const esp_err_t err = unmount();
    if (err == ESP_ERR_INVALID_STATE) {
        return CommandResult::failure(ErrorCode::InvalidArgument,
            "Cannot unmount: SD card is not mounted or file streams are still open");
    }
    if (err != ESP_OK) {
        return CommandResult::failure(ErrorCode::InvalidArgument,
            "Unable to unmount SD card: " + std::string(esp_err_to_name(err)));
    }
    return CommandResult::success("SD card unmounted\n");
}

CommandResult lsblk_command(nexus::InterfaceId, std::string_view args)
{
    bool json = false;
    if (!nexus::cli::parse_json_option(args, json)) return invalid("Usage: lsblk [--json]");

    const Space sd = sd_space();
    nvs_stats_t nvs{};
    const esp_err_t nvs_err = nvs_get_stats(nullptr, &nvs);
    const uint64_t nvs_total = nvs_err == ESP_OK
        ? static_cast<uint64_t>(nvs.total_entries) : 0;
    if (json) {
        std::string out = "{\"sd\":{\"mounted\":";
        out += sd.mounted ? "true" : "false";
        out += ",\"total_bytes\":" + std::to_string(sd.total_bytes) +
               ",\"free_bytes\":" + std::to_string(sd.free_bytes) +
               ",\"used_bytes\":" + std::to_string(sd.total_bytes >= sd.free_bytes
                   ? sd.total_bytes - sd.free_bytes : 0) + "},\"nvs\":{\"available\":";
        out += nvs_err == ESP_OK ? "true" : "false";
        out += ",\"total_entries\":" + std::to_string(nvs_total) +
               ",\"used_entries\":" + std::to_string(nvs.used_entries) +
               ",\"free_entries\":" + std::to_string(nvs.free_entries) + "}}\n";
        return CommandResult::success(std::move(out));
    }
    std::string out = "Device | Used | Free | Total\n";
    out += "SD card | " + std::to_string(sd.total_bytes >= sd.free_bytes
        ? sd.total_bytes - sd.free_bytes : 0) + " bytes | " +
        std::to_string(sd.free_bytes) + " bytes | " +
        std::to_string(sd.total_bytes) + " bytes";
    if (!sd.mounted) out += " (not mounted / not configured)";
    out += "\n";
    out += "NVS | " + std::to_string(nvs.used_entries) + " entries | " +
        std::to_string(nvs.free_entries) + " entries | " +
        std::to_string(nvs_total) + " entries";
    if (nvs_err != ESP_OK) out += " (unavailable)";
    out += "\n";
    return CommandResult::success(std::move(out));
}

CommandResult ls_command(nexus::InterfaceId, std::string_view args)
{
    args = nexus::cli::trim(args);
    bool json = false;
    if (args == "--json") {
        json = true;
        args = {};
    } else if (args.ends_with(" --json")) {
        json = true;
        args = nexus::cli::trim(args.substr(0, args.size() - 7));
    }
    if (args.find("--") != std::string_view::npos) return invalid("Usage: ls [path] [--json]");
    std::vector<Entry> entries;
    const esp_err_t err = list(args, entries);
    if (err != ESP_OK) {
        return CommandResult::failure(ErrorCode::InvalidArgument,
            err == ESP_ERR_INVALID_STATE ? "SD card is not mounted" :
            err == ESP_ERR_NOT_FOUND ? "Directory not found" : "Cannot list directory");
    }
    if (json) {
        std::string out = "{\"path\":" + nexus::cli::json_quote(args) + ",\"entries\":[";
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i) out += ',';
            out += "{\"name\":" + nexus::cli::json_quote(entries[i].name) +
                   ",\"type\":" + nexus::cli::json_quote(entries[i].directory ? "directory" : "file") +
                   ",\"size_bytes\":" + std::to_string(entries[i].size_bytes) + "}";
        }
        out += "]}\n";
        return CommandResult::success(std::move(out));
    }
    std::string out = args.empty() ? "/ (SD card root)\n" : std::string(args) + "/\n";
    out += "Name | Type | Size\n";
    for (const Entry &entry : entries) {
        out += entry.name + " | " + (entry.directory ? "directory" : "file") +
               " | " + (entry.directory ? "-" : std::to_string(entry.size_bytes) + " bytes") + "\n";
    }
    return CommandResult::success(std::move(out));
}
}  // namespace

bool register_cli_commands(nexus::CommandRegistry &registry)
{
    bool ok = true;
    ok &= registry.add_cli("mount", mount_command, {"mount"}) ==
          nexus::CliRegisterError::None;
    ok &= registry.add_cli("umount", umount_command, {"umount"}) ==
          nexus::CliRegisterError::None;
    ok &= registry.add_cli("lsblk", lsblk_command, {"lsblk [--json]"}) ==
          nexus::CliRegisterError::None;
    ok &= registry.add_cli("ls", ls_command, {"ls [path] [--json]"}) ==
          nexus::CliRegisterError::None;
    return ok;
}
}  // namespace storage
