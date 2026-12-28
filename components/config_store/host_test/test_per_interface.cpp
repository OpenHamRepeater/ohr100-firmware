#include <cstdio>
#include <string_view>
#include <utility>

#include "config_per_interface.hpp"

using namespace cfg;
using std::string_view;

static constexpr auto kSingle = std::array{Item{.key = "users", .type = Type::Blob, .max = 10}};
static constexpr auto kPorts = per_interface<"level", 1, 3>(
    {.type = Type::Int, .def_int = 5, .min = 0, .max = 9});
static constexpr auto kAll = join_items(kSingle, kPorts);

static_assert(kPorts.size() == 3 && kAll.size() == 4);
static_assert(string_view(kPorts[0].key) == "level.1");
static_assert(string_view(kPorts[2].key) == "level.3");
static_assert(kPorts[1].type == Type::Int && kPorts[1].def_int == 5 && kPorts[1].max == 9);
static_assert(string_view(kAll[0].key) == "users" && string_view(kAll[3].key) == "level.3");

int main()
{
    if (interface_setting("auth.timeout", 4) != "auth.timeout.4") {
        std::printf("FAIL interface_setting\n");
        return 1;
    }
    return 0;
}
