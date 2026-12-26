# OHR100 Firmware: Command Nexus Implementation Plan

## 1. Purpose and scope

This document describes the agreed architecture and implementation plan for command handling in the OHR100 firmware. It covers command registration and dispatch, DTMF and text interfaces, authorization, configuration access, command execution, UART and Telnet consoles, and migration of the existing command/configuration code.

The design goals are to:

- Give all command sources a consistent command-dispatch path.
- Keep interface input handling separate from command execution.
- Serialize command execution through one shared queue.
- Let components own their commands and configuration registrations.
- Centralize authorization in the Auth component.
- Return consistent structured results to text and audio interfaces.
- Keep the existing configuration store responsible for validation, storage, defaults, and persistence.

This plan does not define the detailed CLI command vocabulary or syntax beyond the prefix-registration mechanism. CLI mode is included as an architectural capability, but its full design can be completed separately.

## 2. Agreed design decisions

| Area | Decision |
|---|---|
| Command IDs | Numeric IDs, represented as three decimal characters in command mode; valid ordinary IDs are in the range `001`–`999`. `000` is reserved for Auth's wildcard/special use and is not registered as an ordinary command. |
| Command parsing | In command mode, Nexus consumes the first three characters as the command ID and passes the remaining input to the handler as its argument string. |
| Get/set commands | Getters and setters are separate command IDs. Command inversion is out of scope. |
| Command registration | Components register command handlers with Nexus. Components can also register simple configuration items for Nexus's built-in simple-config handler. |
| Handler interface | The first handler argument is `interface_id`. A port-specific handler can derive its radio port from it; a general handler can ignore it. |
| Authorization | Auth owns users, sessions, permissions, login/logout, and authorization decisions. Nexus checks command permission before submitting a command to the queue. The simple-config handler also checks the config ID permission. |
| Permission model | Each user ID maps to a list of allowed command IDs and a list of allowed config IDs. |
| Execution | Each interface has its own Nexus instance. All Nexus instances submit work to one shared FIFO command queue and one execution worker. |
| Queue full | Reject the new command with a `BUSY` result. Never silently discard it. |
| Login/logout ordering | Login and logout are ordinary FIFO commands submitted at the back of the queue. The possible authorization race described in Section 8 is accepted. |
| Radio interface IDs | `1`–`3`, corresponding to the three radio ports. These are DTMF-only and use audio output. |
| UART interface ID | `4`. This is text-based and can support CLI mode. |
| Telnet interface IDs | `5` and higher, one ID per configured Telnet port/session slot. These are text-based and can support CLI mode. |
| Interface classification | IDs `<= 3` are radio/DTMF/audio interfaces. IDs `> 3` are text interfaces. Use helper functions rather than scattering literal comparisons. |
| DTMF command completion | The radio/DTMF side submits a complete command to Nexus when COS is released or DTMF `D` is received as end-of-line. |
| Text command completion | A newline ends a command. Accept CR, LF, and CR/LF. |
| Initial mode | Every interface starts in command mode. Nexus provides a command to switch a text interface to CLI mode. |
| Telnet defaults | Telnet is disabled by default with an interface count of `0`. |
| Telnet configuration | Provide a configured interface count and starting TCP port. Enforce a compile-time maximum. Map ports and interface IDs sequentially. |
| Telnet connection count | Each configured TCP port accepts at most one active connection. Reducing the configured count closes connections for the removed interfaces. |
| Telnet security | Telnet is unencrypted and must only be enabled on a trusted LAN or VPN. |
| Config item security | Remove the `secret` flag. Access to configuration values is controlled through Auth permissions. |

## 3. High-level architecture

```text
 Radio port 1 ── DTMF input/completion ── Nexus instance (interface 1) ─┐
 Radio port 2 ── DTMF input/completion ── Nexus instance (interface 2) ─┤
 Radio port 3 ── DTMF input/completion ── Nexus instance (interface 3) ─┤
 UART console ── line input ───────────── Nexus instance (interface 4) ─┤
 Telnet port(s) ── line input ─────────── Nexus instance (interface 5+) ─┘
                                                                         │
                                        Shared command registry ────────┤
                                        Auth authorization checks ──────┤
                                                                         ▼
                                                            Shared FIFO queue
                                                                         │
                                                               Queue worker
                                                                         │
                                                        Registered component handler
                                                                         │
                                                               CommandResult
                                                                         │
                                                      Response routed to source interface
```

