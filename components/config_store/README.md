# config_store

Typed settings in NVS. Each setting is one NVS entry:

| NVS | Comes from | Example |
|---|---|---|
| namespace | module name, hashed if too long | `auth` |
| key | item key, hashed if too long | `ssid` |
| type | item type: `string`, `i32`, `u8` for bool, `u32` for `ip4`, or `blob` | `string` |

Code, serial and JSON all use the name.

`Type::Ip4` holds an IPv4 address as an `esp_ip4_addr_t` (`cfg::Ip4`), stored as
four bytes. It reads and writes as dotted decimal, or empty if not set.

`Type::Blob` holds a component's own binary data. It is never readable as text,
and is exported and imported only if its item provides a `BlobJson`.

## Adding a module

```cpp
#include "config_store.hpp"

static constexpr cfg::Item kItems[] = {
    {.key = "p1.route", .type = cfg::Type::Int,
     .def_int = 1, .min = 0, .max = 15},          /* bitmask of outputs */
    {.key = "p1.enabled", .type = cfg::Type::Bool, .def_int = 1},
};

/* after nvs_flash_init(); on_change is optional and may be a lambda */
ESP_ERROR_CHECK(cfg::store().add({.name = "ports", .items = kItems}));
```

## Reading and writing

```cpp
int32_t route = cfg::store().get<int32_t>("ports.p1.route").value();

if (auto result = cfg::store().set("ports.p1.route", 3); !result) {
    ESP_LOGW("ports", "%s", result.error().message.c_str());
}
```

`value()` aborts on an unknown name or wrong type, so use it only for your own items.

The store does no access control. Command handlers and other callers check
permission before using it.

## Per interface settings

Name them `<module>.<setting>.<interface id>`. `config_per_interface.hpp`
generates the entries, for all interfaces (1-9) or only the radio ports (1-3):

```cpp
static constexpr auto kItems = cfg::join_items(
    std::array{cfg::Item{.key = "enabled", .type = cfg::Type::Bool}},
    cfg::per_interface<"level", 1, 3>({.type = cfg::Type::Int, .max = 9}));

const auto name = cfg::interface_setting("ports.level", 2);   /* "ports.level.2" */
```

## Rules

- Module names and keys can be any length. NVS allows 15 characters, so a longer
  one is stored as the first 15 hex digits of its FNV-1a hash. The mapping is
  logged at startup. Module names cannot contain dots.
- A module name must not clash with another NVS namespace, such as `phy`.
- Renaming a module or key loses its saved value.
- Only written values are stored, so new defaults reach untouched settings.
- `apply` and `import_json` check everything before saving anything. NVS has no
  transactions, so a power cut or write error can still leave a partial update.
- Exports include passwords. Whatever serves them must control access.
- Exceptions are off, so running out of memory aborts. Limit the size of outside input.

## Web backup and restore (not wired up yet)

A download handler sends the result of `export_json(std::nullopt)`. An
upload handler reads the body into a `std::string`, with a size limit, and passes
it to `import_json`. Both need authentication first.
