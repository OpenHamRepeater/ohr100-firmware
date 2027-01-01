#include "storage.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
    const auto json_option = nexus::cli::parse_json_option(args);
    if (!json_option) return invalid("Usage: lsblk [--json]");
    const bool json = *json_option;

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

constexpr size_t kMaxTreeEntries = 1024; // maximum entries printed
constexpr size_t kMaxTreeRetainedEntries = 256; // combined vector capacity across active directories
constexpr size_t kMaxTreeEntriesPerDirectory = 128; // also caps a single huge directory
constexpr size_t kMaxTreeDepth = 16;
constexpr size_t kMaxTreeOutputBytes = 32 * 1024;

void append_tree_truncation(std::string &out, size_t depth)
{
    std::string marker(depth * 2, '-');
    marker += " ... (tree truncated: limit reached)\n";
    if (out.size() + marker.size() <= kMaxTreeOutputBytes) {
        out += marker;
    } else if (out.size() + 4 <= kMaxTreeOutputBytes) {
        out += "...\n";
    }
}

/* Iterative depth-first traversal. list() is bounded per directory, and the
 * sum of entries retained by active frames is bounded independently. */
esp_err_t append_tree(std::string_view path, std::string &out)
{
    struct Frame {
        std::string path;
        std::vector<Entry> entries;
        size_t next = 0;
        size_t depth = 0;
        bool truncated = false;
    };

    auto load_frame = [](Frame &frame, size_t retained_entries) -> esp_err_t {
        const size_t available = kMaxTreeRetainedEntries - retained_entries;
        if (available == 0) return ESP_ERR_NO_MEM;
        const size_t limit = std::min(kMaxTreeEntriesPerDirectory, available);
        return list(frame.path, frame.entries, limit, &frame.truncated);
    };

    Frame root;
    root.path.assign(path);
    esp_err_t err = load_frame(root, 0);
    if (err != ESP_OK) return err;

    size_t retained_entries = root.entries.capacity();
    size_t printed_entries = 0;
    std::vector<Frame> stack;
    stack.reserve(kMaxTreeDepth);
    stack.push_back(std::move(root));

    while (!stack.empty()) {
        Frame &frame = stack.back();
        if (frame.next >= frame.entries.size()) {
            if (frame.truncated) append_tree_truncation(out, frame.depth + 1);
            retained_entries -= frame.entries.capacity();
            stack.pop_back();
            continue;
        }

        if (printed_entries >= kMaxTreeEntries) {
            append_tree_truncation(out, frame.depth + 1);
            break;
        }

        const Entry entry = frame.entries[frame.next++];
        const size_t child_depth = frame.depth + 1;
        std::string line(child_depth * 2, '-');
        line += " ";
        line += entry.name;
        if (!entry.directory) {
            line += " (" + std::to_string(entry.size_bytes) + " B)";
        }
        line += "\n";

        if (out.size() + line.size() > kMaxTreeOutputBytes) {
            append_tree_truncation(out, child_depth);
            break;
        }
        out += line;
        ++printed_entries;

        if (!entry.directory) continue;
        if (child_depth >= kMaxTreeDepth) {
            append_tree_truncation(out, child_depth + 1);
            continue;
        }
        if (retained_entries >= kMaxTreeRetainedEntries) {
            append_tree_truncation(out, child_depth + 1);
            break;
        }

        Frame child;
        child.path = frame.path.empty()
            ? entry.name : frame.path + "/" + entry.name;
        child.depth = child_depth;
        err = load_frame(child, retained_entries);
        if (err == ESP_ERR_NO_MEM) {
            append_tree_truncation(out, child_depth + 1);
            break;
        }
        if (err != ESP_OK) return err;
        retained_entries += child.entries.capacity();
        stack.push_back(std::move(child));
    }

    return ESP_OK;
}

CommandResult ls_command(nexus::InterfaceId, std::string_view args)
{
    args = nexus::cli::trim(args);
    bool json = false;
    bool tree = false;
    bool changed = true;
    while (changed && !args.empty()) {
        changed = false;
        if (args == "--json") {
            json = true;
            args = {};
            changed = true;
        } else if (args.ends_with(" --json")) {
            json = true;
            args = nexus::cli::trim(args.substr(0, args.size() - 7));
            changed = true;
        } else if (args == "--tree") {
            tree = true;
            args = {};
            changed = true;
        } else if (args.ends_with(" --tree")) {
            tree = true;
            args = nexus::cli::trim(args.substr(0, args.size() - 7));
            changed = true;
        }
    }

    if (json && tree) return invalid("Usage: ls [path] [--tree | --json]");
    if (args.starts_with("--") || args.find(" --") != std::string_view::npos) {
        return invalid("Usage: ls [path] [--tree | --json]");
    }

    std::string out = args.empty() ? "/ (SD card root)\n" : std::string(args) + "/\n";
    if (tree) {
        const esp_err_t err = append_tree(args, out);
        if (err != ESP_OK) {
            return CommandResult::failure(ErrorCode::InvalidArgument,
                err == ESP_ERR_INVALID_STATE ? "SD card is not mounted" :
                err == ESP_ERR_NOT_FOUND ? "Directory not found" : "Cannot list directory tree");
        }
        return CommandResult::success(std::move(out));
    }

    std::vector<Entry> entries;
    const esp_err_t err = list(args, entries);
    if (err != ESP_OK) {
        return CommandResult::failure(ErrorCode::InvalidArgument,
            err == ESP_ERR_INVALID_STATE ? "SD card is not mounted" :
            err == ESP_ERR_NOT_FOUND ? "Directory not found" : "Cannot list directory");
    }
    if (json) {
        std::string json_out = "{\"path\":" + nexus::cli::json_quote(args) + ",\"entries\":[";
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i) json_out += ',';
            json_out += "{\"name\":" + nexus::cli::json_quote(entries[i].name) +
                        ",\"type\":" + nexus::cli::json_quote(entries[i].directory ? "directory" : "file") +
                        ",\"size_bytes\":" + std::to_string(entries[i].size_bytes) + "}";
        }
        json_out += "]}\n";
        return CommandResult::success(std::move(json_out));
    }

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
    /* Mounting changes the system, so it needs write; listing only reads. */
    using namespace nexus::permission;
    ok &= registry.add_cli("mount", mount_command, {"mount"}, kCliWrite) ==
          nexus::CliRegisterError::None;
    ok &= registry.add_cli("umount", umount_command, {"umount"}, kCliWrite) ==
          nexus::CliRegisterError::None;
    ok &= registry.add_cli("lsblk", lsblk_command, {"lsblk [--json]"}, kCliRead) ==
          nexus::CliRegisterError::None;
    ok &= registry.add_cli("ls", ls_command, {"ls [path] [--tree | --json]"}, kCliRead) ==
          nexus::CliRegisterError::None;
    return ok;
}
}  // namespace storage
