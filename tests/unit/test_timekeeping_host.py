"""Build and run the time CLI command test on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

TIMEKEEPING = Path(__file__).parents[2] / "components" / "timekeeping"


def test_time_cli_commands(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_time_cli"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-pthread",
         "-Iinclude", "-I../network/host_test/stub", "-I../config_store/include", "-I../command_nexus/include",
         "host_test/test_cli_commands.cpp", "cli_commands.cpp",
         "../command_nexus/nexus.cpp", "../command_nexus/parser.cpp",
         "../command_nexus/registry.cpp", "-o", str(binary)],
        cwd=TIMEKEEPING, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
