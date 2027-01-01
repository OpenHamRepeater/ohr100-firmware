"""A minimal Telnet client for the tests.

QEMU accepts the host side of a forwarded port whether or not the device is
listening, then drops it, so "closed" is only known by reading.
"""
import re
import socket
import time


class Closed(Exception):
    pass


# Prompts have no line ending, so they arrive in front of the next line.
PROMPTS = re.compile(r"^(?:[>#] )+")


class Telnet:
    def __init__(self, device, guest_port):
        self._socket = socket.create_connection(
            ("127.0.0.1", device.telnet_ports[guest_port]), timeout=10)
        self._data = b""

    def send(self, text: str | bytes):
        self._socket.sendall(text.encode() if isinstance(text, str) else text)

    def line(self, timeout: float = 10) -> str:
        deadline = time.monotonic() + timeout
        while b"\r\n" not in self._data:
            self._socket.settimeout(max(0.01, deadline - time.monotonic()))
            try:
                received = self._socket.recv(4096)
            except ConnectionError:
                received = b""
            if not received:
                raise Closed
            self._data += received
        line, self._data = self._data.split(b"\r\n", 1)
        return PROMPTS.sub("", line.decode(errors="replace"))

    def type(self, line: str, timeout: float = 10) -> str:
        """Send a line and return the first line of the reply."""
        self.send(line + "\r\n")
        return self.line(timeout)

    def closed(self, timeout: float = 5) -> bool:
        try:
            while True:
                self.line(timeout)
        except Closed:
            return True
        except TimeoutError:
            return False

    def close(self):
        self._socket.close()


def connect(device, guest_port, timeout: float = 10) -> Telnet:
    """Connect, retrying until the device is listening."""
    deadline = time.monotonic() + timeout
    while True:
        client = Telnet(device, guest_port)
        try:
            if not client.line(3).startswith("OpenHamRouter v"):    # greeting
                raise Closed
            # An empty line says nothing; "0" gets an error back.
            if client.type("0", 3).startswith("ERR 4"):
                return client
        except (Closed, TimeoutError):
            pass
        client.close()
        if time.monotonic() > deadline:
            raise AssertionError(f"Nothing answered on port {guest_port}")
        time.sleep(0.2)
