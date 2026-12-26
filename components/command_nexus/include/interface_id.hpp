#pragma once

#include <cstdint>
#include <optional>

#include "command_types.hpp"

namespace nexus {

inline constexpr InterfaceId kFirstRadioInterface = 1;
inline constexpr InterfaceId kLastRadioInterface = 3;
inline constexpr InterfaceId kUartInterface = 4;
inline constexpr InterfaceId kFirstTelnetInterface = 5;

constexpr bool is_radio_interface(InterfaceId id) noexcept
{
    return id >= kFirstRadioInterface && id <= kLastRadioInterface;
}

constexpr bool is_text_interface(InterfaceId id) noexcept
{
    return id >= kUartInterface;
}

/* Returns a one-based radio port number, or nullopt for a non-radio ID. */
constexpr std::optional<uint8_t> radio_port_for_interface(InterfaceId id) noexcept
{
    return is_radio_interface(id) ? std::optional<uint8_t>{id} : std::nullopt;
}

constexpr InterfaceId telnet_interface_for_index(uint8_t index) noexcept
{
    return static_cast<InterfaceId>(kFirstTelnetInterface + index);
}

}  // namespace nexus