Each Nexus instance owns the state for its interface, including its current mode and transport/session association. The command registry and execution queue are shared. The queue worker executes one command at a time, so commands from different interfaces cannot execute concurrently and conflict over shared firmware state.

The input/transport code is responsible for collecting a complete command line or DTMF command. Nexus is responsible for parsing, authorization, queue admission, and command-mode/CLI-mode dispatch. Component handlers perform the requested operation and return a result; they should not write directly to UART, sockets, or radio audio outputs.

## 4. Core types and result handling

### 4.1 Command identifiers

Introduce a strongly typed command ID, for example:

```cpp
using CommandId = uint16_t;
constexpr CommandId kAuthWildcardCommandId = 0;
constexpr CommandId kMaxCommandId = 999;
```

Validate IDs at registration time and when parsing input. Ordinary command registrations must use IDs `1` through `999`; `000` remains reserved for Auth's special/wildcard semantics. The wire/text command-mode representation is exactly three decimal characters, including leading zeroes.

Configuration IDs are a separate identifier namespace. Do not impose the three-character command-ID limit on config IDs unless the existing configuration-store type or a later protocol decision requires it.

### 4.2 CommandResult

Every handler returns a structured `CommandResult`. At minimum it contains:

```cpp
struct CommandResult {
    uint8_t errorCode;
    std::string message;
};
```

Use `errorCode == 0` for success and nonzero values for generic error categories. Define named constants or an enum with `uint8_t` as the underlying type, while retaining the requested `uint8_t` field in the result structure.

Initial error categories should include at least:

- `BUSY`: shared command queue is full.
- `UNKNOWN_COMMAND`: command ID is not registered.
- `NOT_AUTHORIZED`: Auth denies the command or config access.
- `INVALID_ARGUMENT`: arguments do not satisfy the command's requirements.
- `INVALID_STATE`: command cannot run in the current firmware state.
- `INTERNAL_ERROR`: unexpected failure.

The exact numeric assignments should be centralized and documented. Component handlers may return more specific human-readable `message` values, but should use the common error categories for machine/audio handling.

For text interfaces, display the message. For radio/audio interfaces, use the error code to select a generic prerecorded or voice-synthesized response. The message can also be retained in logs for diagnosis. Do not require radio interfaces to speak the detailed text message.

Queue admission failures such as `BUSY` occur before a worker executes the command. Nexus must still produce and route a normal `CommandResult` for them.

## 5. Registration and dispatch model

### 5.1 Component-owned registration

Each component registers its commands and any simple configuration items during system initialization. Registration data should have static or otherwise stable lifetime; Nexus should not retain pointers to temporary registration objects.

A component can register:

1. Numeric command IDs with their handler functions and any required metadata.
2. Simple single-value `cfg::Item` definitions that Nexus can expose through its built-in simple-config getter/setter handlers.
3. Optional textual command prefixes for CLI mode, with a handler that receives the interface ID and the remainder of the input.

A component that needs behavior more complex than reading or writing a single config value owns a custom command handler.

### 5.2 Handler interface

Handlers receive `interface_id` as their first argument. They also receive the parsed arguments and, where useful, a command context containing session/user information and cancellation or response metadata.

A radio-specific handler may use the interface ID to determine the corresponding radio port. General-purpose handlers should not assume the interface is a radio port.

Handlers return `CommandResult`. They must not directly send output over the originating UART, Telnet socket, or radio audio path. This keeps handlers independent of transport and lets Nexus route results consistently.

### 5.3 Command-mode parsing

In command mode:

1. Nexus requires at least three characters.
2. The first three characters must all be decimal digits.
3. Nexus parses those three characters as the `CommandId`.
4. Nexus looks up the registered handler.
5. The remaining input is passed to the handler as the argument string.
6. Nexus asks Auth whether the interface's current user may execute the command.
7. Only an authorized command is submitted to the shared queue.

Remove transport line terminators before parsing. Preserve the command's argument content rather than applying command-specific parsing in Nexus. Each handler owns interpretation and validation of its arguments.

Reject malformed IDs and unregistered IDs with appropriate generic error codes and useful text messages. The exact response for reserved ID `000` is handled by the Auth-specific design; it must not accidentally dispatch to an ordinary component handler.

### 5.4 Simple-config handler

