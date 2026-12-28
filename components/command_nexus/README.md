# command_nexus

Command parsing and dispatch for all interfaces. See
`References/command_nexus_implementation_plan.md`.

So far this holds the shared types, the command-mode parser and the command
registry. Nothing calls them yet.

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

## Tests

`python -m pytest tests/unit/test_nexus_host.py` (needs `g++`).
