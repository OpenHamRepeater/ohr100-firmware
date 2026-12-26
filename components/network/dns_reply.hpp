#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace net {

/* Answer any A query with address (4 bytes, network order). Returns the reply
 * length, or 0 to send nothing. */
size_t dns_reply(std::span<const uint8_t> query, std::span<uint8_t> reply,
                 std::span<const uint8_t, 4> address);

}  // namespace net
