# diagnostics

Debugging aids, as CLI mode commands. All need the `cliWrite` permission. Paths
are relative to the SD card root.

| Command | Does |
|---|---|
| `debug save-coredump <filepath>` | copy the coredump partition to a file, replacing it |
| `debug log-to-disk [filepath]` | append log messages to a file; no path turns it off |
| `debug log-to-udp [ip_or_hostname] [port]` | send each log line as a UDP datagram; without both arguments, turns it off |

The logging commands last until a restart. The serial log carries on as before.

A saved core dump is the raw partition. Decode it with the ELF file of the
firmware that crashed:

```sh
idf.py coredump-info --core core.bin --core-format raw
```

## What gets forwarded

Messages written with `ESP_LOGx`, without colour codes, including those of
ESP-IDF's own components. Not forwarded: `printf`, early and interrupt level
logging, panic output, and messages from the forwarding task itself.

- If messages arrive faster than they can be written, some are dropped, and a
  line says how many. Lines over 511 characters are split.
- If the file can no longer be written (for example after `umount`), disk
  logging turns off.
- A UDP host name is looked up in the background, and retried every 10 seconds
  until found. Only IPv4 is used.
- UDP is not encrypted or acknowledged.

To receive on a PC: `nc -u -l 5514` (some versions need `nc -u -l -p 5514`).

Core dumps and logs may hold passwords or other secrets, so take care who gets them.

Tests: `python -m pytest tests/unit/test_diagnostics_host.py` and
`tests/qemu/test_diagnostics.py`.
