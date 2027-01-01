/*
 * Every setting is a separate NVS entry: namespace = module name, key = item
 * key, using the native string, i32 and u8 (bool) types. Only values that have
 * been written are stored, so new defaults reach untouched settings.
 */
#include "config_store.hpp"

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>

#include "esp_log.h"
#include "esp_netif.h"
#include "ipv4.hpp"
#include "nvs.h"

namespace cfg {
namespace {

constexpr const char *kTag = "config";

/* The namespace or key to use in NVS: the name itself if it fits, else the
 * first 15 hex digits of its 64-bit FNV-1a hash. Changing this would orphan
 * saved values, and std::hash is not guaranteed to be stable. */
std::string nvs_name(std::string_view name)
{
    if (name.size() <= kMaxNvsNameLength) {
        return std::string(name);
    }
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (const unsigned char c : name) {
        hash = (hash ^ c) * 0x100000001b3ULL;
    }
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016" PRIx64, hash);
    return std::string(hex, kMaxNvsNameLength);
}

/* Closes an NVS handle when it goes out of scope. */
class Nvs {
public:
    Nvs(const char *name_space, nvs_open_mode_t mode)
        : error_(nvs_open(name_space, mode, &handle_)) {}
    ~Nvs()
    {
        if (error_ == ESP_OK) {
            nvs_close(handle_);
        }
    }
    Nvs(const Nvs &) = delete;
    Nvs &operator=(const Nvs &) = delete;

    esp_err_t error() const { return error_; }
    nvs_handle_t handle() const { return handle_; }

private:
    nvs_handle_t handle_ = 0;
    esp_err_t error_;
};

/* Returns nullptr if the value suits the item, else what is wrong. */
const char *check_value(const Item &item, const Value &value)
{
    switch (item.type) {
    case Type::Bool:
        return std::holds_alternative<bool>(value) ? nullptr : "must be true or false";
    case Type::Int: {
        const int32_t *i = std::get_if<int32_t>(&value);
        return i && *i >= item.min && *i <= item.max ? nullptr : "is out of range";
    }
    case Type::Blob: {
        const Bytes *bytes = std::get_if<Bytes>(&value);
        return bytes && bytes->size() >= static_cast<size_t>(item.min) &&
               bytes->size() <= static_cast<size_t>(item.max)
                   ? nullptr : "has the wrong length";
    }
    case Type::Ip4: {
        const Ip4 *ip = std::get_if<Ip4>(&value);
        if (!ip) {
            return "must be an IPv4 address";
        }
        return ip->address.addr != 0 && item.check ? item.check(ip4_text(*ip)) : nullptr;
    }
    case Type::Str:
        break;
    }
    const std::string *s = std::get_if<std::string>(&value);
    if (!s || s->find('\0') != std::string::npos) {
        return "must be text";
    }
    if (s->size() > kMaxStringLength || s->size() < static_cast<size_t>(item.min) ||
        s->size() > static_cast<size_t>(item.max)) {
        return "has the wrong length";
    }
    return item.check ? item.check(*s) : nullptr;
}

Value default_value(const Item &item)
{
    switch (item.type) {
    case Type::Bool: return item.def_int != 0;
    case Type::Int:  return item.def_int;
    case Type::Str:  return std::string(item.def_str);
    case Type::Blob: return Bytes{};
    case Type::Ip4:  return Ip4{};
    }
    return {};
}

/* The saved value, if there is one and it suits this firmware. */
std::optional<Value> read_stored(const char *name_space, const Item &item)
{
    const std::string key = nvs_name(item.key);
    const Nvs nvs(nvs_name(name_space).c_str(), NVS_READONLY);
    esp_err_t err = nvs.error();
    Value value;
    if (err == ESP_OK) {
        switch (item.type) {
        case Type::Bool: {
            uint8_t number = 0;
            err = nvs_get_u8(nvs.handle(), key.c_str(), &number);
            if (err == ESP_OK && number <= 1) {
                value = number == 1;
            }
            break;
        }
        case Type::Int: {
            int32_t number = 0;
            err = nvs_get_i32(nvs.handle(), key.c_str(), &number);
            if (err == ESP_OK) {
                value = number;
            }
            break;
        }
        case Type::Ip4: {
            Ip4 ip;
            err = nvs_get_u32(nvs.handle(), key.c_str(), &ip.address.addr);
            if (err == ESP_OK) {
                value = ip;
            }
            break;
        }
        case Type::Str: {
            size_t size = 0;
            err = nvs_get_str(nvs.handle(), key.c_str(), nullptr, &size);
            if (err == ESP_OK) {
                // pre-fill string of size `size` with null byte
                std::string text(size, '\0');
                err = nvs_get_str(nvs.handle(), key.c_str(), text.data(), &size);
                if (err == ESP_OK) {
                    text.resize(size > 0 ? size - 1 : 0);   /* drop the terminator */
                    value = std::move(text);
                }
            }
            break;
        }
        case Type::Blob: {
            size_t size = 0;
            err = nvs_get_blob(nvs.handle(), key.c_str(), nullptr, &size);
            if (err == ESP_OK) {
                Bytes bytes(size);
                err = nvs_get_blob(nvs.handle(), key.c_str(), bytes.data(), &size);
                value = std::move(bytes);
            }
            break;
        }
        }
    }
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(kTag, "Cannot read %s.%s: %s", name_space, item.key, esp_err_to_name(err));
    }
    if (err != ESP_OK || check_value(item, value) != nullptr) {
        return std::nullopt;
    }
    return value;
}

/* Save one value, or erase the entry if it is std::monostate. */
esp_err_t write_stored(const char *name_space, const Item &item, const Value &value)
{
    const std::string key = nvs_name(item.key);
    const Nvs nvs(nvs_name(name_space).c_str(), NVS_READWRITE);
    esp_err_t err = nvs.error();
    if (err != ESP_OK) {
        return err;
    }
    if (std::holds_alternative<std::monostate>(value)) {
        err = nvs_erase_key(nvs.handle(), key.c_str());
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return ESP_OK;
        }
    } else {
        if (const std::string *text = std::get_if<std::string>(&value)) {
            err = nvs_set_str(nvs.handle(), key.c_str(), text->c_str());
        } else if (const Bytes *bytes = std::get_if<Bytes>(&value)) {
            err = nvs_set_blob(nvs.handle(), key.c_str(), bytes->data(), bytes->size());
        } else if (const Ip4 *ip = std::get_if<Ip4>(&value)) {
            err = nvs_set_u32(nvs.handle(), key.c_str(), ip->address.addr);
        } else if (const bool *flag = std::get_if<bool>(&value)) {
            err = nvs_set_u8(nvs.handle(), key.c_str(), *flag);
        } else {
            err = nvs_set_i32(nvs.handle(), key.c_str(), std::get<int32_t>(value));
        }
    }
    return err == ESP_OK ? nvs_commit(nvs.handle()) : err;
}

