#include "policy.hpp"

namespace net {

void Policy::start_attempt(int64_t now)
{
    state_ = State::Connecting;
    deadline_ = now + kConnectTimeoutMs;
    connect_pending_ = true;
    /* A short delay lets an earlier disconnect finish. */
    connect_at_ = now + kReconnectDelayMs;
}

void Policy::configure(ApMode mode, bool has_network, bool network_changed, int64_t now)
{
    const bool mode_changed = mode != mode_;
    mode_ = mode;

    if (!has_network || mode == ApMode::Always) {
        state_ = State::Off;
        if (mode_changed || network_changed || !offline_since_) {
            offline_since_ = now;
        }
    } else if (network_changed || state_ == State::Off) {
        offline_since_.reset();     /* AP off while we try the network */
        start_attempt(now);
    } else if (mode_changed && offline_since_) {
        offline_since_ = now;
    }
}

void Policy::connected()
{
    if (state_ != State::Off) {
        state_ = State::Connected;
        offline_since_.reset();
    }
}

void Policy::disconnected(int64_t now)
{
    if (state_ == State::Connected) {
        start_attempt(now);
    } else if (state_ == State::Connecting) {
        connect_pending_ = true;    /* try again until the deadline */
        connect_at_ = now + kReconnectDelayMs;
    }
}

Actions Policy::update(int64_t now, bool ap_has_clients)
{
    Actions actions;
    if (state_ == State::Connecting) {
        if (now >= deadline_) {
            state_ = State::Waiting;
            failed_at_ = now;
            actions.disconnect = true;
            if (!offline_since_) {
                offline_since_ = now;   /* retries do not restart the 30 minutes */
            }
        } else if (connect_pending_ && now >= connect_at_) {
            connect_pending_ = false;
            actions.connect = true;
        }
    }

    actions.ap = mode_ == ApMode::Always ||
                 (mode_ != ApMode::Never && offline_since_ &&
                  (mode_ != ApMode::FallbackTimed || now - *offline_since_ < kApTimeoutMs));

    if (state_ == State::Waiting) {
        const int64_t wait = actions.ap && ap_has_clients ? kBusyRetryMs : kRetryMs;
        if (now - failed_at_ >= wait) {
            state_ = State::Connecting;
            deadline_ = now + kConnectTimeoutMs;
            connect_pending_ = false;
            actions.connect = true;
        }
    }
    return actions;
}

}  // namespace net
