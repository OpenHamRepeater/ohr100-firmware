/* Fixed interface numbering: radio ports 1-3, UART 4, Telnet 5-9. */
#pragma once

#include <cstdint>

namespace nexus {

using InterfaceId = uint8_t;

inline constexpr InterfaceId kFirstRadioInterface = 1;
inline constexpr InterfaceId kLastRadioInterface = 3;
inline constexpr InterfaceId kUartInterface = 4;
inline constexpr InterfaceId kFirstTelnetInterface = 5;
/* A target interface is one digit on the wire, so 9 is the highest possible. */
inline constexpr InterfaceId kLastTelnetInterface = 9;

constexpr bool is_valid_interface(InterfaceId id) noexcept
{
    return id >= kFirstRadioInterface && id <= kLastTelnetInterface;
}

constexpr bool is_radio_interface(InterfaceId id) noexcept
{
    return id >= kFirstRadioInterface && id <= kLastRadioInterface;
}

constexpr bool is_text_interface(InterfaceId id) noexcept
{
    return id >= kUartInterface && id <= kLastTelnetInterface;
}

}  // namespace nexus
