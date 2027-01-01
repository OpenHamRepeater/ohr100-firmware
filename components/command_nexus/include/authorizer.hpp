/* What the nexus asks of Auth. Both calls happen with the ExecutionLock held. */
#pragma once

#include "command_types.hpp"

namespace nexus {

class Authorizer {
public:
    virtual ~Authorizer() = default;

    /* May the user now logged in on this interface run this command? */
    virtual bool may_run(InterfaceId source, CommandId command) = 0;

    /* The interface's user did something that needs no permission check. A
     * login that has not timed out yet stays logged in from now. */
    virtual void keep_alive(InterfaceId) {}

    /* True once after the interface's login has ended for being idle. */
    virtual bool take_timeout(InterfaceId) { return false; }
};

/* Stands in until Auth exists, so nothing runs by accident. */
class DenyAll final : public Authorizer {
public:
    bool may_run(InterfaceId, CommandId) override { return false; }
};

}  // namespace nexus
