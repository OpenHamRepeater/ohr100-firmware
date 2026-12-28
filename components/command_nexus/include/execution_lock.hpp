/* The one lock that stops interfaces running commands at the same time. */
#pragma once

#include <chrono>

namespace nexus {

/* Not recursive: whoever holds it must not submit another command. */
class ExecutionLock {
public:
    virtual ~ExecutionLock() = default;

    /* false if the lock was still held elsewhere after the timeout. */
    virtual bool try_lock_for(std::chrono::milliseconds timeout) = 0;
    virtual void unlock() = 0;
};

}  // namespace nexus
