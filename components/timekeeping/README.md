# timekeeping

The system clock (UTC).

| setting | meaning | default |
|---|---|---|
| `time.ntp_server` | host name or IPv4 address of an NTP server; empty for none | empty |

With a server set, the time is synced when the setting changes, when a network
address is obtained, and hourly. Change it with `config set`.

`time status [--json]` shows the current time and the last NTP sync since boot.

Start it after `net::start()`, which initialises the TCP/IP stack.
