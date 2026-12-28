"""Build and run the command nexus's C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

NEXUS = Path(__file__).parents[2] / "components" / "command_nexus"


def test_parser_and_registry(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_core"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions",
         "-Iinclude", "host_test/test_core.cpp", "parser.cpp", "registry.cpp",
         "-o", str(binary)],
        cwd=NEXUS, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
