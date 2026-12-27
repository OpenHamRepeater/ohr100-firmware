# OHR100 Firmware: Command Nexus Implementation Plan

## 1. Purpose and scope

This document describes the agreed architecture and implementation plan for command handling in the OHR100 firmware. It covers command registration and dispatch, DTMF and text interfaces, authorization, configuration access, command execution, UART and Telnet consoles, and migration of the existing command/configuration code.

The design goals are to:

- Give all command sources a consistent command-dispatch path.
- Keep interface input handling separate from command execution.
- Serialize command execution between interfaces with one shared mutex.
- Let components own their commands and configuration registrations.
- Centralize authorization in the Auth component.
- Return consistent structured results to text and audio interfaces.
- Keep the existing configuration store responsible for validation, storage, defaults, and persistence.

This plan does not define the detailed CLI command vocabulary or syntax beyond the prefix-registration mechanism. CLI mode is included as an architectural capability, but its full design can be completed separately.

## 2. Agreed design decisions

| Area | Decision |
|---|---|
| Command IDs | Numeric IDs, represented as three decimal characters in command mode; valid ordinary IDs are in the range `001`–`999`. `000` is reserved for Auth's wildcard/special use and is not registered as an ordinary command. |
| Command parsing | In command mode, spaces are stripped from text-interface input, the first three digits are the command ID and the rest is the argument string. |
| Argument encoding | Identical on every interface. Text such as a callsign is sent as two-digit ASCII codes (`32`-`99`). |
| ID widths | Command and config IDs are 3 digits. User IDs are 2 digits. |
| Passwords | Digits only, on every interface and access method. |
| Target interface | An optional single trailing digit, detected by argument length. |
| Get/set commands | Getters and setters are separate command IDs. Command inversion is out of scope. |
| Command registration | Components register command handlers with Nexus. Components can also register simple configuration items for Nexus's built-in simple-config handler. |
| Handler interface | The first handler argument is `interface_id`. A port-specific handler can derive its radio port from it; a general handler can ignore it. |
| Authorization | Auth owns users, sessions, permissions, login/logout, and authorization decisions. Nexus checks permission while holding the execution mutex. |
| Permission model | Each user ID maps to a list of allowed command IDs and a list of allowed config IDs. |
| Execution | Each interface runs its own commands in its own task. One shared mutex prevents interfaces from running commands at the same time. There is no shared command queue. |
| Mutex busy | If a new command cannot get the mutex within a timeout, return `BUSY`. Never silently discard it. |
| Login/logout | Run immediately, like any other command. |
| Macros | Permission to run a macro grants the commands inside it. |
| Web API | Uses the same users, passwords and permissions as other interfaces. |
| Radio interface IDs | `1`-`3`, corresponding to the three radio ports. These are DTMF-only and use audio output. |
| UART interface ID | `4`. This is text-based and can support CLI mode. |
| Telnet interface IDs | `5`-`9`, one per configured Telnet port/session slot. This is text-based and can support CLI mode. |
| Interface classification | IDs `<= 3` are radio/DTMF/audio interfaces. IDs `> 3` are text interfaces. Use helper functions rather than scattering literal comparisons. |
| DTMF command completion | The radio/DTMF side submits a complete command to Nexus when COS is released or DTMF `D` is received as end-of-line. |
| Text command completion | A newline ends a command. Accept CR, LF, and CR/LF. |
| Initial mode | Every interface starts in command mode. Nexus provides a command to switch a text interface to CLI mode. |
| Telnet defaults | Telnet is disabled by default with an interface count of `0`. |
| Telnet configuration | Provide a configured interface count and starting TCP port. Enforce a compile-time maximum. Map ports and interface IDs sequentially. |
| Telnet connection count | Each configured TCP port accepts at most one active connection. Reducing the configured count closes connections for the removed interfaces. |
| Telnet security | Telnet is unencrypted and must only be enabled on a trusted LAN or VPN. |
| Config item security | Remove the `secret` flag now, before web authentication exists. No real secrets are used until security is ready. |

## 3. High-level architecture

```text
 Radio ports 1-3 ── DTMF completion ── command task ── Nexus instance ─┐
 UART ───────────── line input ─────── command task ── Nexus instance ─┤
 Telnet 5-9 ─────── line input ─────── command task ── Nexus instance ─┤
                                                                       ▼
                                              Shared execution mutex
                                                parse and look up
                                                Auth check
                                                component handler
                                              release mutex
                                                                       │
                                        CommandResult returned to the same task,
                                        which writes text or plays audio
```

