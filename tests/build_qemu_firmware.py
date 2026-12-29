#!/usr/bin/env python3
"""Build and package the firmware image used by the QEMU tests."""
import sys
from pathlib import Path

TESTS = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS / "qemu"))

from device import BUILD, SetupError, build_firmware  # noqa: E402

READY = BUILD / ".qemu-firmware-ready"


def main() -> int:
    # Invalidate the previous success marker before touching build outputs.
    READY.unlink(missing_ok=True)

    try:
        flash, efuse = build_firmware(BUILD)
    except SetupError as error:
        print(error, file=sys.stderr)
        return 1

    READY.write_text("ready\n", encoding="utf-8")
    print(f"QEMU firmware ready: {flash} and {efuse}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
