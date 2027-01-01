/*
 * Document format:
 *   {"format": 1, "<module>": {"<key>": value, ...}, ...}
 */
#include "config_store.hpp"

#include <algorithm>
#include <memory>

#include "cJSON.h"
#include "esp_log.h"

namespace cfg {
namespace {

constexpr const char *kTag = "config_json";

// Increase this format version when the JSON layout changes
constexpr int JsonFormatVersion = 1;

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

bool add_value(cJSON *object, const char *key, const Value &value)
{
    if (const std::string *s = std::get_if<std::string>(&value)) {
        return cJSON_AddStringToObject(object, key, s->c_str());
    }
    else if (const bool *b = std::get_if<bool>(&value)) {
        return cJSON_AddBoolToObject(object, key, *b);
    }
    else if (const int32_t *i = std::get_if<int32_t>(&value)) {
        return cJSON_AddNumberToObject(object, key, *i);
    }
    else if (const Ip4 *ip = std::get_if<Ip4>(&value)) {
        return cJSON_AddStringToObject(object, key, ip4_text(*ip).c_str());
    }
    else {
        ESP_LOGE(kTag, "Setting \"%s\" has no value to export", key);
        return false;    /* no value to add */
    }
}

/* Turn one JSON value into a setting value. Range checks happen in apply(). */
std::optional<Value> to_value(Type type, const cJSON *json)
{
    if (cJSON_IsNull(json)) {
        return Value{};
    }
    switch (type) {
    case Type::Str:
        if (cJSON_IsString(json)) {
            return Value{std::string(json->valuestring)};
        }
        break;
    case Type::Ip4:
        if (cJSON_IsString(json)) {
            if (const std::optional<Ip4> ip = parse_ip4(json->valuestring)) {
                return Value{*ip};
            }
        }
        break;
    case Type::Bool:
        if (cJSON_IsBool(json)) {
            return Value{cJSON_IsTrue(json) != 0};
        }
        break;
    case Type::Int:
        if (cJSON_IsNumber(json) &&
            json->valuedouble >= INT32_MIN && json->valuedouble <= INT32_MAX) {
            const auto number = static_cast<int32_t>(json->valuedouble);
            if (number == json->valuedouble) {    /* reject fractions */
                return Value{number};
            }
            ESP_LOGW(kTag, "Integer %f is not a whole number", json->valuedouble);
        } else if (cJSON_IsNumber(json)) {
            ESP_LOGW(kTag, "Integer %f is out of range", json->valuedouble);
        }
        break;
    case Type::Blob:
        break;      /* refused by import_json() */
    }
    return std::nullopt;
}

std::unexpected<Error> fail(std::string message, esp_err_t code = ESP_ERR_INVALID_ARG)
{
    return std::unexpected(Error{code, std::move(message)});
}

}  // namespace

Result<std::string> Store::export_json(std::optional<std::string_view> only) const
{
    if (only && !find_module(*only)) {
        return fail("unknown module", ESP_ERR_NOT_FOUND);
    }
    // make sure this is created in PSRAM if there is PSRAM available
    const Json root(cJSON_CreateObject(), cJSON_Delete);
    bool ok = root && cJSON_AddNumberToObject(root.get(), "format", JsonFormatVersion);

    for (const Module &module : modules_) {
        /* A module holding only private blobs has nothing to show. */
        const bool hidden = std::ranges::all_of(module.items, [](const Item &item) {
            return item.type == Type::Blob && !item.json;
        });
        if (!ok || hidden || (only && *only != module.name)) {
            continue;
        }
        cJSON *object = cJSON_AddObjectToObject(root.get(), module.name);
        ok = object != nullptr;
        for (const Item &item : module.items) {
            if (ok && item.type != Type::Blob) {
                ok = add_value(object, item.key, current({&module, &item}));
            } else if (ok && item.json) {
                const Value blob = current({&module, &item});
                cJSON *value = item.json->to_json(std::get<Bytes>(blob));
                ok = value && cJSON_AddItemToObject(object, item.key, value);
            }
        }
    }

    const std::unique_ptr<char, decltype(&cJSON_free)> text(
        ok ? cJSON_Print(root.get()) : nullptr, cJSON_free);
    if (!text) {
        return fail("out of memory", ESP_ERR_NO_MEM);
    }
    return std::string(text.get());
}

Result<> Store::import_json(const std::string &json)
{
    const Json root(cJSON_ParseWithOpts(json.c_str(), nullptr, true), cJSON_Delete);
    if (!cJSON_IsObject(root.get())) {
        return fail("Not a valid JSON object");
    }
    const cJSON *format = cJSON_GetObjectItemCaseSensitive(root.get(), "format");
    if (!cJSON_IsNumber(format) || format->valuedouble != JsonFormatVersion) {
        return fail("Missing or unsupported \"format\"");
    }

    std::vector<Change> changes;
    const cJSON *section, *entry;
    cJSON_ArrayForEach(section, root.get()) {
        if (section == format) {
            continue;
        }
        const Module *module = find_module(section->string);
        if (!module || !cJSON_IsObject(section)) {
            return fail("Unknown section \"" + std::string(section->string) + "\"");
        }
        cJSON_ArrayForEach(entry, section) {
            const auto item = std::ranges::find_if(module->items, [&](const Item &i) {
                return std::string_view(i.key) == entry->string;
            });
            const std::string name = std::string(module->name) + "." + entry->string;
            if (item == module->items.end()) {
                return fail("Unknown key \"" + name + "\"");
            }
            if (item->type == Type::Blob) {
                /* Even null: resetting could undo what guards the device. */
                if (!item->json || cJSON_IsNull(entry)) {
                    return fail(name + " cannot be imported");
                }
                auto blob = item->json->from_json(entry);
                if (!blob) {
                    return fail(name + ": " + blob.error());
                }
                changes.push_back({name, std::move(*blob)});
                continue;
            }
            std::optional<Value> value = to_value(item->type, entry);
            if (!value) {
                return fail(name + " has the wrong type or format");
            }
            changes.push_back({name, std::move(*value)});
        }
    }
    return apply(changes);
}

}  // namespace cfg