Each Nexus instance owns the state for its interface, including its mode and session. The command registry and execution mutex are shared.

Input code collects a complete command. Nexus parses, authorizes and dispatches it. Handlers perform the operation and return a result. They do not write to UART, sockets or radio audio.

## 4. Core types and result handling

### 4.1 Command identifiers

Introduce a strongly typed command ID, for example:

```cpp
using CommandId = uint16_t;
constexpr CommandId kAuthWildcardCommandId = 0;
constexpr CommandId kMaxCommandId = 999;
```

Validate IDs at registration time and when parsing input. Config IDs are also exactly three decimal digits (`001`-`999`), in a separate namespace from command IDs. User IDs are two digits (`00` is `nobody`, `01` is `admin`). Ordinary command registrations must use IDs `1` through `999`; `000` remains reserved for Auth's special/wildcard semantics. The wire/text command-mode representation is exactly three decimal characters, including leading zeroes.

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

- `BUSY`: the execution mutex could not be taken in time.
- `UNKNOWN_COMMAND`: command ID is not registered.
- `NOT_AUTHORIZED`: Auth denies the command or config access.
- `INVALID_ARGUMENT`: arguments do not satisfy the command's requirements.
- `INVALID_STATE`: command cannot run in the current firmware state.
- `INTERNAL_ERROR`: unexpected failure.

The exact numeric assignments should be centralized and documented. Component handlers may return more specific human-readable `message` values, but should use the common error categories for machine/audio handling.

For text interfaces, display the message. For radio/audio interfaces, use the error code to select a generic prerecorded or voice-synthesized response. The message can also be retained in logs for diagnosis. Do not require radio interfaces to speak the detailed text message.

`BUSY` occurs before a handler runs. Nexus must still return a normal `CommandResult` for it.

## 5. Registration and dispatch model

### 5.1 Component-owned registration

Each component registers its commands and any simple configuration items during system initialization. Registration data should have static or otherwise stable lifetime; Nexus should not retain pointers to temporary registration objects.

A component can register:

1. Numeric command IDs with their handler functions, argument widths and any required metadata.
2. Simple single-value `cfg::Item` definitions that Nexus can expose through its built-in simple-config getter/setter handlers.
3. Optional textual command prefixes for CLI mode, with a handler that receives the interface ID and the remainder of the input.

A component that needs behavior more complex than reading or writing a single config value owns a custom command handler.

### 5.2 Handler interface

Handlers receive `interface_id` as their first argument. They also receive the parsed arguments and, where useful, a command context containing session/user information and cancellation or response metadata.

A radio-specific handler may use the interface ID to determine the corresponding radio port. General-purpose handlers should not assume the interface is a radio port.

Handlers return `CommandResult`. They must not directly send output over the originating UART, Telnet socket, or radio audio path. This keeps handlers independent of transport and lets Nexus route results consistently.

### 5.3 Command-mode parsing

1. Remove line terminators. On text interfaces, also strip all spaces.
2. Require at least three digits and parse the first three as the `CommandId`.
3. Take the execution mutex (Section 8).
4. Look up the handler and ask Auth whether the current user may run the command.
5. Run the handler with the interface ID and the remaining argument string.
6. Release the mutex, then deliver the result.

Command mode is the same on every interface. Text such as a callsign is sent as two-digit ASCII codes, so only codes `32`-`99` can be sent (no `d`-`z` or higher). Alpha characters should be sent using capital letters. Numbers and passwords are literal digits and are not ASCII encoded. Handlers use one shared helper to decode text fields.

Reject malformed and unregistered IDs with generic error codes and useful messages. Reserved IDs `000` and `001` must never dispatch to an ordinary handler.

#### Optional target interface

A command that acts on an interface takes an optional single digit as its **last** argument. All arguments before it must have a fixed, zero-padded total length `L`:

| Argument length | Target |
|---|---|
| `L` | The calling interface |
| `L + 1` | The interface given by the last digit |
| Anything else | `INVALID_ARGUMENT` |

For example, if courtesy tone frequency is 4 digits, `0800` targets the caller and `08002` targets radio port 2. Commands with variable-length arguments (callsign, password, macro step) cannot take this optional digit.

A command that only applies to radio ports returns `INVALID_ARGUMENT` if the target is not `1`-`3`, including when a UART or Telnet user omits it.

### 5.4 Simple-config handler

Nexus owns generic simple-config getter and setter handlers, each with its own command ID. The config ID is supplied as an argument to identify the registered setting. The getter reads one registered value; the setter takes the 3-digit config ID followed by the value, parses the value and delegates validation and storage to `cfg::Store`.