Nexus owns generic simple-config getter and setter handlers, each with its own command ID. The config ID is supplied as an argument to identify the registered setting. The getter reads one registered value; the setter parses the value and delegates validation and storage to `cfg::Store`.

A config item is eligible for simple-config handling only when a component explicitly registers it and it represents a supported single-value setting. Complex operations remain component-owned commands.

The Nexus simple-config handlers must:

- Resolve the config ID against the registered configuration items.
- Check the relevant getter/setter command permission through Auth.
- Check the user's permission for the requested config ID through Auth.
- Use the configuration store's existing type parsing, validation, defaults, and persistence behavior.
- Return a structured result with a useful message.

Read/write authorization is deliberately composed from both command and config permissions:

| Operation | Required permissions |
|---|---|
| Read a config value | Getter command ID **and** config ID |
| Write a config value | Getter command ID **and** setter command ID **and** config ID |

This means a user must be allowed to use both the simple-config getter and setter commands, as well as the config ID, to read and write that value. If only getter permission plus config permission is granted, the user can read but not write.

The `secret` property/flag should be removed from config-item definitions and all logic that depends on it. Authorization becomes the control for disclosure and modification.

### 5.5 CLI text-prefix registration

In CLI mode, components may register textual prefixes, for example `wifi set `. Nexus matches the registered prefix, removes the matched prefix, and passes the remaining string to the component handler. The handler receives the interface ID and the remaining text.

Use longest-prefix matching so a more-specific command wins over a general prefix. Reject duplicate or conflicting registrations at startup. The detailed CLI grammar, case sensitivity, quoting/escaping rules, and help/completion behavior are intentionally deferred to a later CLI design phase.

Only text interfaces (IDs greater than 3) can enter CLI mode. Radio interfaces remain DTMF command-mode interfaces.

## 6. Auth and permission model

The Auth component owns:

- User IDs and account records.
- Authentication credentials and login/logout behavior.
- Per-interface authenticated session state.
- Login inactivity timeout and session expiration.
- User creation and permission-management commands.
- Authorization decisions for command IDs and config IDs.

The permission mapping is conceptually:

```text
user_id -> {
    allowed_command_ids: [...],
    allowed_config_ids: [...]
}
```

Nexus calls Auth before queueing a command. For a normal command, Auth checks the command ID for the user/session associated with the interface. For simple-config operations, Nexus additionally asks Auth to check the config ID and the relevant getter/setter command IDs.

The Auth component should expose a small, explicit API for:

- Resolving the current user/session for an interface.
- Checking permission for a command ID.
- Checking permission for a config ID.
- Performing login/logout and updating the interface session.
- Applying login inactivity timeout.

Keep authorization policy inside Auth rather than duplicating user/permission logic in Nexus or feature components. Nexus is the enforcement point that invokes Auth before queue admission.

### 6.1 Accepted login/logout race condition

Login and logout will be treated as ordinary commands. They are checked for authorization at command acceptance and appended to the back of the shared FIFO queue, like other commands. There will be no special front-of-queue insertion, priority queue, or per-interface admission barrier.

This accepts the following race:

- A privileged command received immediately after a login command may be denied because the login handler has not run yet and Auth still sees the interface as unauthenticated.
- A privileged command received immediately after a logout command may still be accepted because the logout handler has not run yet and Auth still sees the previous session as authenticated.

This behavior is explicitly accepted for the initial implementation. Document it in the Auth/Nexus code and tests so it is not mistaken for a queue-ordering bug. The FIFO queue still preserves execution order for commands that are admitted; it does not make Auth's pre-queue checks observe the effects of earlier queued commands.

Macro functionality must respect the same authorization model. Macro definitions should be validated so the commands they contain are allowed for the macro's intended users, as part of macro creation/update or equivalent policy enforcement. Do not use macro execution as a way to bypass command permissions.

## 7. Interface model and command completion

### 7.1 Interface IDs

Use these fixed assignments:

| Interface ID | Interface |
|---:|---|
| `1` | Radio port 1; DTMF input and audio output |
| `2` | Radio port 2; DTMF input and audio output |
| `3` | Radio port 3; DTMF input and audio output |
| `4` | UART console; text input/output |
| `5+` | Telnet interface slots; text input/output |

Provide helper functions such as `is_radio_interface(id)` and `is_text_interface(id)`. Use a centralized mapping/helper to derive a radio port from IDs `1`–`3` rather than scattering arithmetic and numeric comparisons throughout the code.

