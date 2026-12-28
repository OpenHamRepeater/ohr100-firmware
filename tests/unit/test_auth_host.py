"""Build and run Auth's C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

COMPONENTS = Path(__file__).parents[2] / "components"


@pytest.mark.parametrize("program, sources", [
    ("test_auth", ["auth.cpp", "auth_format.cpp", "auth_records.cpp"]),
    ("test_auth_commands", ["auth.cpp", "auth_format.cpp", "auth_records.cpp", "auth_commands.cpp",
                            "../command_nexus/nexus.cpp",
                            "../command_nexus/parser.cpp",
                            "../command_nexus/registry.cpp"]),
])
def test_auth(tmp_path, program, sources):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / program
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions",
         "-Iinclude", "-I../command_nexus/include",
         f"host_test/{program}.cpp", *sources, "-o", str(binary)],
        cwd=COMPONENTS / "auth", capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
