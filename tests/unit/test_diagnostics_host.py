"""Build and run the diagnostics component's C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

COMPONENTS = Path(__file__).parents[2] / "components"


def test_diagnostics(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_diagnostics"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions",
         "-Ihost_test/stub", "-Iinclude", "-I.", "-I../command_nexus/include",
         "-I../config_store/include", "-I../storage/include",
         "host_test/test_diagnostics.cpp", "cli_commands.cpp", "coredump.cpp",
         "log_line.cpp", "../command_nexus/nexus.cpp",
         "../command_nexus/parser.cpp", "../command_nexus/registry.cpp",
         "-o", str(binary)],
        cwd=COMPONENTS / "diagnostics", capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], cwd=tmp_path, capture_output=True,
                         text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