Each interface has its own Nexus instance and per-interface state. The command registry and queue remain shared.

### 7.2 DTMF input and completion

The radio/DTMF input layer collects a command and decides when it is complete. It submits the completed command to Nexus only when:

- COS is released, or
- DTMF `D` is received as the end-of-line marker.

Nexus should not implement a second command-specific timeout or guess whether a DTMF command is complete. The radio/DTMF layer owns that decision.

The text-to-DTMF character convention uses ASCII decimal values, represented with two decimal digits per character for the agreed DTMF character set. Numeric characters are encoded using their ASCII values too; for example, the character `1` is ASCII decimal `49`, not the literal DTMF digit `1`. An uppercase callsign example such as `W1ABC` is encoded as `87 49 65 66 67`.

**Encoding constraint to verify during implementation:** two decimal digits represent only ASCII values `00`–`99`. Uppercase A–Z, digits, and other characters in that range fit; lowercase ASCII characters with values above `99` do not. The DTMF protocol should either explicitly restrict accepted characters to the two-digit range or be extended (for example, to a fixed three-digit encoding) before claiming to support all printable ASCII. Do not silently truncate or ambiguously decode values above `99`.

DTMF `D` is reserved as the end-of-line marker and is not an ordinary encoded character in the input framing.

### 7.3 Text input and completion

UART and Telnet transports collect input until CR, LF, or CR/LF. Normalize line endings so CR/LF produces one command, not two. Strip line terminators before passing the command to Nexus.

Each text interface has a bounded input buffer. Define and validate a maximum command-line length; report an invalid/too-long input rather than overflowing or silently truncating it.

### 7.4 Command mode and CLI mode

All interfaces start in command mode. The Nexus command set includes a command to switch an eligible text interface to CLI mode. The command itself is invoked through ordinary command mode, and Nexus changes only the mode of the requesting interface after successful execution.

Radio interfaces (`1`–`3`) cannot switch to CLI mode. UART (`4`) and Telnet (`5+`) can. CLI mode uses registered textual prefixes; switching back to command mode should also be supported so users can return to DTMF-compatible command syntax.

The detailed CLI command set and behavior remain outside this plan.

## 8. Shared command queue and execution

All per-interface Nexus instances submit accepted commands to one bounded, shared FIFO queue. A single worker consumes the queue and executes handlers serially.

Each queued item should own a copy of all data needed for execution, including:

- Interface ID.
- Command ID or resolved text-handler identity.
- Argument/input string.
- Originating user/session identity or a safe session reference.
- A connection/session generation token where applicable, so a late response cannot be sent to a newer Telnet connection that reused the same interface slot.

Do not enqueue `string_view` or pointers into transport receive buffers whose lifetime ends before command execution.

Queue behavior:

- FIFO order is based on successful enqueue order across all interfaces.
- The queue worker executes one command at a time.
- If the queue is full, reject the incoming command immediately with `BUSY` and a useful message.
- Never silently drop commands.
- Do not block audio/DTMF real-time processing while waiting for queue space.
- Keep handlers reasonably short. Long operations should use an asynchronous/job or state-machine design rather than monopolizing the shared worker for an extended period.

The queue should have a compile-time or otherwise bounded capacity appropriate to available memory. Its capacity and stack/priority settings should be documented and verified on target hardware.

Command responses are routed back to the originating interface. For Telnet, validate the session-generation token before writing the response, because the client may have disconnected while the command was executing.

## 9. UART and Telnet transports

### 9.1 UART

The UART console is interface `4`. Refactor the existing serial command handling so the UART code is a transport/line collector, not a second independent command parser or command executor. It should forward completed lines to its Nexus instance and display returned text results.

### 9.2 Telnet

Provide configuration for:

- `telnet_interface_count`, default `0`.
- `telnet_start_port`, the first TCP port to use.

Define a compile-time `MAX_TELNET_INTERFACES` based on ESP memory, socket limits, and other firmware services. Validate the configured count against this maximum.

For a configured count `N`, assign:

- Interface IDs `5` through `4 + N`.
- TCP ports `telnet_start_port` through `telnet_start_port + N - 1`.

For example, a count of `3` and start port `2323` maps interface IDs `5`, `6`, and `7` to TCP ports `2323`, `2324`, and `2325` respectively.

