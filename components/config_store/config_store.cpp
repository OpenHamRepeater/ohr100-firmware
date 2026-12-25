/*
 * Only values that have been written are stored. They live together in one NVS
 * blob, so a multi-value write or a full import is all-or-nothing.
 *
 * Blob: [format:1] then records of [id:2][type:1][length:1][data:length]
 * Records are keyed by ID, so keys and modules can be renamed freely, and
 * records nobody has registered (e.g. after a downgrade) are preserved.
 */
#include "config_store.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "esp_log.h"
#include "nvs.h"

namespace cfg {
namespace {

constexpr const char *kTag = "config";
constexpr const char *kNamespace = "config";
constexpr const char *kKey = "data";
constexpr uint8_t kBlobFormat = 1;
constexpr size_t kBlobMax = 4096;    /* the NVS partition must hold two copies */
constexpr size_t kRecordHeader = 4;

using Blob = std::vector<uint8_t>;

/* Closes an NVS handle when it goes out of scope. */
class Nvs {
public:
    explicit Nvs(nvs_open_mode_t mode) : error_(nvs_open(kNamespace, mode, &handle_)) {}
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

bool blob_is_valid(const Blob &blob)
{
    if (blob.empty() || blob[0] != kBlobFormat) {
        return false;
    }
    size_t pos = 1;
    while (pos + kRecordHeader <= blob.size()) {
        pos += kRecordHeader + blob[pos + 3];
    }
    return pos == blob.size();
}

/* Position of the record for id, or blob.size() if there is none. */
size_t find_record(const Blob &blob, CfgId id)
{
    size_t pos = 1;
    while (pos < blob.size()) {
        if ((blob[pos] | (blob[pos + 1] << 8)) == id) {
            return pos;
        }
        pos += kRecordHeader + blob[pos + 3];
    }
    return blob.size();
}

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
    }
    return {};
}

/* Replace or remove one record in a working copy of the blob. */
bool edit_blob(Blob &blob, const Item &item, const Value &value)
{
    const size_t pos = find_record(blob, item.id);
    if (pos < blob.size()) {
        const auto first = blob.begin() + pos;
        blob.erase(first, first + kRecordHeader + blob[pos + 3]);
    }
    if (std::holds_alternative<std::monostate>(value)) {
        return true;
    }
    int32_t number = 0;
    const void *data = &number;
    size_t size = sizeof(number);
    if (const std::string *s = std::get_if<std::string>(&value)) {
        data = s->data();
        size = s->size();
    } else if (const bool *b = std::get_if<bool>(&value)) {
        number = *b;
    } else {
        number = std::get<int32_t>(value);
    }
    if (blob.size() + kRecordHeader + size > kBlobMax) {
        return false;
    }
    const auto *bytes = static_cast<const uint8_t *>(data);
    blob.insert(blob.end(), {static_cast<uint8_t>(item.id & 0xff),
                             static_cast<uint8_t>(item.id >> 8),
                             static_cast<uint8_t>(item.type),
                             static_cast<uint8_t>(size)});
    blob.insert(blob.end(), bytes, bytes + size);
    return true;
}

esp_err_t write_blob(const Blob &blob)
{
    Nvs nvs(NVS_READWRITE);
    esp_err_t err = nvs.error();
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs.handle(), kKey, blob.data(), blob.size());
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs.handle());
    }
    return err;
}

std::unexpected<Error> fail(esp_err_t code, std::string message)
{
    return std::unexpected(Error{code, std::move(message)});
}

}  // namespace

Store &store()
{
    static Store instance;
    return instance;
}

esp_err_t Store::init()
{
    Blob saved(kBlobMax);
    size_t len = saved.size();
    Nvs nvs(NVS_READONLY);
    esp_err_t err = nvs.error();
    if (err == ESP_OK) {
        err = nvs_get_blob(nvs.handle(), kKey, saved.data(), &len);
    }
    if (err == ESP_OK) {
        saved.resize(len);
        if (!blob_is_valid(saved)) {
            err = ESP_ERR_INVALID_STATE;
        }
    }

    if (err == ESP_OK) {
        blob_.assign(saved.begin(), saved.end());
    } else {
        blob_.assign(1, kBlobFormat);
        if (err != ESP_ERR_NVS_NOT_FOUND) {
            /* Run on defaults, but do not overwrite what might be recoverable. */
            ESP_LOGE(kTag, "Cannot read saved config (%s); using defaults, read-only",
                     esp_err_to_name(err));
            read_only_ = true;
        }
    }
    return ESP_OK;
}

const Item *Store::find_item(CfgId id) const
{
    for (const Module &module : modules_) {
        for (const Item &item : module.items) {
            if (item.id == id) {
                return &item;
            }
        }
    }
    return nullptr;
}

const Module *Store::find_module(std::string_view name) const
{
    const auto it = std::ranges::find(modules_, name, [](const Module &m) {
        return std::string_view(m.name);
    });
    return it == modules_.end() ? nullptr : &*it;
}

