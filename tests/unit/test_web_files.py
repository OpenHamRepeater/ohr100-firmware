"""Checks on the web UI's source files that need no firmware."""
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

WEB = Path(__file__).parents[2] / "components" / "web"
WWW = WEB / "www"
FILES = sorted(p.name for p in WWW.iterdir())
SERVER = (WEB / "server.cpp").read_text()


def test_every_file_is_built_into_the_firmware():
    cmake = (WEB / "CMakeLists.txt").read_text()
    listed = re.search(r"set\(web_files(.*?)\)", cmake, re.S).group(1).split()
    assert sorted(listed) == FILES


@pytest.mark.parametrize("name", FILES)
def test_every_file_is_served(name):
    symbol = name.replace(".", "_")
    assert f"WEB_FILE({symbol});" in SERVER
    assert f"{symbol}_start, {symbol}_end}}" in SERVER


@pytest.mark.parametrize("name", [f for f in FILES if f.endswith(".html")])
def test_local_links_lead_somewhere(name):
    routes = set(re.findall(r'\{"(/[^"]*)",', SERVER))
    links = re.findall(r'(?:href|src)="(/[^"]*)"', (WWW / name).read_text())
    assert links, "expected at least a stylesheet"
    assert set(links) <= routes


def check_javascript(path):
    node = shutil.which("node")
    if not node:
        pytest.skip("node is not installed")
    result = subprocess.run([node, "--check", str(path)], capture_output=True, text=True)
    assert result.returncode == 0, result.stderr


def test_javascript_parses():
    check_javascript(WWW / "app.js")


@pytest.mark.parametrize("name", FILES)
def test_minifier(name, tmp_path):
    for module in ("minify_html", "rcssmin", "rjsmin"):
        pytest.importorskip(module, reason="see components/web/requirements.txt")
    output = tmp_path / name
    subprocess.run([sys.executable, str(WEB / "minify.py"), str(WWW / name), str(output)],
                   check=True)
    assert 0 < output.stat().st_size <= (WWW / name).stat().st_size
    if name.endswith(".js"):
        check_javascript(output)
