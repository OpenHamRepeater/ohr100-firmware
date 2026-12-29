# command_nexus

Command parsing and dispatch for all interfaces. See
`References/command_nexus_implementation_plan.md`.

So far this holds the parser, the registry and dispatch. No interface uses them
yet, and there is no Auth.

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

## Built-in commands

`100` is the healthcheck. `110` puts the serial console in CLI mode, which is
the plain config command set; `exit` returns to command mode.

## Tests

`python -m pytest tests/unit/test_nexus_host.py` (needs `g++`).
