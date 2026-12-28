/* What the nexus asks of Auth. Both calls happen with the ExecutionLock held. */
#pragma once

#include "command_types.hpp"

namespace nexus {

class Authorizer {
public:
    virtual ~Authorizer() = default;

    /* May the user now logged in on this interface run this command? */
    virtual bool may_run(InterfaceId source, CommandId command) = 0;
};

/* Stands in until Auth exists, so nothing runs by accident. */
class DenyAll final : public Authorizer {
public:
    bool may_run(InterfaceId, CommandId) override { return false; }
};

}  // namespace nexus
