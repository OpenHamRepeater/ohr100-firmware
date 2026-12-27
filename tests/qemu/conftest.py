"""Fixtures for tests that run the firmware in QEMU."""
from pathlib import Path

import pytest

from device import Device, SetupError, build_firmware, find_qemu


def pytest_collection_modifyitems(items):
    here = Path(__file__).parent
    for item in items:
        if here in item.path.parents:
            item.add_marker(pytest.mark.qemu)


@pytest.fixture(scope="session")
def firmware():
    """Built once per run."""
    try:
        find_qemu()
        return build_firmware()
    except SetupError as error:
        # Fail rather than skip, so a broken setup cannot look like a pass.
        pytest.fail(str(error), pytrace=False)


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


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    """Show the serial log when a test fails."""
    report = (yield).get_result()
    unit = getattr(item, "device", None)
    if report.failed and unit:
        report.sections.append(("serial log", unit.log[-8000:]))
