/*
 * Settings that exist once per interface or radio port.
 *
 * The full name is "<module>.<setting>.<interface id>", such as
 * "auth.timeout.4". Each is an ordinary Item, so defaults, validation, export
 * and import work as for any other setting.
 */
#pragma once

#include <array>

#include "config_store.hpp"

namespace cfg {

/* A string literal usable as a template argument. */
template <size_t N>
struct KeyText {
    char text[N];
    constexpr KeyText(const char (&source)[N])
    {
        for (size_t i = 0; i < N; i++) {
            text[i] = source[i];
        }
    }
};

/* "<Setting>.<Id>", built at compile time so it lives forever. */
template <KeyText Setting, uint8_t Id>
inline constexpr auto kInterfaceKey = [] {
    static_assert(Id <= 9, "interface IDs are one digit");
    constexpr size_t length = sizeof(Setting.text) - 1;
    std::array<char, length + 3> key{};
    for (size_t i = 0; i < length; i++) {
        key[i] = Setting.text[i];
    }
    key[length] = '.';
    key[length + 1] = static_cast<char>('0' + Id);
    return key;
}();

/* One copy of prototype for each interface from First to Last. Its key is
 * replaced. */
template <KeyText Setting, uint8_t First, uint8_t Last>
constexpr auto per_interface(Item prototype)
{
    static_assert(First <= Last);
    std::array<Item, Last - First + 1> items{};
    [&]<size_t... I>(std::index_sequence<I...>) {
        ((items[I] = prototype, items[I].key = kInterfaceKey<Setting, First + I>.data()), ...);
    }(std::make_index_sequence<Last - First + 1>{});
    return items;
}

/* A module takes one list, so combine single and per interface items. */
template <size_t... N>
constexpr auto join_items(const std::array<Item, N> &...lists)
{
    std::array<Item, (N + ...)> all{};
    size_t at = 0;
    (
        [&] {
            for (const Item &item : lists) {
                all[at++] = item;
            }
        }(),
        ...);
    return all;
}

/* The full name of one interface's copy, for get() and set(). */
inline std::string interface_setting(std::string_view module_and_setting, uint8_t id)
{
    return std::string(module_and_setting) + "." + std::to_string(id);
}

}  // namespace cfg
