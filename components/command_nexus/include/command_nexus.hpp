#pragma once

#include <string>
#include <string_view>

#include "command_queue.hpp"
#include "command_registry.hpp"
#include "command_types.hpp"

namespace nexus {

class Nexus {
public:
    Nexus(InterfaceId interface_id, const CommandRegistry &registry,
          SharedCommandQueue &queue, AuthorizationHandler authorize,
          CompletionHandler completion);

    /* Input must be one complete command, without CR/LF or the DTMF 'D' terminator. */
    [[nodiscard]] AdmissionResult submit(std::string_view input);

    [[nodiscard]] InterfaceId interface_id() const noexcept { return interface_id_; }
    [[nodiscard]] Mode mode() const noexcept { return mode_; }

    /* Invoke from an authorized Nexus-owned mode-switch command handler. */
    [[nodiscard]] CommandResult set_mode(Mode mode);

private:
    [[nodiscard]] AdmissionResult enqueue(CommandId permission_id,
                                          CommandHandler handler,
                                          std::string arguments);
    [[nodiscard]] AdmissionResult reject(ErrorCode code, std::string message) const;

    InterfaceId interface_id_;
    const CommandRegistry &registry_;
    SharedCommandQueue &queue_;
    AuthorizationHandler authorize_;
    CompletionHandler completion_;
    Mode mode_ = Mode::Command;
};

/* Decode pairs of decimal ASCII values used by the DTMF argument protocol. */
[[nodiscard]] CommandResult decode_dtmf_ascii(std::string_view encoded,
                                              std::string &decoded);

}  // namespace nexus
