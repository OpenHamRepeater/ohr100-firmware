# command_nexus

The shared command dispatch and execution foundation for OHR100 interfaces.

This first increment provides:

- Fixed interface-ID helpers for radio, UART, and Telnet interfaces.
- Numeric command registration and CLI-prefix registration.
- Three-digit command-mode parsing.
- Two-digit ASCII-decimal argument decoding for radio/DTMF interfaces.
- An injectable authorization callback. It is deliberately fail-closed when
  no authorization callback is installed.
- A bounded FreeRTOS FIFO queue with one worker task.
- Structured command results and asynchronous completion callbacks.

## Integration contract

Create one `CommandRegistry` and one `SharedCommandQueue` for the application.
Register all component handlers before accepting input, validate the registry,
and start the queue worker. Then create one `Nexus` per interface, all using
the shared registry and queue.

The application must supply an authorization callback backed by the Auth
component. The callback is invoked synchronously by `Nexus::submit()` before
queue admission. It must return a successful `CommandResult` only when the
interface's current user is allowed to run the command ID.

The application must also supply a completion callback. It routes the result
to the originating interface. For Telnet, that callback must validate the
connection generation/session before writing, so a late result cannot be sent
to a replacement client.

`Nexus::submit()` returns an `AdmissionResult`. When `accepted` is false, its
`result` is an immediate parsing, authorization, or queue-admission error and
must be sent to the interface. When accepted, the eventual handler result is
delivered through the completion callback.

This increment does not yet replace `main/serial_config.cpp`, implement Auth,
or provide UART/Telnet/DTMF transports. Those are subsequent integration
steps; the legacy UART console remains unchanged.

## Protocol notes

Command mode consumes exactly the first three decimal characters as the
command ID. The remainder is passed to the handler. For radio interfaces,
the remainder is pairs of decimal digits representing ASCII decimal values
(for example, `W1ABC` is `87 49 65 66 67`). Only printable ASCII values 32–99
can be represented by this two-digit encoding; unsupported or malformed
values are rejected instead of being truncated.

The DTMF input layer must remove the `D` end-of-line marker before submitting
the command. It must also submit only complete commands, on COS release or
DTMF `D`. Text transports must strip CR, LF, or CR/LF before calling Nexus.
