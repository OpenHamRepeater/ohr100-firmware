"""Build and run the system CLI handlers on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).parents[2]
MAIN = ROOT / "main"
NEXUS = ROOT / "components" / "command_nexus"


def test_system_cli_commands(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")

    binary = tmp_path / "test_system_cli"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-pthread",
         "-I" + str(MAIN),
         "-I" + str(MAIN / "host_test/stub"),
         "-I" + str(NEXUS / "include"),
         str(MAIN / "host_test/test_system_cli.cpp"),
         str(MAIN / "system_cli.cpp"),
         str(NEXUS / "nexus.cpp"),
         str(NEXUS / "parser.cpp"),
         str(NEXUS / "registry.cpp"),
         "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr

    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
