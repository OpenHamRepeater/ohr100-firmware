# Tests

Install the Python dependencies once, from the project root in an ESP-IDF shell:

```sh
python -m pip install -r tests/requirements.txt
```

## VS Code tasks

The following tasks are available:

- **Build QEMU Firmware** builds and packages the test firmware in `build-test/`.
- **Pytest: All** builds the QEMU firmware first, then runs all tests in parallel.
- **Pytest: QEMU** builds the QEMU firmware first, then runs the QEMU tests.
- **Pytest: Unit** runs only the host-side unit tests; it does not need ESP-IDF or QEMU.

All pytest tasks use `-n auto --dist worksteal`.

The All and QEMU tasks depend on **Build QEMU Firmware**, so the firmware is
ready before pytest starts. The QEMU fixture only checks for and uses the
prebuilt images; it does not invoke ESP-IDF or make workers wait for a build.

To run the commands outside VS Code, build once and then run pytest:

```sh
python tests/build_qemu_firmware.py
python -m pytest tests -n auto --dist worksteal
```

| Folder | What it covers | Needs |
|---|---|---|
| `unit/` | plain logic and source files, on your PC | `g++` |
| `qemu/` | the running firmware, over serial, HTTP and DNS | ESP-IDF and QEMU |

Unit tests are skipped, with the reason shown, when a tool is missing. The QEMU
tests fail instead, so a broken setup cannot look like a pass.

## QEMU tests

Each test boots its own factory-fresh copy of the firmware. The compiled
firmware is shared, but each test gets independent flash and eFuse images so
changes cannot leak between tests. Install QEMU once:

```sh
python $IDF_PATH/tools/idf_tools.py install qemu-xtensa
```

It also needs the `libslirp0`, `libsdl2-2.0-0`, `libpixman-1-0` and
`libgcrypt20` system packages.

What QEMU cannot check:

- **Wi-Fi:** `components/network/radio_fake.cpp` stands in for it. Networks
  named `test-ok...` connect, `test-drop...` connect then drop, others fail.
- **PSRAM:** turned off, because QEMU's emulation of it crashes.
- **Which side a request came from:** all of them count as access point clients.

A failing test prints the device's serial log.
