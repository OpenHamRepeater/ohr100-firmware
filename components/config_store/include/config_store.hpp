/*
 * Pluggable configuration store on top of NVS.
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

namespace cfg {

/* The numeric values are stored in NVS, so do not reorder them. */
enum class Type : uint8_t { Bool, Int, Str };

/* A setting's value. std::monostate in a Change means "back to the default". */
using Value = std::variant<std::monostate, bool, int32_t, std::string>;

using Flag = uint32_t;
using CfgId = uint16_t;

/* Left out of exports unless asked for, and blocked from remote access. */
inline constexpr size_t kMaxStringLength = 255;
// Flags
inline constexpr Flag fSecret = 1u << 0;


struct Item {
    CfgId id;                /* Unique across all modules, never reused. Not 0. */
    const char *key;            /* Name in JSON */
    Type type;
    Flag flags = 0;
    int32_t def_int = 0;        /* Default for Int and Bool */
    const char *def_str = "";   /* Default for Str */
    int32_t min = 0, max = 0;   /* Int: value range. Str: length in bytes */
    /* Optional extra string check. Returns nullptr if OK, else what is wrong. */
    const char *(*check)(std::string_view value) = nullptr;
};

struct Module {
    const char *name;               /* JSON object name; "format" is reserved */
    std::span<const Item> items;    /* must stay valid forever */
    /* Optional. Called once after a write changes any of this module's values,
     * in the writer's task. Keep it short (e.g. notify a task). */
    std::function<void()> on_change = {};
};

struct Change {
    CfgId id;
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
    /* Call after nvs_flash_init(). */
    esp_err_t init();

    /* Add modules at startup, before other tasks use the store. */
    // TODO rename to add_module
    esp_err_t add(Module module);

    /* The current value (saved, or else the default).
     * T is bool, int32_t or std::string. */
    template <typename T>
    std::expected<T, esp_err_t> get(CfgId id) const;

    /* Validate every change, then save all of them in one write, or none. */
    Result<> apply(std::span<const Change> changes);
    Result<> apply(std::initializer_list<Change> changes)
    {
        return apply(std::span<const Change>(changes.begin(), changes.size()));
    }
    Result<> set(CfgId id, Value value) { return apply({{id, std::move(value)}}); }
    Result<> reset(CfgId id) { return apply({{id, {}}}); }

    // TODO are these actually needed?
    /* Text access by ID, for text based interactions. With remote set, secret
     * items are refused with ESP_ERR_NOT_ALLOWED. Booleans are "0" or "1". */
    Result<std::string> get_text(CfgId id, bool remote) const;
    Result<> set_text(CfgId id, bool remote, std::string_view value);

    /* Export one module, or all of them. */
    Result<std::string> export_json(std::optional<std::string_view> module,
                                    bool include_secrets) const;

    /* Import a document in the export format. It may hold any subset of
     * modules and keys; anything absent is unchanged, and null resets to the
     * default. Nothing is saved unless the whole document is valid. */
    Result<> import_json(const std::string &json);

private:
    const Item *find_item(CfgId id) const;
    const Module *find_module(std::string_view name) const;
    Value read_value(const Item &item) const;    /* caller holds mutex_ */
    Value current(const Item &item) const;

    std::vector<Module> modules_;
    mutable std::mutex mutex_;      /* guards blob_ */
    std::vector<uint8_t> blob_;     /* copy of what is in NVS */
    bool read_only_ = false;        /* set if saved data could not be read */
};

/* The application's one store. */
Store &store();

template <typename T>
std::expected<T, esp_err_t> Store::get(CfgId id) const
{
    const Item *item = find_item(id);
    if (!item) {
        return std::unexpected(ESP_ERR_NOT_FOUND);
    }
    Value value = current(*item);
    if (T *typed = std::get_if<T>(&value)) {
        return std::move(*typed);
    }
    return std::unexpected(ESP_ERR_INVALID_ARG);
}

}  // namespace cfg