esp_err_t Store::add(Module module)
{
    if (std::string_view(module.name) == "format") {
        return ESP_ERR_INVALID_ARG;
    }
    if (find_module(module.name)) {
        ESP_LOGE(kTag, "Module \"%s\" added twice", module.name);
        return ESP_ERR_INVALID_ARG;
    }
    for (const Item &item : module.items) {
        const auto same_id = [&](const Item &other) { return other.id == item.id; };
        if (item.id == 0 || find_item(item.id) ||
            std::ranges::count_if(module.items, same_id) != 1 ||
            check_value(item, default_value(item)) != nullptr) {
            ESP_LOGE(kTag, "%s.%s: duplicate ID or bad default", module.name, item.key);
            return ESP_ERR_INVALID_ARG;
        }
    }
    modules_.push_back(std::move(module));
    return ESP_OK;
}

Value Store::read_value(const Item &item) const
{
    const size_t pos = find_record(blob_, item.id);
    if (pos < blob_.size() && blob_[pos + 2] == static_cast<uint8_t>(item.type)) {
        const size_t size = blob_[pos + 3];
        const uint8_t *data = blob_.data() + pos + kRecordHeader;
        Value value;
        if (item.type == Type::Str) {
            value = std::string(reinterpret_cast<const char *>(data), size);
        } else if (size == sizeof(int32_t)) {
            int32_t number;
            std::memcpy(&number, data, sizeof(number));
            if (item.type == Type::Int) {
                value = number;
            } else if (number == 0 || number == 1) {
                value = number == 1;
            }
        }
        if (check_value(item, value) == nullptr) {
            return value;
        }
    }
    /* Never written, or no longer valid for this firmware. */
    return default_value(item);
}

Value Store::current(const Item &item) const
{
    std::scoped_lock lock(mutex_);
    return read_value(item);
}

Result<> Store::apply(std::span<const Change> changes)
{
    for (const Change &change : changes) {
        const Item *item = find_item(change.id);
        if (!item) {
            return fail(ESP_ERR_NOT_FOUND, "Unknown config ID " + std::to_string(change.id));
        }
        if (!std::holds_alternative<std::monostate>(change.value)) {
            if (const char *problem = check_value(*item, change.value)) {
                return fail(ESP_ERR_INVALID_ARG, std::string(item->key) + " " + problem);
            }
        }
    }
    if (changes.empty()) {
        return {};
    }

    std::vector<CfgId> changed;    /* IDs whose value in use is now different */
    esp_err_t err = ESP_OK;
    {
        std::scoped_lock lock(mutex_);
        if (read_only_) {
            err = ESP_ERR_INVALID_STATE;
        }
        Blob next = blob_;
        for (const Change &change : changes) {
            if (err != ESP_OK) {
                break;
            }
            const Item &item = *find_item(change.id);
            const bool reset = std::holds_alternative<std::monostate>(change.value);
            if (read_value(item) != (reset ? default_value(item) : change.value)) {
                changed.push_back(item.id);
            }
            if (!edit_blob(next, item, change.value)) {
                err = ESP_ERR_NO_MEM;
            }
        }
        /* Skip the flash write when nothing stored would differ. */
        if (err == ESP_OK && next != blob_) {
            err = write_blob(next);
            if (err == ESP_OK) {
                blob_ = std::move(next);
            }
        }
    }
    if (err != ESP_OK) {
        return fail(err, std::string("Could not save: ") + esp_err_to_name(err));
    }

    for (const Module &module : modules_) {
        const bool affected = std::ranges::any_of(module.items, [&](const Item &item) {
            return std::ranges::find(changed, item.id) != changed.end();
        });
        if (affected && module.on_change) {
            module.on_change();
        }
    }
    return {};
}

Result<std::string> Store::get_text(CfgId id, bool remote) const
{
    const Item *item = find_item(id);
    if (!item) {
        return fail(ESP_ERR_NOT_FOUND, "Unknown config ID " + std::to_string(id));
    }
    if (remote && (item->flags & fSecret)) {
        return fail(ESP_ERR_NOT_ALLOWED, std::string(item->key) + " cannot be read remotely");
    }
    const Value value = current(*item);
    if (const std::string *s = std::get_if<std::string>(&value)) {
        return *s;
    }
    if (const bool *b = std::get_if<bool>(&value)) {
        return std::string(*b ? "1" : "0");
    }
    return std::to_string(std::get<int32_t>(value));
}

Result<> Store::set_text(CfgId id, bool remote, std::string_view text)
{
    const Item *item = find_item(id);
    if (!item) {
        return fail(ESP_ERR_NOT_FOUND, "Unknown config ID " + std::to_string(id));
    }
    if (remote && (item->flags & fSecret)) {
        return fail(ESP_ERR_NOT_ALLOWED, std::string(item->key) + " cannot be set remotely");
    }
    const std::string value(text);
    if (item->type == Type::Str) {
        return set(id, value);
    }
    char *end;
    errno = 0;
    const long long number = std::strtoll(value.c_str(), &end, 10);
    if (end == value.c_str() || *end || errno || number < INT32_MIN || number > INT32_MAX) {
        return fail(ESP_ERR_INVALID_ARG, std::string(item->key) + " must be a number");
    }
    if (item->type == Type::Int) {
        return set(id, static_cast<int32_t>(number));
    }
    if (number != 0 && number != 1) {
        return fail(ESP_ERR_INVALID_ARG, std::string(item->key) + " must be true or false");
    }
    return set(id, number == 1);
}

}  // namespace cfg
