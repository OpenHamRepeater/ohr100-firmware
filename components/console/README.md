# console

The text interfaces. UART (interface 4) and Telnet (5 and up) behave alike: each
starts in command mode, and command `111` enters CLI mode until `exit`.

The prompt is `> ` in command mode and `# ` in CLI mode. When an idle login times
out, the interface says so straight away.

A `;` and everything after it on a line is ignored, in both modes. So a value
containing `;` cannot be set with `config set`; use `config import`, whose JSON is left
as typed, or the web API.

## Config commands

In CLI mode:

| Command | Does |
|---|---|
| `config get <name>` | show a setting, e.g. `wifi.ssid` |
| `config set <name> <value>` | change a setting |
| `config reset <name>` | return a setting to its default |
| `config export [module]` | print settings as JSON |
| `config save <path>` | write all settings as JSON to a file on the SD card |
| `config load <path>` | import settings from a JSON file on the SD card |
| `config import` | paste JSON, then `END` (or `CANCEL`) |

`help` lists every CLI command. `help config` lists all these config commands

## Telnet

Off by default. `telnet.count` is the number of ports (0 to 5) and `telnet.port`
the first one (default 2323): port `telnet.port + n` is interface `5 + n`.
Changes apply at once. Removing a port, or changing `telnet.port`, disconnects
its client. Each port takes one client, and a login ends with its connection.

Telnet does not echo what you type; the client is expected to. It is not
encrypted, so enable it only on a trusted LAN or VPN.

Tests: `python -m pytest tests/unit/test_console_host.py` and
`tests/qemu/test_telnet.py`.
