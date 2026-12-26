#include "dns_reply.hpp"

#include <algorithm>

namespace net {

size_t dns_reply(std::span<const uint8_t> query, std::span<uint8_t> reply,
                 std::span<const uint8_t, 4> address)
{
    constexpr size_t kHeader = 12;
    constexpr size_t kAnswer = 16;
    /* Only ordinary queries with exactly one question. */
    if (query.size() < kHeader || (query[2] & 0xf8) != 0 || query[4] != 0 || query[5] != 1) {
        return 0;
    }
    size_t pos = kHeader;
    while (pos < query.size() && query[pos] != 0) {
        if (query[pos] & 0xc0) {
            return 0;       /* no compression in a question */
        }
        pos += query[pos] + 1;
    }
    pos += 5;               /* end of name, type and class */
    if (pos > query.size() || pos + kAnswer > reply.size()) {
        return 0;
    }
    const bool is_a = query[pos - 4] == 0 && query[pos - 3] == 1;

    /* Header and question only, dropping anything extra the client sent. */
    std::ranges::copy(query.first(pos), reply.begin());
    reply[2] = 0x80 | (query[2] & 0x01);    /* response; keep "recursion desired" */
    reply[3] = 0x80;
    reply[6] = 0;
    reply[7] = is_a ? 1 : 0;                /* other types: no records */
    std::ranges::fill(reply.subspan(8, 4), 0);
    if (!is_a) {
        return pos;
    }
    const uint8_t answer[] = {0xc0, kHeader, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4};
    std::ranges::copy(answer, reply.begin() + pos);
    std::ranges::copy(address, reply.begin() + pos + sizeof(answer));
    return pos + kAnswer;
}

}  // namespace net
