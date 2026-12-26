/*
 * Decides when to join the network and when to run the access point. It has no
 * ESP-IDF dependencies, so host_test/ can run it with a simulated clock.
 */
#pragma once

#include <cstdint>
#include <optional>

#include "network.hpp"

namespace net {

struct Actions {
    bool ap = false;            /* the access point should be on */
    bool connect = false;       /* start a connection attempt now */
    bool disconnect = false;    /* give up on the current attempt */
};

class Policy {
public:
    static constexpr int64_t kConnectTimeoutMs = 20'000;
    static constexpr int64_t kReconnectDelayMs = 1'000;
    static constexpr int64_t kRetryMs = 30'000;
    /* Retrying disturbs access point users, so do it less while there are any. */
    static constexpr int64_t kBusyRetryMs = 5 * 60'000;
    static constexpr int64_t kApTimeoutMs = 30 * 60'000;

    /* At startup and whenever settings change. */
    void configure(ApMode mode, bool has_network, bool network_changed, int64_t now);
    void connected();
    void disconnected(int64_t now);
    /* Call regularly. */
    Actions update(int64_t now, bool ap_has_clients);

    /* Whether the client (station) side of the radio is needed. */
    bool station_enabled() const { return state_ != State::Off; }

private:
    enum class State { Off, Connecting, Connected, Waiting };

    void start_attempt(int64_t now);

    ApMode mode_ = ApMode::Fallback;
    State state_ = State::Off;
    bool connect_pending_ = false;
    int64_t connect_at_ = 0;
    int64_t deadline_ = 0;
    int64_t failed_at_ = 0;
    std::optional<int64_t> offline_since_;  /* set while the AP is wanted */
};

}  // namespace net