Integer and boolean values are literal digits. String values are two-digit ASCII codes. A config item is eligible for simple-config handling only when a component explicitly registers it and it represents a supported single-value setting. Complex operations remain component-owned commands.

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

The `secret` property/flag is removed from config-item definitions and all logic that depends on it, including `export-secrets`. Authorization becomes the control for disclosure and modification. This happens before web authentication exists, so no real secrets may be stored until it is in place. Update or replace `test_secrets_cannot_be_read`.

Wi-Fi settings cannot be set in command mode. Give all `wifi` items a `dtmf_id` of `0`; they are set through CLI mode or the web API.

### 5.5 CLI text-prefix registration

In CLI mode, components may register textual prefixes, for example `wifi set `. Nexus matches the registered prefix, removes the matched prefix, and passes the remaining string to the component handler. The handler receives the interface ID and the remaining text.

Use longest-prefix matching so a more-specific command wins over a general prefix. Reject duplicate or conflicting registrations at startup. The detailed CLI grammar, case sensitivity, quoting/escaping rules, and help/completion behavior are intentionally deferred to a later CLI design phase.

Only text interfaces (IDs greater than 3) can enter CLI mode. Radio interfaces remain DTMF command-mode interfaces.

## 6. Auth and permission model

The Auth component owns:

- User IDs and account records.
- Authentication credentials (digit-only passwords) and login/logout behavior.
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

Nexus calls Auth, with the mutex held, before running a command. For a normal command, Auth checks the command ID for the user/session associated with the interface. For simple-config operations, Nexus additionally asks Auth to check the config ID and the relevant getter/setter command IDs.

The Auth component should expose a small, explicit API for:

- Resolving the current user/session for an interface.
- Checking permission for a command ID.
- Checking permission for a config ID.
- Performing login/logout and updating the interface session.
- Applying login inactivity timeout.

Keep authorization policy inside Auth rather than duplicating user/permission logic in Nexus or feature components. Nexus is the enforcement point that invokes Auth before running a handler.

### 6.1 Login, logout and session consistency

Login and logout run immediately, like other commands. The permission check and the handler run under the same mutex hold, so the user cannot change between them. Check session expiry at the same point.

### 6.2 Macros

- A user needs permission for the macro only. The commands inside it are not checked, so a macro can grant access to commands the user could not otherwise run, with other commands around them for validation or protection.
- Permission to create, edit and clear macros is controlled by the permission system like any other command. Anyone who has it can grant themselves any command through a macro, so the end user must give it only to administrators.
- A failed step stops the macro, so validation steps protect the steps after them.
- Steps run inline under the mutex already held. They do not take it again.
- Copy the steps before starting, so an edit cannot change a running macro.
- Limit nesting depth to stop recursion.
- Macros are created at runtime, so the registry must allow adding and removing macro IDs while running. A macro cannot replace a built-in command.

### 6.3 Web API

The web API requires a username and password from the same user store as every other interface. Exports include only config IDs the user may access, and changes require write permission for each. Web writes take the execution mutex.

## 7. Interface model and command completion

### 7.1 Interface IDs

Use these fixed assignments:

| Interface ID | Interface |
|---:|---|
| `1` | Radio port 1; DTMF input and audio output |
| `2` | Radio port 2; DTMF input and audio output |
| `3` | Radio port 3; DTMF input and audio output |
| `4` | UART console; text input/output |
| `5`-`9` | Telnet interface slots; text input/output |

Provide helper functions such as `is_radio_interface(id)` and `is_text_interface(id)`. Use a centralized mapping/helper to derive a radio port from IDs `1`–`3` rather than scattering arithmetic and numeric comparisons throughout the code.

Each interface has its own Nexus instance and per-interface state. The command registry and execution mutex remain shared.

### 7.2 DTMF input and completion

The radio/DTMF input layer collects a command and decides when it is complete. It submits the completed command to Nexus only when:

- COS is released, or
- DTMF `D` is received as the end-of-line marker.

Nexus should not implement a second command-specific timeout or guess whether a DTMF command is complete. The radio/DTMF layer owns that decision.

Text is encoded as two-digit ASCII codes (Section 5.3). Digits are `48`-`57` and uppercase letters `65`-`90`, so `W1ABC` is `87 49 65 66 67` (spaces for readability only). DTMF `D` is reserved as the end-of-line marker.

### 7.3 Text input and completion

