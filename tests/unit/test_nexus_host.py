"""Build and run the command nexus's C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

NEXUS = Path(__file__).parents[2] / "components" / "command_nexus"


@pytest.mark.parametrize("program, sources", [
    ("test_core", ["parser.cpp", "registry.cpp"]),
    ("test_builtin", ["parser.cpp", "registry.cpp", "nexus.cpp", "builtin_commands.cpp"]),
    ("test_dispatch", ["parser.cpp", "registry.cpp", "nexus.cpp"]),
])
def test_nexus(tmp_path, program, sources):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / program
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions",
         "-pthread",
         "-Iinclude", f"host_test/{program}.cpp", *sources,
         "-o", str(binary)],
        cwd=NEXUS, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
