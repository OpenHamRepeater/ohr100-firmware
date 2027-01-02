"""The debug commands. QEMU has no SD card, so only UDP logging can run fully."""
import socket

import pytest

HOST_FROM_DEVICE = "10.0.2.2"      # QEMU's address for the PC


@pytest.fixture
def listener():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        s.settimeout(0.5)
        yield s


def received(listener) -> list[str]:
    lines = []
    try:
        while len(lines) < 500:
            lines.append(listener.recv(2048).decode(errors="replace"))
    except socket.timeout:
        pass
    return lines


def make_log_line(device, baud):
    """Applying a serial setting is a convenient thing that logs."""
    mark = device.mark()
    assert device.command(f"config set uart.baud {baud}").startswith("OK")
    device.expect(rf"Console: {str(baud)[:2]}\d+ baud", 5, mark)


def test_log_to_udp(device, listener):
    port = listener.getsockname()[1]
    assert device.command(
        f"debug log-to-udp {HOST_FROM_DEVICE} {port}") == "OK UDP logging on"
    make_log_line(device, 9600)
    lines = received(listener)
    matching = [line for line in lines if "uart: Console: 96" in line]
    assert len(matching) == 1, lines
    assert matching[0].startswith("I (") and matching[0].count("\n") == 1
    assert matching[0].endswith("\n") and "\x1b" not in matching[0]

    # Leaving out the port, or both, turns it off.
    for off in (f"debug log-to-udp {HOST_FROM_DEVICE}", "debug log-to-udp"):
        device.command(f"debug log-to-udp {HOST_FROM_DEVICE} {port}")
        assert device.command(off) == "OK UDP logging off"
        received(listener)
        make_log_line(device, 19200)
        make_log_line(device, 9600)
        assert received(listener) == []


def test_udp_logging_does_not_survive_a_restart(device, listener):
    port = listener.getsockname()[1]
    device.command(f"debug log-to-udp {HOST_FROM_DEVICE} {port}")
    device.restart()
    received(listener)
    make_log_line(device, 9600)
    assert received(listener) == []


def test_arguments_and_missing_card(device):
    for bad in ("log-to-udp a_b 5", "log-to-udp 10.0.2.2 0",
                "log-to-udp 10.0.2.2 65536", "log-to-udp 10.0.2.2 5 6",
                "save-coredump", "log-to-disk log.txt"):
        assert device.command(f"debug {bad}").startswith("ERR 4"), bad
    assert device.command("debug log-to-disk") == "OK disk logging off"
    assert "No core dump" in device.command("debug save-coredump core.bin")
    assert "debug log-to-udp" in device.command("help debug")


def test_debug_needs_permission(device):
    assert device.type("103 07 7980").startswith("ERR 3")    # not logged in
    device.type("101 01 123456")
    device.type("103 07 7980")
    device.type("105 07 7777")
    device.type("106 07 002")       # cliRead only: may not use CLI debug commands
    device.type("106 07 111")
    device.type("101 07 7777")
    assert device.type("111").startswith("OK CLI mode")
    assert device.type("debug log-to-udp").startswith("ERR 3")