UART and Telnet transports collect input until CR, LF, or CR/LF. Normalize line endings so CR/LF produces one command, not two. Strip line terminators before passing the command to Nexus.

Each text interface has a bounded input buffer. Define and validate a maximum command-line length; report an invalid/too-long input rather than overflowing or silently truncating it.

### 7.4 Command mode and CLI mode

All interfaces start in command mode. The Nexus command set includes a command to switch an eligible text interface to CLI mode. The command itself is invoked through ordinary command mode, and Nexus changes only the mode of the requesting interface after successful execution.

Radio interfaces (`1`-`3`) cannot switch to CLI mode. UART (`4`) and Telnet (`5`-`9`) can. CLI mode uses registered textual prefixes; switching back to command mode should also be supported so users can return to DTMF-compatible command syntax.

The detailed CLI command set and behavior remain outside this plan.

## 8. Execution mutex

Each interface runs commands in its own task. A shared mutex ensures only one interface runs a command at a time.

- Lock once, at the top level. Internal calls, such as macro steps, use a path that assumes the lock is held.
- Do no transport or audio I/O while holding the lock. Collect the whole line or import first, then lock, run, unlock and send the result.
- Starting a command waits for a limited time, then returns `BUSY`.
- DTMF commands must not run on the audio task. Each radio port has a command task with a small bounded input buffer.
- Each interface finishes one command before reading the next.
- Keep handlers short. Size each command task's stack for the handlers it runs.

### 8.1 Sleep

- `sleep` releases the mutex, delays, then takes it again before continuing.
- A build-time (Kconfig) threshold sets the shortest delay that releases the mutex. Start at 50 ms and tune on hardware.
- Track the total delay since the last release, and release when it reaches the threshold, so many short sleeps cannot hold the lock indefinitely.
- Taking the mutex again has no timeout, so a half-finished macro is never abandoned as `BUSY`.
- Other interfaces can run between steps, so a macro is not atomic across a releasing sleep.
- Short delays must really delay. At a 100 Hz tick, `pdMS_TO_TICKS(1)` is zero, so use a finer timer or round up.

## 9. UART and Telnet transports

### 9.1 UART

The UART console is interface `4`. Refactor the existing serial command handling so the UART code is a transport/line collector, not a second independent command parser or command executor. It should pass completed lines to its Nexus instance and display returned text results. `wifi set` commands must be available in CLI mode before the old `set` path is removed.

### 9.2 Telnet

Provide configuration for:

- `telnet_interface_count`, default `0`.
- `telnet_start_port`, the first TCP port to use.

Define a compile-time `MAX_TELNET_INTERFACES`, at most `5` so interface IDs stay one digit, based on ESP memory, socket limits, and other firmware services. Validate the configured count against this maximum.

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
      command_nexus.hpp
      interface_id.hpp
    command_registry.cpp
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
6. Create the shared execution mutex.
7. Start UART console interface `4` and connect radio ports `1`-`3` to their Nexus instances.
8. Start Telnet listeners according to the configured count and starting port. With the default count of zero, no Telnet listener is started.

Registration should happen once during system initialization, not as a side effect of starting a feature such as a Wi-Fi access point. In particular, separate Wi-Fi setting registration from `wifi::start_ap()` if that function currently performs registration.

## 12. Migration of existing code and behavior

Review and migrate the current implementation rather than replacing unrelated functionality.

### 12.1 Existing serial command handling

Refactor `main/serial_config.cpp` and `main/serial_config.hpp` so the old standalone serial command parser/executor is split among:

- UART transport and line collection in `serial_console`.
- Shared parsing, registry lookup, authorization, and dispatch in `command_nexus`.
- Wi-Fi settings as CLI-mode commands in the network component.
- Configuration reads/writes in Nexus's simple-config handler backed by `config_store`.
- Component-specific commands in the owning feature components.

Preserve existing useful configuration import/export behavior. If import/export is multiline, implement it as a session-level input state or a dedicated workflow rather than blocking the shared command worker while waiting for additional UART/Telnet input.

### 12.2 Existing config registrations

Review `cfg::Item`, including its existing `dtmf_id` field. Separate the stable config identity from command identity. Config IDs must be three digits; `dtmf_id` can serve as the config ID, with `0` meaning not available in command mode. Simple-config get/set should use their own generic command IDs and a config ID argument; do not treat every config item's ID as a command ID.

Remove the `secret` flag and all secret-specific code paths during config integration, without waiting for web authentication.

### 12.3 Wi-Fi settings

