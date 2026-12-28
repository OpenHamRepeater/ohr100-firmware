/* Runs on a PC. See tests/unit/test_nexus_host.py. */
#include <cstdio>

#include "command_registry.hpp"

using namespace nexus;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static bool failed_with(const CommandResult &result, ErrorCode code)
{
    return result.errorCode == static_cast<uint8_t>(code) && !result.message.empty();
}

static CommandResult ok_handler(InterfaceId, std::string_view)
{
    return CommandResult::success();
}

static void test_interfaces()
{
    for (int id = 0; id <= 255; id++) {
        const auto i = static_cast<InterfaceId>(id);
        CHECK(is_radio_interface(i) == (id >= 1 && id <= 3));
        CHECK(is_text_interface(i) == (id >= 4 && id <= 9));
        CHECK(is_valid_interface(i) == (id >= 1 && id <= 9));
    }
}

static void test_parse_command()
{
    auto p = parse_command(1, "100");
    CHECK(p && p->id == 100 && p->arguments.empty());
    p = parse_command(1, "999875\r\n");
    CHECK(p && p->id == 999 && p->arguments == "875");
    /* Spaces are stripped from text interfaces only, even inside the ID. */
    p = parse_command(kUartInterface, " 1 23 87 49 ");
    CHECK(p && p->id == 123 && p->arguments == "8749");
    p = parse_command(1, "123 4");
    CHECK(p && p->arguments == " 4");
    p = parse_command(2, "123A*#");
    CHECK(p && p->arguments == "A*#");

    for (const char *bad : {"", "1", "12", "12A", "A23", "-12", "\r\n"}) {
        const auto r = parse_command(1, bad);
        CHECK(!r && failed_with(r.error(), ErrorCode::InvalidArgument));
    }
    for (const char *reserved : {"000", "001", "099"}) {
        const auto r = parse_command(1, reserved);
        CHECK(!r && failed_with(r.error(), ErrorCode::UnknownCommand));
    }
}

static void test_trailing_target()
{
    auto r = parse_trailing_target("0800", 4);
    CHECK(r && !r->target && r->arguments == "0800");
    r = parse_trailing_target("08002", 4);
    CHECK(r && r->target == 2 && r->arguments == "0800");
    r = parse_trailing_target("9", 0);
    CHECK(r && r->target == 9 && r->arguments.empty());
    r = parse_trailing_target("", 0);
    CHECK(r && !r->target);
    for (const char *bad : {"", "080", "080022", "08000", "0800A"}) {
        CHECK(!parse_trailing_target(bad, 4));
    }
}

static void test_digits_and_text()
{
    CHECK(parse_digits("007", 3) == 7u);
    CHECK(parse_digits("01", 2) == 1u);
    CHECK(!parse_digits("7", 3));
    CHECK(!parse_digits("0007", 3));
    CHECK(!parse_digits("0x1", 3));
    CHECK(!parse_digits("", 0));

    const auto call = decode_ascii("8749656667");
    CHECK(call && *call == "W1ABC");
    const auto limits = decode_ascii("3299");
    CHECK(limits && *limits == " c");
    CHECK(decode_ascii("") && decode_ascii("")->empty());
    for (const char *bad : {"8", "874", "31", "00", "8A", "-1"}) {
        CHECK(!decode_ascii(bad));
    }
}

static void test_registry()
{
    CommandRegistry registry;
    CHECK(registry.add({100, "first", ok_handler}) == RegisterError::None);
    CHECK(registry.add({999, "last", ok_handler}) == RegisterError::None);
    for (const CommandId reserved : {0, 1, 99, 1000}) {
        CHECK(registry.add({reserved, "bad", ok_handler}) == RegisterError::BadId);
        CHECK(!registry.find(reserved));
    }
    CHECK(registry.add({101, "none", nullptr}) == RegisterError::NoHandler);
    CHECK(registry.add({100, "again", ok_handler}) == RegisterError::Duplicate);
    CHECK(!registry.find(101));

    const Command *first = registry.find(100);
    CHECK(first && first->name == "first");     /* duplicate did not replace it */
    CHECK(!first->get_target_interface);
    for (CommandId id = 101; id < 300; id++) {
        CHECK(registry.add({id, "more", ok_handler}) == RegisterError::None);
    }
    CHECK(registry.find(100) == first);         /* pointer survived the adds */
    CHECK(first->handler(1, "").ok());
}

int main()
{
    test_interfaces();
    test_parse_command();
    test_trailing_target();
    test_digits_and_text();
    test_registry();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
