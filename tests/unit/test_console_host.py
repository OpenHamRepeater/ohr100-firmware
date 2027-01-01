"""Build and run the console session's C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

COMPONENTS = Path(__file__).parents[2] / "components"


def test_console_session(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_session"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions",
         "-Iinclude", "-I../command_nexus/include",
         "host_test/test_session.cpp", "console_session.cpp",
         "../command_nexus/nexus.cpp", "../command_nexus/parser.cpp",
         "../command_nexus/registry.cpp", "-o", str(binary)],
        cwd=COMPONENTS / "console", capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stdout + run.stderr


def test_config_cli_commands(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_config_cli"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions",
         "-Ihost_test/stub", "-Iinclude", "-I../command_nexus/include",
         "-I../config_store/include", "-I../config_store/host_test/stub",
         "-I../storage/include",
         "host_test/test_config_cli.cpp", "config_cli.cpp",
         "../command_nexus/nexus.cpp", "../command_nexus/parser.cpp",
         "../command_nexus/registry.cpp", "-o", str(binary)],
        cwd=COMPONENTS / "console", capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
