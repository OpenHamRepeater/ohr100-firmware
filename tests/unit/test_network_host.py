"""Build and run the network logic's C++ tests on the PC."""
import shutil
import subprocess
from pathlib import Path

import pytest

NETWORK = Path(__file__).parents[2] / "components" / "network"


def test_connection_policy_and_dns_replies(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is not installed")
    binary = tmp_path / "test_policy"
    build = subprocess.run(
        [compiler, "-std=c++23", "-Wall", "-Wextra", "-Werror", "-g",
         "-fsanitize=address,undefined",
         "-I.", "-Iinclude", "-Ihost_test/stub", "-I../command_nexus/include",
         "-I../config_store/include", "-I../config_store/host_test/stub",
         "host_test/test_policy.cpp", "policy.cpp", "dns_reply.cpp", "-o", str(binary)],
        cwd=NETWORK, capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert run.returncode == 0, run.stdout + run.stderr