Each TCP port accepts one active client at a time. A second connection to an occupied port should be rejected or closed with a clear connection-level response; it must not create a second command interface for that port.

When the configured count increases, start listeners for the newly enabled slots. When it decreases, close active connections and stop listeners for all slots above the new count. A count of zero disables Telnet completely. Apply configuration changes in a controlled way so listener/session state and configured values remain consistent.

Validate that the TCP port range does not overflow the valid TCP port range and does not conflict with other firmware services. Telnet provides no transport encryption or strong network authentication by itself; document that it must only be exposed on a trusted LAN or VPN. Do not expose it directly to an untrusted network.

## 10. Component and source layout

A proposed layout is:

```text
components/
  command_nexus/
    include/
      command_types.hpp
      command_registration.hpp
      command_registry.hpp
      command_queue.hpp
      command_nexus.hpp
      interface_id.hpp
    command_registry.cpp
    command_queue.cpp
    command_nexus.cpp
    dtmf_parser.cpp
    text_parser.cpp

  auth/
    include/...
    auth.cpp
    auth_commands.cpp
    permission_store.cpp

  serial_console/
    include/...
    uart_console.cpp
    telnet_console.cpp
    line_collector.cpp

  config_store/
    ... existing implementation ...
```

Names can be adjusted to match repository conventions. Keep the responsibilities clear:

- `command_nexus`: types, registration, parsing, authorization enforcement, mode handling, and dispatch.
- `auth`: accounts, sessions, permission mappings, and authorization decisions.
- `serial_console`: UART and Telnet transports, connection lifecycle, and text-line collection.
- `config_store`: config item definitions, validation, defaults, storage, and persistence.
- Feature components: their own command handlers and config registrations.

The Nexus simple-config handler is a built-in handler that uses config items registered by feature components. It should not move validation or persistence out of `config_store`.

## 11. Startup and registration sequence

Initialize the system in an order that ensures registrations exist before interfaces accept commands:

1. Initialize core services and `config_store`; load persisted configuration.
2. Initialize Auth and load user/permission data and session policy.
3. Initialize the shared command registry and register Nexus-owned commands (including simple-config get/set and command/CLI mode switching).
4. Initialize feature components and let each register its command handlers and simple config items.
5. Validate the complete registry: command IDs in range, no duplicate IDs, valid handlers, valid/unique config IDs, no conflicting CLI prefixes, and no invalid registration references.
6. Start the shared command queue worker.
7. Start UART console interface `4` and connect radio ports `1`–`3` to their Nexus instances.
8. Start Telnet listeners according to the configured count and starting port. With the default count of zero, no Telnet listener is started.

Registration should happen once during system initialization, not as a side effect of starting a feature such as a Wi-Fi access point. In particular, separate Wi-Fi setting registration from `wifi::start_ap()` if that function currently performs registration.

## 12. Migration of existing code and behavior

Review and migrate the current implementation rather than replacing unrelated functionality.

### 12.1 Existing serial command handling

Refactor `main/serial_config.cpp` and `main/serial_config.hpp` so the old standalone serial command parser/executor is split among:

- UART transport and line collection in `serial_console`.
- Shared parsing, registry lookup, authorization, and dispatch in `command_nexus`.
- Configuration reads/writes in Nexus's simple-config handler backed by `config_store`.
- Component-specific commands in the owning feature components.

Preserve existing useful configuration import/export behavior. If import/export is multiline, implement it as a session-level input state or a dedicated workflow rather than blocking the shared command worker while waiting for additional UART/Telnet input.

### 12.2 Existing config registrations

Review `cfg::Item`, including its existing `dtmf_id` field. Separate the stable config identity from command identity. Simple-config get/set should use their own generic command IDs and a config ID argument; do not treat every config item's ID as a command ID.

Remove the `secret` flag and all secret-specific code paths after permission checks are implemented and tested.

### 12.3 Wi-Fi settings

Move Wi-Fi config item registration out of AP startup and into component initialization. Preserve the existing validation and persistence behavior in `config_store`. Register Wi-Fi settings with the Nexus simple-config mechanism only if they are simple single-value settings; retain custom component commands for more complex operations.

### 12.4 Planned feature commands

Migrate the planned command groups from `References/command_planning.csv` and related documentation. Allocate concrete IDs during implementation; do not invent or duplicate IDs in advance of reviewing the current registry and reserved ranges.

The planned functional groups include:

