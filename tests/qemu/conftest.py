"""Fixtures for tests that run the firmware in QEMU."""
from pathlib import Path

import pytest

from device import BUILD, Device, SetupError, find_qemu


def pytest_collection_modifyitems(items):
    here = Path(__file__).parent
    for item in items:
        if here in item.path.parents:
            item.add_marker(pytest.mark.qemu)


@pytest.fixture(scope="session")
def firmware():
    """Use the firmware prepared by the VS Code build task."""
    try:
        find_qemu()
    except SetupError as error:
        pytest.fail(str(error), pytrace=False)

    flash = BUILD / "qemu_flash.bin"
    efuse = BUILD / "qemu_efuse.bin"
    ready = BUILD / ".qemu-firmware-ready"
    if not ready.is_file() or not flash.is_file() or not efuse.is_file():
        pytest.fail(
            "QEMU firmware has not been built. Run the "
            "'Build QEMU Firmware' VS Code task first.",
            pytrace=False,
        )

    return flash, efuse


@pytest.fixture
def device(firmware, tmp_path, request):
    """A factory-fresh unit, booted, with its access point up."""
    unit = Device(*firmware, tmp_path)
    request.node.device = unit      # for the report hook
    try:
        unit.start()
        # The network task decides a moment after boot; wait so tests cannot race it.
        unit.expect(r"Access point on", since=0)
        yield unit
    finally:
        unit.stop()
        unit.flash.unlink(missing_ok=True)     # 16 MB each
        unit.efuse.unlink(missing_ok=True)


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    """Show the serial log when a test fails."""
    report = (yield).get_result()
    unit = getattr(item, "device", None)
    if report.failed and unit:
        report.sections.append(("serial log", unit.log[-8000:]))
