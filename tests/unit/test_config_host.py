"""Build and run the config_store helpers' C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

CONFIG = Path(__file__).parents[2] / "components" / "config_store"


def test_per_interface_settings(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_per_interface"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-Wno-missing-field-initializers",
         "-Ihost_test/stub", "-Iinclude", "host_test/test_per_interface.cpp", "-o", str(binary)],
        cwd=CONFIG, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