- **ID:** CW ID, callsign, ID method.
- **Control:** TX inhibit/enable, courtesy tone settings, sleep.
- **Access:** login, logout, user creation, command/config permissions.
- **UI:** output format.
- **Macro:** create and clear macros.
- **Clock:** set time.
- **Auth:** login inactivity timeout.
- **CLI:** switch an eligible interface to CLI mode and back to command mode.

The command-inversion concept is excluded for now. Getter operations use their own command IDs where required.

## 13. Validation and testing plan

Implement unit tests for the independent pieces and integration tests for the complete flow.

### 13.1 Registry and parser tests

- Accept valid command IDs `001` and `999`.
- Reject malformed, nonnumeric, short, or out-of-range command IDs.
- Keep `000` reserved from ordinary component registration.
- Detect duplicate command IDs and invalid/missing handlers.
- Verify that exactly the first three characters are parsed as the ID and the remainder is passed as arguments.
- Verify registered CLI prefixes, longest-prefix matching, duplicate/conflict detection, and remainder extraction.
- Verify line-ending normalization for CR, LF, and CR/LF.
- Verify DTMF command completion on COS release and DTMF `D`.
- Verify the DTMF character-set/ASCII two-digit boundary and reject unsupported values rather than truncating them.

### 13.2 Authorization tests

- Authorized command accepted and queued.
- Unauthorized command rejected before queue admission.
- Config read requires getter command permission and config ID permission.
- Config write requires getter command permission, setter command permission, and config ID permission.
- Missing user, expired session, unknown config ID, and insufficient permission produce the expected generic error code and specific message.
- Login/logout execute as ordinary FIFO commands and update session state when their handlers run.
- Reproduce and document the accepted race: a command immediately after queued login can be rejected; a command immediately after queued logout can be accepted using the prior session.
- Ensure macro definition/execution cannot bypass the intended command permission policy.

### 13.3 Queue and response tests

- Commands from multiple Nexus instances execute serially in shared FIFO enqueue order.
- A full queue rejects the new command with `BUSY` and does not drop an already queued command.
- Queued arguments are independent of the transport receive buffer lifetime.
- A command result returns to its originating interface.
- A late response for a disconnected/replaced Telnet session is not written to the replacement session.
- A long-running command does not permanently block unrelated short commands; use the agreed asynchronous pattern where needed.

### 13.4 Interface and Telnet tests

- Interface ID classification for radio, UART, and Telnet slots.
- Radio ports use DTMF input and audio response handling.
- UART and Telnet accept CR, LF, and CR/LF correctly.
- Every interface starts in command mode.
- UART/Telnet can switch to CLI mode and back; radio ports cannot.
- Telnet count defaults to zero and starts no listeners.
- Configured Telnet ports map sequentially to interface IDs.
- Each Telnet port accepts only one active client.
- Increasing count starts additional listeners.
- Decreasing count closes removed clients/listeners.
- Invalid count, port overflow, and port conflicts are rejected.

### 13.5 Hardware and system tests

On target hardware, verify:

- Maximum supported Telnet count does not exhaust heap, sockets, or task resources.
- Queue capacity, task stack, and worker priority are safe under expected command traffic.
- Audio/DTMF processing remains responsive while commands are queued or executed.
- UART and Telnet remain responsive during normal command activity.
- Configuration changes persist and recover correctly after restart.
- Wi-Fi startup and configuration registration occur in the intended order.

## 14. Implementation phases

### Phase 1: Core command types and registry

- Define interface IDs/helpers, command IDs, registration structures, and `CommandResult`/error codes.
- Implement command and CLI-prefix registries.
- Add startup validation for IDs, handlers, config registrations, and prefix conflicts.
- Add unit tests for registration and parsing.

### Phase 2: Shared queue and Nexus dispatch

- Implement the bounded FIFO queue and single worker.
- Implement per-interface Nexus instances and command-mode parsing.
- Add Auth authorization calls before queue admission.
- Implement immediate `BUSY` rejection and result routing.
- Add queue/dispatch tests, including the accepted login/logout race.

### Phase 3: Auth and permission integration

- Implement user/session lookup and permission mapping.
- Implement command-ID and config-ID permission checks.
- Implement login/logout, user management, permission management, and inactivity timeout commands.
- Keep login/logout as ordinary back-of-queue commands.

### Phase 4: Config integration

