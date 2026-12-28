/*
 * The saved form of Auth's data. Numbers are little endian.
 *
 *   version(1)
 *   user count(1), then each: id(1) name(len 1) hash(len 1)
 *                             command count(2) commands(2 each)
 *   timeout count(1), then each: interface(1) seconds(2)
 */
#include "auth.hpp"

namespace auth {
namespace {

constexpr uint8_t kFormatVersion = 1;

void put(std::vector<uint8_t> &out, uint32_t value, size_t bytes)
{
    for (size_t i = 0; i < bytes; i++) {
        out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    }
}

void put_text(std::vector<uint8_t> &out, const std::string &text)
{
    put(out, text.size(), 1);
    out.insert(out.end(), text.begin(), text.end());
}

/* Reads in order. After running short, ok is false and everything reads as 0. */
struct Reader {
    const std::vector<uint8_t> &in;
    size_t at = 0;
    bool ok = true;

    uint32_t number(size_t bytes)
    {
        ok = ok && bytes <= in.size() - at;
        uint32_t value = 0;
        for (size_t i = 0; ok && i < bytes; i++) {
            value |= static_cast<uint32_t>(in[at++]) << (8 * i);
        }
        return value;
    }
    std::string text()
    {
        const size_t size = number(1);
        ok = ok && size <= in.size() - at;
        if (!ok) {
            return {};
        }
        const std::string value(in.begin() + at, in.begin() + at + size);
        at += size;
        return value;
    }
};

}  // namespace

std::vector<uint8_t> Auth::encode(const Data &data)
{
    std::vector<uint8_t> out;
    /* order and number of bytes
    * 1: version
    * 1: number of users
    * (per user:)
    *  1: user ID
    *  1: namename length (U)
    *  U: username
    *  1: password hash size (P)
    *  P: password hash
    *  2: lumber of command entries (C)
    *  2*C: command ID(s)
    * 1: number of timeouts
    * (per timeout:)
    *  1: interface ID
    *  2: timeout length
    */
    put(out, kFormatVersion, 1);
    put(out, data.users.size(), 1);
    for (const auto &[id, user] : data.users) {
        put(out, id, 1);
        put_text(out, user.name);
        put_text(out, user.password_hash);
        put(out, user.commands.size(), 2);
        for (const auto command : user.commands) {
            put(out, command, 2);
        }
    }
    put(out, data.timeouts.size(), 1);
    for (const auto &[interface, timeout] : data.timeouts) {
        put(out, interface, 1);
        put(out, timeout.count(), 2);
    }
    return out;
}

bool Auth::decode(const std::vector<uint8_t> &bytes, Data &data)
{
    Reader in{bytes};
    if (in.number(1) != kFormatVersion) {
        return false;
    }
    Data result;
    for (size_t users = in.number(1); in.ok && users > 0; users--) {
        const auto id = static_cast<UserId>(in.number(1));
        User user;
        user.name = in.text();
        user.password_hash = in.text();
        for (size_t count = in.number(2); in.ok && count > 0; count--) {
            user.commands.insert(static_cast<nexus::CommandId>(in.number(2)));
        }
        result.users[id] = std::move(user);
    }
    for (size_t count = in.number(1); in.ok && count > 0; count--) {
        const auto interface = static_cast<nexus::InterfaceId>(in.number(1));
        result.timeouts[interface] = std::chrono::seconds(in.number(2));
    }
    if (!in.ok || in.at != bytes.size() || !result.users.contains(kNobody) ||
        !result.users.contains(kAdmin)) {
        return false;
    }
    data = std::move(result);
    return true;
}

}  // namespace auth