std::unexpected<Error> fail(esp_err_t code, std::string message)
{
    return std::unexpected(Error{code, std::move(message)});
}

// error failure helper to standardize error messages
std::unexpected<Error> unknown(std::string_view name)
{
    return fail(ESP_ERR_NOT_FOUND, "Unknown config name " + std::string(name));
}

}  // namespace

std::string ip4_text(Ip4 value)
{
    if (value.address.addr == 0) {
        return {};
    }
    char text[16];
    return esp_ip4addr_ntoa(&value.address, text, sizeof(text));
}

std::optional<Ip4> parse_ip4(std::string_view text)
{
    if (text.empty()) {
        return Ip4{};
    }
    /* Not esp_netif_str_to_ip4(), which reads leading zeros as octal. */
    const std::optional<uint32_t> address = parse_ipv4(text);
    if (!address) {
        return std::nullopt;
    }
    return Ip4{.address = {.addr = esp_netif_htonl(*address)}};
}

Store &store()
{
    static Store instance;
    return instance;
}

const Module *Store::find_module(std::string_view name) const
{
    const auto it = std::ranges::find(modules_, name, [](const Module &m) {
        return std::string_view(m.name);
    });
    return it == modules_.end() ? nullptr : &*it;
}

std::optional<Store::Entry> Store::find(std::string_view name) const
{
    /* Split at the first dot: keys may contain dots, module names may not. */
    const size_t dot = name.find('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const Module *module = find_module(name.substr(0, dot));
    if (!module) {
        return std::nullopt;
    }
    const std::string_view key = name.substr(dot + 1);
    for (const Item &item : module->items) {
        if (key == item.key) {
            return Entry{module, &item};
        }
    }
    return std::nullopt;
}

esp_err_t Store::add_module(Module module)
{
    const std::string_view name = module.name;
    if (name.empty() || name == "format" || name.find('.') != std::string_view::npos) {
        ESP_LOGE(kTag, "Bad module name \"%s\"", module.name);
        return ESP_ERR_INVALID_ARG;
    }
    /* Compare NVS names, which catches repeats and hash collisions. */
    const std::string name_space = nvs_name(name);
    for (const Module &other : modules_) {
        if (nvs_name(other.name) == name_space) {
            ESP_LOGE(kTag, "Modules \"%s\" and \"%s\" clash", module.name, other.name);
            return ESP_ERR_INVALID_ARG;
        }
    }
    for (const Item &item : module.items) {
        const std::string key = nvs_name(item.key);
        const auto same_key = [&](const Item &other) { return nvs_name(other.key) == key; };
        if (key.empty() || std::ranges::count_if(module.items, same_key) != 1 ||
            check_value(item, default_value(item)) != nullptr) {
            ESP_LOGE(kTag, "%s.%s: bad key or default", module.name, item.key);
            return ESP_ERR_INVALID_ARG;
        }
        /* So that hashed entries can be identified in an NVS dump. */
        if (name_space != name || key != item.key) {
            ESP_LOGD(kTag, "%s.%s is stored as %s:%s", module.name, item.key,
                     name_space.c_str(), key.c_str());
        }
    }
    modules_.push_back(std::move(module));
    return ESP_OK;
}

Value Store::read_value(const Entry &entry) const
{
    return read_stored(entry.module->name, *entry.item).value_or(default_value(*entry.item));
}

Value Store::current(const Entry &entry) const
{
    std::scoped_lock lock(mutex_);
    return read_value(entry);
}

Result<> Store::apply(std::span<const Change> changes)
{
    std::vector<Entry> entries;
    entries.reserve(changes.size());
    for (const Change &change : changes) {
        const std::optional<Entry> entry = find(change.name);
        if (!entry) {
            return unknown(change.name);
        }
        if (!std::holds_alternative<std::monostate>(change.value)) {
            if (const char *problem = check_value(*entry->item, change.value)) {
                return fail(ESP_ERR_INVALID_ARG, change.name + " " + problem);
            }
        }
        entries.push_back(*entry);
    }

    std::vector<const Module *> changed;    /* modules whose values now differ */
    Result<> result;
    {
        std::scoped_lock lock(mutex_);
        for (size_t i = 0; i < changes.size(); i++) {
            const auto &[module, item] = entries[i];
            const Value &value = changes[i].value;
            const bool reset = std::holds_alternative<std::monostate>(value);
            const std::optional<Value> stored = read_stored(module->name, *item);
            /* Skip the flash write when the entry already holds this. */
            if (!reset && stored == value) {
                continue;
            }
            const Value before = stored.value_or(default_value(*item));
            const esp_err_t err = write_stored(module->name, *item, value);
            if (err != ESP_OK) {
                result = fail(err, "Could not save " + changes[i].name + ": " +
                                   esp_err_to_name(err));
                break;
            }
            if (before != (reset ? default_value(*item) : value)) {
                changed.push_back(module);
            }
        }
    }

    /* Also runs after a failure, for whatever was saved before it. */
    for (const Module &module : modules_) {
        if (module.on_change && std::ranges::find(changed, &module) != changed.end()) {
            module.on_change();
        }
    }
    return result;
}

Result<std::string> Store::get_text(std::string_view name) const
{
    const std::optional<Entry> entry = find(name);
    if (!entry) {
        return unknown(name);
    }
    if (entry->item->type == Type::Blob) {
        return fail(ESP_ERR_NOT_SUPPORTED, std::string(name) + " has no text form");
    }
    const Value value = current(*entry);
    if (const std::string *s = std::get_if<std::string>(&value)) {
        return *s;
    }
    if (const bool *b = std::get_if<bool>(&value)) {
        return std::string(*b ? "1" : "0");
    }
    if (const Ip4 *ip = std::get_if<Ip4>(&value)) {
        return ip4_text(*ip);
    }
    return std::to_string(std::get<int32_t>(value));
}

Result<> Store::set_text(std::string_view name, std::string_view text)
{
    const std::optional<Entry> entry = find(name);
    if (!entry) {
        return unknown(name);
    }
    const Item *item = entry->item;
    if (item->type == Type::Blob) {
        return fail(ESP_ERR_NOT_SUPPORTED, std::string(name) + " has no text form");
    }
    const std::string value(text);
    if (item->type == Type::Str) {
        return set(name, value);
    }
    if (item->type == Type::Ip4) {
        const std::optional<Ip4> ip = parse_ip4(text);
        if (!ip) {
            return fail(ESP_ERR_INVALID_ARG, std::string(name) + " must be an IPv4 address");
        }
        return set(name, *ip);
    }
    char *end;
    errno = 0;
    const long long number = std::strtoll(value.c_str(), &end, 10);
    if (end == value.c_str() || *end || errno || number < INT32_MIN || number > INT32_MAX) {
        return fail(ESP_ERR_INVALID_ARG, std::string(name) + " must be a number");
    }
    if (item->type == Type::Int) {
        return set(name, static_cast<int32_t>(number));
    }
    if (number != 0 && number != 1) {
        return fail(ESP_ERR_INVALID_ARG, std::string(name) + " must be true or false");
    }
    return set(name, number == 1);
}

std::vector<std::string> Store::list(std::optional<std::string_view> only) const
{
    static constexpr const char *kTypeNames[] = {"bool", "int", "str", "blob", "ip4"};
    std::vector<std::string> lines;
    for (const Module &module : modules_) {
        if (only && *only != module.name) {
            continue;
        }
        for (const Item &item : module.items) {
            lines.push_back(std::string(module.name) + "." + item.key + " " +
                            kTypeNames[static_cast<size_t>(item.type)]);
        }
    }
    return lines;
}

}  // namespace cfg
