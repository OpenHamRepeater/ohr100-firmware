"""Build the test firmware and drive it in QEMU: serial console, HTTP and DNS."""
import base64
import http.client
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
import warnings
from pathlib import Path

PROJECT = Path(__file__).parents[2]
BUILD = PROJECT / "build-test"
DEVICE_IP = "10.0.2.15"     # what QEMU's DHCP server hands out
BOOT_TIMEOUT = 30

ANSI = re.compile(r"\x1b\[[0-9;]*m")
PROMPT = re.compile(r"^(?:[>#] )+", re.M)
# Log messages and the simulated radio's, which may arrive at any time.
LOG_LINE = re.compile(r"^(?:[EWIDV] \(\d+\) |FAKE_RADIO ).*\n", re.M)


class SetupError(Exception):
    """The tools needed to run the firmware are not available."""


def find_qemu() -> str:
    found = shutil.which("qemu-system-xtensa")
    if not found:
        raise SetupError("qemu-system-xtensa is not on PATH. Install it with\n"
                         "  python $IDF_PATH/tools/idf_tools.py install qemu-xtensa\n"
                         "and activate ESP-IDF again.")
    return found


def run(command, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, **kwargs)
    if result.returncode != 0:
        raise SetupError(f"{' '.join(map(str, command))} failed:\n"
                         + (result.stdout + result.stderr)[-4000:])


def build_firmware(build_dir: Path = BUILD) -> tuple[Path, Path]:
    """Build the shared firmware images in build_dir.

    The pytest session builds these once. Each Device copies both images into
    its own temporary directory so emulated flash/eFuse state stays isolated.
    """
    idf_path = os.environ.get("IDF_PATH")
    if not idf_path:
        raise SetupError("IDF_PATH is not set. Run the tests from an ESP-IDF shell.")
    build_dir.mkdir(parents=True, exist_ok=True)
    run([sys.executable, f"{idf_path}/tools/idf.py",
         "-B", str(build_dir), f"-DSDKCONFIG={build_dir}/sdkconfig",
         "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;tests/qemu/sdkconfig.qemu",
         "build"], cwd=PROJECT)

    flash = build_dir / "qemu_flash.bin"
    run([sys.executable, "-m", "esptool", "--chip", "esp32s3", "merge-bin",
         "-o", str(flash), "--pad-to-size", "16MB", "@flash_args"], cwd=build_dir)

    # The same blank eFuses that "idf.py qemu" uses.
    sys.path.insert(0, f"{idf_path}/tools")
    from idf_py_actions.qemu_ext import QEMU_TARGETS
    efuse = build_dir / "qemu_efuse.bin"
    efuse.write_bytes(QEMU_TARGETS["esp32s3"].default_efuse)
    return flash, efuse


# Guest TCP ports the tests can reach: the default Telnet range and a moved one.
TELNET_PORTS = (2323, 2324, 2325, 2326, 2327, 3000, 3001)


def free_port(kind=socket.SOCK_STREAM) -> int:
    with socket.socket(socket.AF_INET, kind) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Response:
    def __init__(self, status, headers, body):
        self.status, self.headers, self.body = status, headers, body
        self.text = body.decode(errors="replace")

    def json(self):
        return json.loads(self.body)


