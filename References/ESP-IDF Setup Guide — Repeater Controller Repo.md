# ESP-IDF Setup Guide for the Repeater Controller Repo

Draft v0.1 · December 15, 2026 · ESP32-S3 · ESP-IDF v6.1.1 (current stable at time of writing)

## Overview

This guide installs the ESP-IDF toolchain, proves it works with a stock example, then creates a new git repo with a layout that fits this project. Commands are for Linux and macOS; Windows differences are called out.

Two rules from Espressif: the build system does not support spaces in paths to ESP-IDF or to projects, and Python 3.10 (Linux) or 3.11 (macOS) is the minimum.

## 1. Install the ESP-IDF Installation Manager (EIM)

Since v6.0, Espressif's recommended installer is the [ESP-IDF Installation Manager](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/linux-setup.html) (EIM). It installs ESP-IDF, the compilers and the Python environment together.

**Debian or Ubuntu**

```bash
echo "deb [trusted=yes] https://dl.espressif.com/dl/eim/apt/ stable main" | sudo tee /etc/apt/sources.list.d/espressif.list
sudo apt update
sudo apt install eim-cli    # use "eim" instead for CLI plus GUI
```

**Fedora or RHEL:** see the [Linux page](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/linux-setup.html) for the DNF repository file, then `sudo dnf install eim-cli`.

**macOS**

```bash
brew install libgcrypt glib pixman sdl2 libslirp dfu-util cmake python
brew tap espressif/eim
brew install eim            # CLI; or: brew install --cask eim-gui
```

**Windows**

```powershell
winget install Espressif.EIM-CLI
```

Other Linux distributions: install the [prerequisites](https://docs.espressif.com/projects/idf-im-ui/en/latest/prerequisites.html#linux) first, then download EIM from [dl.espressif.com/dl/eim](https://dl.espressif.com/dl/eim/).

## 2. Install ESP-IDF, pinned to one version

Pin the version so every contributor and CI build uses the same toolchain.

```bash
eim install -i v6.1.1
```

Plain `eim install` installs the latest stable release. For a guided install, run `eim wizard`. When it finishes, EIM prints the command that activates the environment. Copy it exactly; don't guess the path. Each new terminal needs that activation command (or the GUI's **Open IDF Terminal** button) before `idf.py` works.

EIM also saves your setup to `eim_config.toml` in the installation directory. Keep a copy in the repo (step 5) so others can reproduce the install.

## 3. Give your user access to the serial port

- **Linux:** add yourself to the serial group, then log out and in. On Ubuntu: `sudo usermod -aG dialout $USER`. The S3's built-in USB port typically appears as `/dev/ttyACM0`.
- **macOS:** ports look like `/dev/cu.usbmodem*`; no setup needed.
- **Windows:** the port appears as `COMx` in Device Manager.

The S3 dev board has two USB connectors on some models: one for the USB-serial bridge and one for the chip's native USB. Start with the one labeled UART or COM.

## 4. Smoke test with a stock example

Before creating your own project, confirm the toolchain and board work.

```bash
# in an activated ESP-IDF terminal
cp -r $IDF_PATH/examples/get-started/hello_world ~/hello_world
cd ~/hello_world
idf.py set-target esp32s3
idf.py -p PORT flash monitor
```

Replace `PORT` with your port, or leave `-p PORT` out and `idf.py` will try to detect it. Exit the monitor with `Ctrl+]`. Note that `set-target` clears existing builds and configuration in the project.

## 5. Create the repo

```bash
mkdir -p ~/src/repeater-controller && cd ~/src/repeater-controller
git init -b main
mkdir -p main components tools host_tests
cp /path/to/eim_config.toml tools/     # from step 2
curl -o LICENSE https://www.gnu.org/licenses/agpl-3.0.txt
```

Proposed layout:

```text
repeater-controller/
├── CMakeLists.txt
├── partitions.csv
├── sdkconfig.defaults
├── main/                     # app_main: wires components together
├── components/
│   ├── repeater_core/        # audio, DSP, COS/CTCSS, timers, ID, PTT (no platform calls)
│   └── platform/             # network, storage, OTA, web, MQTT
├── host_tests/               # core logic tested on a PC
├── tools/                    # eim_config.toml, scripts
└── LICENSE                   # AGPL-3.0
```