Move Wi-Fi config item registration out of AP startup and into component initialization. Preserve the existing validation and persistence behavior in `config_store`. Do not register Wi-Fi settings with the simple-config handler. Provide CLI-mode commands for them.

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
- Verify two-digit ASCII decoding and reject unsupported values rather than truncating them.
- Verify space stripping and optional-interface lengths `L`, `L + 1` and others.

### 13.2 Authorization and macro tests

- Authorized commands run; unauthorized commands do not reach the handler.
- Config read and write require the permissions in Section 5.4.
- Missing user, expired session, unknown config ID and insufficient permission produce the expected error.
- A command sent right after login or logout sees the new session.
- A user with only macro permission can run the macro but not its commands directly.
- A failed step stops the macro, and recursion is limited.

### 13.3 Mutex and response tests

- Commands from different interfaces never run at the same time.
- A command that cannot get the mutex in time returns `BUSY`.
- Sleeps below and above the threshold, including accumulated short sleeps, release correctly.
- A macro resumes after sleeping even if another command holds the mutex for longer than the `BUSY` timeout.
- The mutex is not held while a result is being sent.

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
- A late response is not written to a replacement Telnet session.
- Invalid count, port overflow, and port conflicts are rejected.

### 13.5 Hardware and system tests

On target hardware, verify:

- Maximum supported Telnet count does not exhaust heap, sockets, or task resources.
- Command task stacks and priorities and the mutex timeout are safe under expected command traffic.
- Audio/DTMF processing remains responsive while commands are waiting or executing.
- UART and Telnet remain responsive during normal command activity.
- Configuration changes persist and recover correctly after restart.
- Wi-Fi startup and configuration registration occur in the intended order.

## 14. Implementation phases

Implementation starts after the design discussions are finished.

1. **Core types and registry:** IDs, `CommandResult`, registration, parsing and their tests. Keep parser, registry and Auth logic free of FreeRTOS so they can be host-tested.
2. **Nexus dispatch:** per-interface instances, execution mutex, `BUSY` handling, Auth hook.
3. **Auth:** users, permissions, sessions, login/logout, inactivity timeout.
4. **Config:** simple-config get/set, permission rules, removal of the `secret` flag.
5. **CLI mode:** mode switching, prefix dispatch, Wi-Fi commands.
6. **UART migration:** move the serial console to interface `4`, keeping import/export.
7. **Macros:** storage, runtime registration, inline execution, sleep.
8. **DTMF and features:** radio command tasks and feature commands.
9. **Telnet.**
10. **Web authentication:** same users and permissions.

## 15. Implementation-time constants and details to finalize

The architecture is settled; the following values/details can be selected and documented during implementation without reopening the overall design:

- Concrete command IDs for all built-in and feature commands, including the generic simple-config getter/setter and mode-switch commands.
- Exact numeric assignments for `CommandResult.errorCode` categories.
- Command task stack sizes and priorities, mutex timeout and sleep release threshold.
- Fixed argument widths for each command.
- Maximum command-line/input length and overflow response behavior.
- Compile-time `MAX_TELNET_INTERFACES` (at most `5`), based on measured limits. With 16 sockets shared with web and DNS, about two may fit.
- Valid/default starting Telnet port and conflict checks against other firmware services.
- CLI prefix case sensitivity and detailed CLI grammar, in the later CLI design.

### 15.1 Open design questions

- Default admin password, and whether it must be changed before use.
- Lockout after repeated bad login attempts (requirement F-44).
- Whether transmitter disable may be refused with `BUSY`.
- Whether config permissions need a wildcard like command `000`.
- Whether a variable-length setter received on COS release (not `D`) could apply a truncated value.
- Whether macros may contain login or logout.

## 16. Completion criteria

The command architecture is ready for feature migration when:

1. All interfaces feed complete commands to their own Nexus instance.
2. Command-mode parsing, registration, and authorization work consistently.
3. The shared mutex serializes execution and returns `BUSY` on timeout.
4. Component handlers return structured results without depending on transport output.
5. Auth controls command and config access using the agreed user-to-permission mapping.
6. Simple-config get/set uses distinct command IDs and delegates value validation/storage to `config_store`.
7. UART, Telnet, and radio interfaces route input and output according to their interface type.
8. Telnet is disabled by default, respects configured count/port mapping, and closes removed connections.
9. Web access requires authentication before any real secret is stored.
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

### A.4 Macro permission

A user is granted only a macro that checks a condition and then changes a protected setting. The user can run the macro but not those commands directly. If the check fails, the macro stops.
