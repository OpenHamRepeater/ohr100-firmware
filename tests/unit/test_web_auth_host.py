"""Build and run the web server's auth C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

WEB = Path(__file__).parents[2] / "components" / "web"


def test_web_auth(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_auth_check"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined", "-fno-exceptions", "-I.",
         "host_test/test_auth_check.cpp", "auth_check.cpp", "-o", str(binary)],
        cwd=WEB, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
