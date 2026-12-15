# Development

Install and usage steps are in [the ESP-IDF setup guide](../ESP-IDF%20Setup%20Guide%20—%20Repeater%20Controller%20Repo.md).
Target: ESP-IDF v6.1.1, ESP32-S3-WROOM-1 N16R8.

## Layout

| Path | Purpose |
| --- | --- |
| `main/` | `app_main`, wires components together |
| `components/repeater_core/` | Platform-independent logic (timers, state machine, DSP). No ESP-IDF includes. |
| `components/platform/` | ESP-IDF glue: network, storage, OTA, web, MQTT |
| `host_tests/` | Unit tests for `repeater_core`, built with the PC compiler |
| `tools/` | Helper scripts |

## Dependencies

Managed components are listed in `main/idf_component.yml` (currently `espressif/esp-dsp`
for biquad/Goertzel work). The first build creates `dependencies.lock`; commit it.

## Dev container

`.devcontainer/` uses the `espressif/idf` image pinned in `tools/idf-docker.sh`.
Uncomment the `--device` line to pass a serial port through.

## Commands

```bash
# Firmware (in an activated ESP-IDF shell)
idf.py set-target esp32s3
idf.py build
idf.py -p PORT flash monitor

# Firmware without a native install (build only)
tools/idf-docker.sh set-target esp32s3
tools/idf-docker.sh build

# Host unit tests
cmake -S host_tests -B host_tests/build -G Ninja
cmake --build host_tests/build
ctest --test-dir host_tests/build --output-on-failure

# Static analysis (host code only; needs clang-tidy installed)
clang-tidy -p host_tests/build components/repeater_core/repeater_core.c host_tests/test_timer.c

# Formatting / hooks
pre-commit install
```

Run `idf.py set-target esp32s3` once; commit `dependencies.lock` if the component manager creates one.
