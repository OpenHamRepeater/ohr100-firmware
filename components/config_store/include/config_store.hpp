/*
 * Pluggable configuration store on top of NVS.
 *
 * Each setting is its own NVS entry: the module name is the namespace and the
 * item key is the NVS key. Names too long for NVS are replaced by a hash. Code refers to a setting by its full name,
 * "<module>.<key>", e.g. "wifi.ssid".
 *
 * Feature code describes its settings in a cfg::Module and adds it to the
 * store, which handles defaults, validation, persistence and JSON. The store
 * knows nothing about what any setting means.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "esp_err.h"
#include "esp_netif_ip_addr.h"

struct cJSON;

namespace cfg {

/* Stored as NVS u8, i32, string, blob and u32 (Ip4) entries.
 *
 * Blob is for a component's own binary data. It has no text form. It is left
 * out of export and refused by import unless its Item gives it a BlobJson. */
enum class Type : uint8_t { Bool, Int, Str, Blob, Ip4 };

/* The value of an Ip4 setting. Address 0.0.0.0 means not set. As text, in the
 * CLI and JSON, it is dotted decimal, or empty if not set. */
struct Ip4 {
    esp_ip4_addr_t address = {};

    bool operator==(const Ip4 &other) const { return address.addr == other.address.addr; }
};

/* A setting's value. std::monostate in a Change means "back to the default". */
using Bytes = std::vector<uint8_t>;
using Value = std::variant<std::monostate, bool, int32_t, std::string, Bytes, Ip4>;

inline constexpr size_t kMaxStringLength = 255;
/* NVS limit for namespaces and keys. Longer names are hashed to fit. */
inline constexpr size_t kMaxNvsNameLength = 15;

/* How a blob appears in export and import. */
struct BlobJson {
    /* A new object the caller owns, or nullptr on failure. The blob is empty if
     * nothing has been saved. */
    cJSON *(*to_json)(const Bytes &blob);
    /* The blob to save, or why the JSON is not acceptable. */
    std::expected<Bytes, std::string> (*from_json)(const cJSON *json);
};

struct Item {
    const char *key = nullptr;  /* JSON and NVS key; may be a path like "a.b" */
    Type type = Type::Bool;
    int32_t def_int = 0;        /* Default for Int and Bool */
    const char *def_str = "";   /* Default for Str */
    int32_t min = 0, max = 0;   /* Int: value range. Str, Blob: length in bytes */
    /* Optional extra check of a Str, or of an Ip4 that is set (as dotted text). Returns nullptr if OK, else what is wrong. */
    const char *(*check)(std::string_view value) = nullptr;
    const BlobJson *json = nullptr;     /* Blob only */
};

struct Module {
    const char *name;               /* NVS namespace and JSON object name. No
                                     * dots; "format" is reserved. */
    std::span<const Item> items;    /* must stay valid forever */
    /* Optional. Called once after a write changes any of this module's values,
     * in the writer's task. Keep it short (e.g. notify a task). */
    std::function<void()> on_change = {};
};

struct Change {
    std::string name;   /* "<module>.<key>" */
    Value value;
};

struct Error {
    esp_err_t code;
    std::string message;    /* readable reason */
};

template <typename T = void>
using Result = std::expected<T, Error>;

class Store {
public:
    /* Add modules at startup (after nvs_flash_init()), before other tasks use the store. */
    esp_err_t add_module(Module module);

    /* The current value (saved, or else the default).
     * T is bool, int32_t, std::string, Bytes, or Ip4. */
    template <typename T>
    std::expected<T, esp_err_t> get(std::string_view name) const;

    /* Validate every change, then save them one entry at a time. An invalid
     * change means nothing is saved, but NVS has no transactions: a power cut
     * or write error part way through leaves the earlier entries saved. */
    Result<> apply(std::span<const Change> changes);
    Result<> apply(std::initializer_list<Change> changes)
    {
        return apply(std::span<const Change>(changes.begin(), changes.size()));
    }
    Result<> set(std::string_view name, Value value)
    {
        return apply({{std::string(name), std::move(value)}});
    }
    Result<> reset(std::string_view name) { return set(name, {}); }

    /* Text access, for text based interactions. Booleans are "0" or "1". */
    Result<std::string> get_text(std::string_view name) const;
    Result<> set_text(std::string_view name, std::string_view value);

    /* The names of all settings ("<module>.<key>"), or one module's, with
     * their types. Blobs are listed too. */
    std::vector<std::string> list(std::optional<std::string_view> module) const;

    /* Export one module, or all of them. */
    Result<std::string> export_json(std::optional<std::string_view> module) const;

    /* Import a document in the export format. It may hold any subset of
     * modules and keys; anything absent is unchanged, and null resets to the
     * default. Nothing is saved unless the whole document is valid. */
    Result<> import_json(const std::string &json);

private:
    struct Entry {
        const Module *module;
        const Item *item;
    };

    std::optional<Entry> find(std::string_view name) const;
    const Module *find_module(std::string_view name) const;
    Value read_value(const Entry &entry) const;     /* caller holds mutex_ */
    Value current(const Entry &entry) const;

    std::vector<Module> modules_;
    mutable std::mutex mutex_;      /* keeps readers out of a multi-value write */
};

/* Dotted decimal, or empty if not set. */
std::string ip4_text(Ip4 value);
/* The reverse. "0.0.0.0" and empty both mean not set; nullopt if malformed. */
std::optional<Ip4> parse_ip4(std::string_view text);

/* The application's one store. */
Store &store();

template <typename T>
std::expected<T, esp_err_t> Store::get(std::string_view name) const
{
    const std::optional<Entry> entry = find(name);
    if (!entry) {
        return std::unexpected(ESP_ERR_NOT_FOUND);
    }
    Value value = current(*entry);
    if (T *typed = std::get_if<T>(&value)) {
        return std::move(*typed);
    }
    return std::unexpected(ESP_ERR_INVALID_ARG);
}

}  // namespace cfg
