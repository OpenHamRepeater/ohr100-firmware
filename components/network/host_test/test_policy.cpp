/* Runs on a PC, from components/network:
 *   g++ -std=c++23 -Wall -I. -Iinclude -Ihost_test/stub host_test/test_policy.cpp \
 *       policy.cpp dns_reply.cpp -o /tmp/t && /tmp/t
 */
#include <cstdio>
#include <vector>

#include "dns_reply.hpp"
#include "ipv4.hpp"
#include "policy.hpp"

using namespace net;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

/* Step the clock as the manager does, noting the last result. */
struct Sim {
    Policy policy;
    int64_t now = 0;
    bool clients = false;
    int connects = 0;
    bool ap = false;

    void run(int64_t ms)
    {
        for (const int64_t end = now + ms; now < end; now += 500) {
            const Actions a = policy.update(now, clients);
            ap = a.ap;
            connects += a.connect;
        }
    }
    void configure(ApMode mode, bool has, bool changed = true)
    {
        policy.configure(mode, has, changed, now);
    }
};

constexpr int64_t kMinute = 60'000;

int main()
{
    CHECK(cfg::parse_ipv4("192.168.1.20") == 0xc0a80114u);
    for (const char *bad : {"", "1.2.3", "1.2.3.4.5", "1.2.3.256", "1.2.3.04", "1..2.3", "a.b.c.d"}) {
        CHECK(!cfg::parse_ipv4(bad));
    }
    CHECK(cfg::is_host_address("10.0.0.1") && !cfg::is_host_address("0.0.0.0") &&
          !cfg::is_host_address("224.0.0.1") && !cfg::is_host_address("127.0.0.1"));

    {   /* factory default: AP stays on, nothing to join */
        Sim s;
        s.configure(ApMode::Fallback, false);
        s.run(120 * kMinute);
        CHECK(s.ap && s.connects == 0 && !s.policy.station_enabled());
    }
    {   /* joining: AP off at once; comes back after a failed attempt */
        Sim s;
        s.configure(ApMode::Fallback, false);
        s.run(1000);
        s.configure(ApMode::Fallback, true);
        s.run(2000);
        CHECK(!s.ap && s.connects == 1);
        s.run(19'000);
        CHECK(s.ap);
        s.run(31'000);
        CHECK(s.ap && s.connects == 2);     /* retries with the AP still up */
        s.policy.connected();
        s.run(1000);
        CHECK(!s.ap);
        s.policy.disconnected(s.now);       /* lost later: retry before the AP */
        s.run(5000);
        CHECK(!s.ap && s.connects == 3);
        s.run(20'000);
        CHECK(s.ap);
    }
    {   /* an early rejection is retried until the deadline */
        Sim s;
        s.configure(ApMode::Fallback, true);
        s.run(2000);
        s.policy.disconnected(s.now);
        s.run(2000);
        CHECK(!s.ap && s.connects == 2);
    }
    {   /* AP users slow the retries */
        Sim s;
        s.configure(ApMode::Fallback, true);
        s.run(25'000);
        s.clients = true;
        s.run(4 * kMinute);
        CHECK(s.connects == 1);
        s.run(2 * kMinute);
        CHECK(s.connects == 2);
    }
    {   /* mode 2: 30 minutes, not restarted by retries; a new loss restarts it */
        Sim s;
        s.configure(ApMode::FallbackTimed, true);
        s.run(29 * kMinute);
        CHECK(s.ap);
        s.run(2 * kMinute);
        CHECK(!s.ap);
        const int before = s.connects;
        s.run(2 * kMinute);
        CHECK(!s.ap && s.connects > before);    /* still trying to join */
        s.policy.connected();
        s.run(1000);
        s.policy.disconnected(s.now);
        s.run(25'000);
        CHECK(s.ap);
    }
    {   /* mode 1 never joins; mode 0 never runs the AP */
        Sim s;
        s.configure(ApMode::Always, true);
        s.run(60 * kMinute);
        CHECK(s.ap && s.connects == 0 && !s.policy.station_enabled());
        Sim n;
        n.configure(ApMode::Never, true);
        n.run(5 * kMinute);
        CHECK(!n.ap && n.connects > 1);
        n.configure(ApMode::Never, false);
        n.run(1000);
        CHECK(!n.ap && !n.policy.station_enabled());
    }
    {   /* changing an unrelated setting keeps the connection */
        Sim s;
        s.configure(ApMode::Fallback, true);
        s.run(2000);
        s.policy.connected();
        s.configure(ApMode::FallbackTimed, true, false);
        s.run(5000);
        CHECK(!s.ap && s.connects == 1);
    }
    {   /* DNS */
        const uint8_t ip[4] = {192, 168, 4, 1};
        std::vector<uint8_t> q = {0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                                  3, 'a', 'b', 'c', 0, 0, 1, 0, 1};
        std::vector<uint8_t> r(512);
        CHECK(dns_reply(q, r, ip) == q.size() + 16 && r[7] == 1 && r[r.size() - 1] == 0);
        CHECK(r[q.size() + 12] == 192 && r[q.size() + 15] == 1);
        q[q.size() - 3] = 28;                           /* AAAA */
        CHECK(dns_reply(q, r, ip) == q.size() && r[7] == 0);
        for (size_t n = 0; n < q.size(); n++) {         /* truncated */
            CHECK(dns_reply({q.data(), n}, r, ip) == 0);
        }
        q[12] = 200;                                    /* bad label */
        CHECK(dns_reply(q, r, ip) == 0);
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