- Add Nexus-owned simple-config getter and setter commands with distinct IDs.
- Register simple config items from their owning components.
- Enforce the combined command/config permission rules.
- Remove the config-item `secret` flag and migrate existing use.
- Preserve config-store validation, defaults, persistence, and import/export behavior.

### Phase 5: UART console migration

- Refactor the UART console into a transport and line collector for interface `4`.
- Connect it to its Nexus instance.
- Preserve existing serial configuration workflows through the new dispatch path.
- Test CR/LF handling and text responses.

### Phase 6: CLI mode support

- Add the Nexus command to switch eligible text interfaces into CLI mode and the command to return to command mode.
- Implement longest-prefix dispatch and handler remainder passing.
- Keep the detailed CLI command language deferred.

### Phase 7: Telnet interfaces

- Add Telnet count and starting-port configuration.
- Enforce compile-time maximum and one-client-per-port behavior.
- Add sequential interface/port mapping and listener lifecycle reconciliation.
- Close removed sessions when count is reduced.
- Document trusted-network/VPN-only operation.

### Phase 8: DTMF integration and feature migration

- Connect each radio port to its Nexus instance.
- Submit completed commands on COS release or DTMF `D`.
- Implement and verify the agreed ASCII-decimal DTMF encoding constraints.
- Migrate feature commands and config registrations from the planning documents.
- Run full hardware and regression testing.

The phases can overlap where dependencies allow, but the command types, registry, queue, and Auth contracts should stabilize before migrating many feature commands.

## 15. Implementation-time constants and details to finalize

The architecture is settled; the following values/details can be selected and documented during implementation without reopening the overall design:

- Concrete command IDs for all built-in and feature commands, including the generic simple-config getter/setter and mode-switch commands.
- Exact numeric assignments for `CommandResult.errorCode` categories.
- Queue capacity, worker task stack size, and task priority.
- Maximum command-line/input length and overflow response behavior.
- Compile-time `MAX_TELNET_INTERFACES`, based on measured socket and memory limits.
- Valid/default starting Telnet port and conflict checks against other firmware services.
- Exact config-ID type/range, preserving compatibility with the existing config store where practical.
- The supported DTMF character set or an encoding extension if values above ASCII decimal `99` must be represented.
- CLI prefix case sensitivity and detailed CLI grammar, in the later CLI design.

## 16. Completion criteria

The command architecture is ready for feature migration when:

1. All interfaces feed complete commands to their own Nexus instance.
2. Command-mode parsing, registration, and authorization work consistently.
3. The shared queue serializes execution and returns `BUSY` when full.
4. Component handlers return structured results without depending on transport output.
5. Auth controls command and config access using the agreed user-to-permission mapping.
6. Simple-config get/set uses distinct command IDs and delegates value validation/storage to `config_store`.
7. UART, Telnet, and radio interfaces route input and output according to their interface type.
8. Telnet is disabled by default, respects configured count/port mapping, and closes removed connections.
9. The accepted login/logout authorization race is documented and covered by tests.
10. Existing configuration and feature behavior is preserved or deliberately migrated with regression coverage.

---

## Appendix A: Key behavior examples

### A.1 Command-mode dispatch

For an incoming command such as:

```text
123 some arguments
```

Nexus looks up command ID `123` and passes ` some arguments` (after transport line-ending removal) to the registered handler. The handler receives the originating interface ID as its first argument.

### A.2 Simple-config permission checks

Suppose a user has permission for the generic getter command, the generic setter command, and config ID `42`. The user can read and write config `42`. If the setter command permission is removed, the user can still read config `42` but cannot write it. If the config ID permission is removed, neither operation is allowed, regardless of command permissions.

### A.3 Telnet mapping

With `telnet_interface_count = 3` and `telnet_start_port = 2323`:

| Interface ID | TCP port |
|---:|---:|
| `5` | `2323` |
| `6` | `2324` |
| `7` | `2325` |

Only one client may be connected to each port at a time. Setting the count to `1` closes interfaces `6` and `7` and their active connections.

### A.4 Login/logout race accepted by design

```text
login admin
privileged_command
logout
```

All three commands are checked by Auth when accepted and then queued normally. The queue executes admitted commands in FIFO order, but the authorization check for `privileged_command` can happen before `login admin` executes. Likewise, a command received after `logout` can be accepted before logout takes effect. This race is accepted in the initial design.
