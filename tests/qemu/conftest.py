"""Fixtures for tests that run the firmware in QEMU."""
import shutil
from pathlib import Path

import pytest
from filelock import FileLock

from device import BUILD, Device, SetupError, build_firmware, find_qemu


def pytest_collection_modifyitems(items):
    here = Path(__file__).parent
    for item in items:
        if here in item.path.parents:
            item.add_marker(pytest.mark.qemu)


@pytest.fixture(scope="session")
def firmware(worker_id, testrun_uid, tmp_path_factory):
    """Build once per pytest run and share immutable images across workers."""
    try:
        find_qemu()
        BUILD.mkdir(parents=True, exist_ok=True)
        flash = BUILD / "qemu_flash.bin"
        efuse = BUILD / "qemu_efuse.bin"
        run_marker = BUILD / ".pytest-run-id"

        # Each xdist worker has its own session fixture. Serialize access to
        # the shared build tree and use the run ID to make only the first
        # worker perform the build. Copy the outputs while holding the lock,
        # so another pytest invocation cannot replace them during the copy.
        with FileLock(str(BUILD / ".firmware-build.lock")):
            marker_matches = (
                run_marker.is_file()
                and run_marker.read_text(encoding="utf-8") == testrun_uid
            )
            if not marker_matches or not flash.is_file() or not efuse.is_file():
                flash, efuse = build_firmware(BUILD)
                run_marker.write_text(testrun_uid, encoding="utf-8")

            worker_dir = tmp_path_factory.mktemp(f"qemu-firmware-{worker_id}")
            worker_flash = worker_dir / flash.name
            worker_efuse = worker_dir / efuse.name
            shutil.copy2(flash, worker_flash)
            shutil.copy2(efuse, worker_efuse)

        return worker_flash, worker_efuse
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
        unit.expect(r"All tasks started", since=0)
        # The network task logs a moment later; wait so tests cannot race it.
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
