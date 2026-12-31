/* Runs on a PC. See tests/unit/test_web_auth_host.py. */
#include <cstdio>

#include "auth_check.hpp"

using namespace web;
using namespace std::chrono_literals;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main()
{
    const auto ok = parse_basic("Basic QURNSU46MTIzNDU2");
    CHECK(ok && ok->name == "ADMIN" && ok->password == "123456");
    const auto padded = parse_basic("Basic YTpiYw==");
    CHECK(padded && padded->name == "a" && padded->password == "bc");
    CHECK(!parse_basic("") && !parse_basic("Bearer x") && !parse_basic("Basic !!!"));
    CHECK(!parse_basic("Basic YWJj"));      /* no colon */

    LoginLimiter limiter;
    for (int i = 0; i < LoginLimiter::kFreeTries; i++) {
        CHECK(limiter.wait(1, 0ms) == 0s);
        limiter.failed(1, 0ms);
    }
    CHECK(limiter.wait(1, 0ms) == 30s && limiter.wait(2, 0ms) == 0s);
    CHECK(limiter.wait(1, 30s) == 0s);
    limiter.failed(1, 30s);
    CHECK(limiter.wait(1, 31s) == 29s);
    limiter.succeeded(1);
    CHECK(limiter.wait(1, 31s) == 0s);

    std::printf("%d failures\n", failures);
    return failures != 0;
}
