# config_store

Typed settings in NVS, addressed by name (JSON) or numeric ID (serial, DTMF).

## Adding a module

```cpp
#include "config_store.hpp"

enum : uint16_t { kPort1Route = 200, kPort1Enabled = 201 };

static constexpr cfg::Item kItems[] = {
    {.id = kPort1Route, .key = "port1_route", .type = cfg::Type::Int,
     .def_int = 1, .min = 0, .max = 15},          /* bitmask of outputs */
    {.id = kPort1Enabled, .key = "port1_enabled", .type = cfg::Type::Bool,
     .def_int = 1},
};

/* after cfg::store().init(); on_change is optional and may be a lambda */
ESP_ERROR_CHECK(cfg::store().add({.name = "ports", .items = kItems}));
```

## Reading and writing

```cpp
int32_t route = cfg::store().get<int32_t>(kPort1Route).value();

if (auto result = cfg::store().set(kPort1Route, 3); !result) {
    ESP_LOGW("ports", "%s", result.error().message.c_str());
}
```

`value()` aborts on an unknown ID or wrong type, so use it only for your own items.

## Rules

- IDs are permanent. Never renumber or reuse one. Give each module a block of 100.
- Keys and module names can be renamed, but old backup files will then be rejected.
- Only written values are stored, so new defaults reach untouched settings.
- Writes through `apply` and `import_json` are all-or-nothing.
- Mark passwords `cfg::kSecret`.
- All stored values together must fit in 4096 bytes, 4 of which are overhead per value.
- Exceptions are off, so running out of memory aborts. Limit the size of outside input.

## Web backup and restore (not wired up yet)

A download handler sends the result of `export_json(std::nullopt, false)`. An
upload handler reads the body into a `std::string`, with a size limit, and passes
it to `import_json`. Both need authentication first.