class Device:
    """One emulated unit. Its flash/eFuse and settings survive restart()."""

    def __init__(self, flash: Path, efuse: Path, work_dir: Path):
        self.flash = work_dir / "flash.bin"
        self.efuse = work_dir / "efuse.bin"
        shutil.copy(flash, self.flash)     # every device starts factory fresh
        shutil.copy(efuse, self.efuse)     # eFuse state is private to this device
        self._log = bytearray()
        self._read = 0          # how far expect() has got
        self.admin_password = "123456"
        self._cli = False
        self._syncs = 0
        self._process = None

    # --- lifecycle ---

    def start(self):
        self.http_port = free_port()
        self.dns_port = free_port(socket.SOCK_DGRAM)
        self.telnet_ports = {guest: free_port() for guest in TELNET_PORTS}
        telnet = "".join(f",hostfwd=tcp:127.0.0.1:{host}-:{guest}"
                         for guest, host in self.telnet_ports.items())
        self._process = subprocess.Popen(
            [find_qemu(), "-M", "esp32s3",
             "-drive", f"file={self.flash},if=mtd,format=raw",
             "-drive", f"file={self.efuse},if=none,format=raw,id=efuse",
             "-global", "driver=nvram.esp32s3.efuse,property=drive,value=efuse",
             "-global", "driver=timer.esp32s3.timg,property=wdt_disable,value=true",
             "-nic", "user,model=open_eth,"
                     f"hostfwd=tcp:127.0.0.1:{self.http_port}-:80,"
                     f"hostfwd=udp:127.0.0.1:{self.dns_port}-:53{telnet}",
             "-display", "none", "-monitor", "none", "-serial", "stdio"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self._read = len(self._log)
        self._reader = threading.Thread(target=self._collect, args=(self._process,), daemon=True)
        self._reader.start()
        self.expect(r"All tasks started", BOOT_TIMEOUT)
        self._wait_for_console()

    def stop(self):
        if self._process:
            self._process.kill()
            self._process.wait()
            self._reader.join(timeout=5)
            self._process = None
        else:
            warnings.warn("stop() called on a device that is already stopped")

    def restart(self):
        """Like a power cycle."""
        time.sleep(0.5)     # let QEMU finish writing the flash image
        self.stop()
        self.start()

    # --- serial ---

    def _collect(self, process):
        while chunk := process.stdout.read1(4096):
            self._log += chunk

    @property
    def log(self) -> str:
        """Everything printed so far, without colour codes."""
        return ANSI.sub("", self._log.decode(errors="replace").replace("\r", ""))

    def mark(self) -> int:
        """A position in the log, to search only what comes later."""
        return len(self.log)

    def expect(self, pattern: str, timeout: float = 10, since: int | None = None) -> re.Match:
        """Wait for output matching pattern, after the previous match or since a mark."""
        start = self._read if since is None else since
        end = time.monotonic() + timeout
        while True:
            match = re.compile(pattern).search(self.log, start)
            if match:
                self._read = match.end()
                return match
            if self._process.poll() is not None:
                raise AssertionError(f"QEMU exited ({self._process.returncode}) "
                                     f"while waiting for {pattern!r}")
            if time.monotonic() > end:
                raise AssertionError(f"Timed out after {timeout}s waiting for {pattern!r}")
            time.sleep(0.05)

    def _send(self, text: str):
        data = text.encode()
        for i in range(0, len(data), 32):   # the emulated UART has a small FIFO
            self._process.stdin.write(data[i:i + 32])
            self._process.stdin.flush()
            time.sleep(0.01)

    def _wait_for_console(self):
        for _ in range(20):
            since = self.mark()
            self._send("100\n")     # healthcheck; refused until logged in
            try:
                self.expect(r"(ERR 3|OK Controller Active)[^\n]*\n", 0.5, since)
                self._cli = False
                return
            except AssertionError:
                pass
        raise AssertionError("The serial console did not respond")

    def type(self, line: str) -> str:
        """Send one command mode line and return the reply."""
        since = self.mark()
        self._send(f"{line}\n")
        return self.expect(r"(?m)^(OK|ERR)\b[^\n]*(?=\n)", 10, since).group(0)

    def command_mode(self):
        """Leave CLI mode, if a command() left the console in it."""
        if self._cli:
            assert self.type("exit") == "OK command mode"
            self._cli = False

    def _enter_cli(self):
        if self._cli:
            return
        reply = self.type(f"101 01 {self.admin_password}")
        assert reply.startswith("OK"), reply
        reply = self.type("111")
        assert reply.startswith("OK"), reply
        self._cli = True

    def command(self, line: str, retry: bool = True) -> str:
        """Run a CLI mode command and return what it printed, without log lines."""
        self._enter_cli()
        self._syncs += 1
        marker = f"#sync{self._syncs}"      # unknown, so it prints an error
        since = self.mark()
        self._send(f"{line}\n{marker}\n")
        # Other tasks may log between the echoed marker and its reply.
        self.expect(re.escape(marker) + r"\n(?:(?:[EWIDV] \(\d+\) |FAKE_RADIO ).*\n)*"
                    r"ERR 2 Unknown command[^\n]*\n", 10, since)
        output = self.log[since:]
        output = output[:output.index(marker)]
        output = PROMPT.sub("", output)
        output = LOG_LINE.sub("", output)
        # Drop the console's echo of what was typed.
        for typed in line.split("\n"):
            output = output.replace(typed + "\n", "", 1)
        output = output.strip()
        if output.startswith("ERR 3 ") and retry:     # the login timed out
            self.command_mode()
            return self.command(line, retry=False)
        return output

    # --- network ---

    def http(self, method, path, body=None, headers=None, host=DEVICE_IP,
             auth=True) -> Response:
        """An HTTP request. body may be bytes, str, or a dict sent as JSON."""
        headers = dict(headers or {})
        if auth:
            login = base64.b64encode(f"ADMIN:{self.admin_password}".encode()).decode()
            headers.setdefault("Authorization", f"Basic {login}")
        if isinstance(body, dict):
            body = json.dumps(body)
            headers.setdefault("Content-Type", "application/json")
        connection = http.client.HTTPConnection("127.0.0.1", self.http_port, timeout=10)
        try:
            connection.request(method, path, body, {"Host": host, **headers})
            reply = connection.getresponse()
            return Response(reply.status, dict(reply.getheaders()), reply.read())
        finally:
            connection.close()

    def configure(self, module: str, **values):
        """Change settings through the REST API."""
        reply = self.http("PATCH", "/api/v1/config", {"format": 1, module: values})
        assert reply.status == 204, reply.text

    def dns_lookup(self, name: str, timeout: float = 2) -> str | None:
        """Ask the device's DNS server for an A record. None if it stays silent."""
        query = b"\x12\x34\x01\x00\x00\x01\x00\x00\x00\x00\x00\x00"
        query += b"".join(bytes([len(part)]) + part.encode() for part in name.split("."))
        query += b"\x00\x00\x01\x00\x01"
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.settimeout(timeout)
            s.sendto(query, ("127.0.0.1", self.dns_port))
            try:
                return socket.inet_ntoa(s.recv(512)[-4:])
            except socket.timeout:
                return None
