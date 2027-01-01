/* One per interface: takes a complete command and returns its result. */
#pragma once

#include <chrono>
#include <functional>
#include <string_view>

#include "authorizer.hpp"
#include "command_registry.hpp"
#include "execution_lock.hpp"

namespace nexus {

inline constexpr std::chrono::milliseconds kDefaultBusyTimeout{2000};

class Nexus {
public:
    /* The registry, lock and authorizer are shared by all instances and must
     * outlive them. id must be a valid interface. */
    Nexus(InterfaceId id, const CommandRegistry &registry, ExecutionLock &lock,
          Authorizer &authorizer,
          std::chrono::milliseconds busy_timeout = kDefaultBusyTimeout);

    /* Run one command on the calling task. The lock is free again on return,
     * so the caller can safely do slow output with the result. */
    CommandResult submit(std::string_view input);

    /* Run a CLI line under the shared lock. Registered textual prefixes are
     * matched longest-first, and need the permission they registered with. */
    CommandResult submit_cli(std::string_view input);

    /* run_locked(), but only with the permission. */
    CommandResult run_permitted(CommandId permission,
                                const std::function<CommandResult()> &work);

    /* Run other work that must not overlap commands, such as CLI mode's.
     * Returns BUSY, without running it, on the same timeout. */
    CommandResult run_locked(const std::function<CommandResult()> &work);

    /* Authorizer::keep_alive() for this interface. Skipped, without waiting, if busy. */
    void keep_alive();

    /* Authorizer::take_timeout() for this interface. False if busy. */
    bool take_timeout();

    InterfaceId id() const noexcept { return id_; }

private:
    const InterfaceId id_;
    const CommandRegistry &registry_;
    ExecutionLock &lock_;
    Authorizer &authorizer_;
    const std::chrono::milliseconds busy_timeout_;
};

}  // namespace nexus
