# command_nexus

Command parsing and dispatch for all interfaces. See
`References/command_nexus_implementation_plan.md`.

The registry, parser and dispatch are shared by all interfaces. Each text
interface has its own `Nexus` instance and console session; radio interfaces
remain command-mode/DTMF only.

## Dispatch

Each interface has a `Nexus`. `submit()` parses the command, takes the shared
`ExecutionLock` (or returns `BUSY`), checks the `Authorizer` (for the command,
and for `001` if it targets another interface), runs the handler on the calling
task and releases the lock before returning. Handlers must not
call `submit()`. Firmware uses `FreeRtosLock`.

## Command mode

`<3 digit ID><arguments>`. IDs `000`-`099` are permissions only; commands use
`100`-`999`.

A command that can act on a named interface takes it as an optional last digit
and provides `get_target_interface`, using the same parser as its handler:

```cpp
std::optional<InterfaceId> tone_target(std::string_view args)
{
    const auto parsed = nexus::parse_trailing_target(args, 4);
    return parsed ? parsed->target : std::nullopt;
}
```

With 4 digit arguments, `0800` acts on the sender and `08002` on radio port 2.

## CLI mode

`111` switches UART or Telnet into CLI mode; `exit` switches that session back
to command mode. CLI lines are dispatched to registered component prefixes
under the same execution mutex, using the longest matching prefix. Duplicate
or invalid prefixes fail registration. Prefixes may overlap intentionally so
specific commands take precedence over general ones.

When no registered prefix matches, the console falls back to the existing
configuration CLI (`get`, `set`, `reset`, `export`, and `import`). This keeps
the current serial configuration workflow intact. CLI mode retains the
existing no-permission-check behavior; command `111` itself is authorized in
command mode.

Each prefix registers its usage lines with its handler, and `help` lists them
all. `help wifi` lists those starting with `wifi`. Commands handled by the
config CLI fallback add their lines with `add_cli_usage`.

## Built-in commands

`100` is the healthcheck. `111` puts the serial console in CLI mode, which is
the config CLI and registered component commands; `exit` returns to command mode. In CLI mode, `help [command]` lists commands.

## Tests

`python -m pytest tests/unit/test_nexus_host.py` (needs `g++`).
