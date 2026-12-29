# Tests

From the project root, in an ESP-IDF shell:

```sh
python -m pip install -r tests/requirements.txt    # once
python -m pytest tests -n 2
```

`pytest-xdist` runs tests in parallel. The QEMU firmware is built once per
pytest run and its completed images are shared by all workers. Each test gets
its own flash and eFuse copies, so changes made by one test cannot affect another.
Adjust `-n 2` to match the resources available on your host.

| Folder | What it covers | Needs |
|---|---|---|
| `unit/` | plain logic and source files, on your PC | `g++` |
| `qemu/` | the running firmware, over serial, HTTP and DNS | ESP-IDF and QEMU |

Unit tests are skipped, with the reason shown, when a tool is missing. The QEMU
tests fail instead, so a broken setup cannot look like a pass.

```sh
python -m pytest tests -m "not qemu"       # fast ones only
python -m pytest tests/qemu -k boot -n 2  # a few of the QEMU ones, in parallel
```

## QEMU tests

Each test boots its own factory-fresh copy. Install QEMU once:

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