**`CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(repeater_controller)
```

**`main/CMakeLists.txt`**

```cmake
idf_component_register(SRCS "main.c" INCLUDE_DIRS ".")
```

**`main/main.c`**

```c
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "esp_log.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "repeater controller starting");
}
```

**`partitions.csv`** (two OTA slots, as required for A/B updates with rollback)

```csv
# Name,   Type, SubType, Offset, Size
nvs,      data, nvs,     ,       0x6000
otadata,  data, ota,     ,       0x2000
phy_init, data, phy,     ,       0x1000
ota_0,    app,  ota_0,   ,       3M
ota_1,    app,  ota_1,   ,       3M
```

This assumes a 16 MB flash module. Add data partitions (web files, config backup) later and size the app slots to your build.

**`sdkconfig.defaults`**

```text
CONFIG_PARTITION_TABLE_CUSTOM=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"
```

Set the flash size in `idf.py menuconfig` (Serial flasher config) and copy the resulting lines into `sdkconfig.defaults`. Leave `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` off until your firmware calls `esp_ota_mark_app_valid_cancel_rollback()`; once it's on, a newly updated image that doesn't confirm itself is rolled back on the next reboot.

**`.gitignore`**

```text
build/
sdkconfig
sdkconfig.old
managed_components/
.vscode/
.cache/
```

Commit `sdkconfig.defaults` and `dependencies.lock` (created when the component manager first resolves dependencies), but not the generated `sdkconfig`.

Build and make the first commit:

```bash
idf.py set-target esp32s3
idf.py build
git add -A && git commit -m "Initial ESP-IDF project skeleton"
```

## 6. Optional tooling

- **VS Code:** Espressif provides an ESP-IDF extension that builds, flashes and monitors from the editor, and it can use the ESP-IDF versions installed through EIM.
- **Formatting:** add a `.clang-format` at the repo root and a pre-commit hook so style stays consistent.
- **Host tests:** keep `repeater_core` free of ESP-IDF calls so a plain CMake project in `host_tests/` can compile it with the PC compiler and feed it recorded audio.
- **CI:** build on every push with Espressif's Docker image. The example below uses `espressif/idf:v6.1.1`; check that tag exists before relying on it.

```yaml
# .github/workflows/build.yml
name: build
on: [push, pull_request]
jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v4
      - name: Build firmware
        run: |
          docker run --rm -v "$PWD:/project" -w /project espressif/idf:v6.1.1 \
            bash -c "idf.py set-target esp32s3 && idf.py build"
```

## 7. Everyday commands

| Task | Command |
| --- | --- |
| Choose chip (clears build) | `idf.py set-target esp32s3` |
| Settings menu | `idf.py menuconfig` |
| Build | `idf.py build` |
| Build, flash and monitor | `idf.py -p PORT flash monitor` |
| Monitor only | `idf.py -p PORT monitor` |
| Erase flash | `idf.py -p PORT erase-flash` |
| Clean | `idf.py fullclean` |
| All commands | `idf.py --help` |

## 8. Troubleshooting

- **`idf.py: command not found`:** the environment isn't activated in this terminal. Run the activation command EIM printed.
- **Port permission denied (Linux):** you aren't in the serial group yet, or haven't logged out since adding yourself.
- **Board not found:** try the other USB connector and a data-capable cable. Some boards need BOOT held while pressing RESET to enter download mode.
- **Build errors after changing chips:** run `idf.py fullclean` and then `idf.py set-target esp32s3` again.
- **Install failures:** EIM has a Logs view in the GUI, and the CLI prints errors. Check the Python version first.

## Sources

- [ESP-IDF Get Started (ESP32-S3, v6.1.1)](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/index.html)
- [Installation on Linux](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/linux-setup.html)
- [Installation on macOS](https://docs.espressif.com/projects/esp-idf/en/latest/get-started/macos-setup.html)
- [Installation on Windows](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/windows-setup.html)
- [Start a project on Linux and macOS](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/linux-macos-start-project.html)
- [OTA and app rollback](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/ota.html)
