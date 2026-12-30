"""Telnet interfaces: ports, isolation between interfaces and the shared lock."""
import json
import time

import pytest

from telnet import Telnet, connect

LOGIN = "101 01 123456"


@pytest.fixture
def clients(device):
    """Connects to ports and closes the connections afterwards."""
    opened = []

    def open_port(port=2323):
        opened.append(connect(device, port))
        return opened[-1]

    yield open_port
    for client in opened:
        client.close()


def enable(device, count):
    assert device.command(f"config set telnet.count {count}") == "OK"


def nothing_listens(device, port):
    client = Telnet(device, port)
    try:
        client.send("0\r\n")
        return client.closed()
    finally:
        client.close()


def busy_wait(device, holder, tenths):
    """Have holder take the lock, returning once it has it."""
    since = device.mark()
    holder.send(f"999 {tenths:03}\r\n")
    device.expect(r"TEST lock held", 10, since)


def test_disabled_by_default(device):
    assert device.command("config get telnet.count") == "OK 0"
    assert nothing_listens(device, 2323)


def test_settings_are_validated(device):
    for command in ("config set telnet.count 6", "config set telnet.port 80",
                    "config set telnet.port 65532"):
        assert device.command(command).startswith("ERR")


def test_same_as_the_serial_console(device, clients):
    enable(device, 1)
    client = clients()
    assert client.type("100").startswith("ERR 3")
    assert client.type("config export").startswith("ERR 4")        # command mode first
    assert client.type(LOGIN) == "OK Logged in as 01"
    assert client.type("1 0 0") == "OK Controller Active"
    assert client.type("111").startswith("OK CLI mode")
    assert client.type("config get wifi.channel") == "OK 6"
    assert client.type("exit") == "OK command mode"
    # Line endings, backspace and the client's option requests.
    for sent in (b"100\r", b"100\n", b"100\r\x00", b"101\x080\r\n",
                 b"\xff\xfd\x01100\r\n"):
        client.send(sent)
        assert client.line().endswith("OK Controller Active")


def test_one_client_per_port(device, clients):
    enable(device, 1)
    first = clients()
    first.type(LOGIN)
    second = Telnet(device, 2323)
    assert second.line() == "ERR port in use"
    assert second.closed()
    second.close()
    assert first.type("100") == "OK Controller Active"      # undisturbed


def test_login_ends_with_the_connection(device, clients):
    enable(device, 1)
    first = clients()
    first.type(LOGIN)
    first.type("111")
    first.close()
    second = clients()
    assert second.type("100").startswith("ERR 3")           # not logged in, not in CLI


def test_interfaces_do_not_affect_each_other(device, clients):
    enable(device, 2)
    a, b = clients(2323), clients(2324)
    device.command_mode()
    device.type("102")                                      # UART logged out
    assert device.type("100").startswith("ERR 3")

    assert a.type(LOGIN) == "OK Logged in as 01"
    assert b.type("100").startswith("ERR 3")
    assert device.type("100").startswith("ERR 3")

    assert a.type("111").startswith("OK CLI mode")
    assert b.type("config get wifi.channel").startswith("ERR 4")   # still command mode
    assert device.type("config get wifi.channel").startswith("ERR 4")

    # A half typed line stays with its own interface.
    b.send("10")
    assert a.type("config get wifi.channel") == "OK 6"
    b.send("1 01 123456\r\n")
    assert b.line() == "OK Logged in as 01"

    assert b.type("102") == "OK Logged out"
    a.type("exit")
    assert a.type("100") == "OK Controller Active"


def test_more_ports_leave_connections_alone(device, clients):
    enable(device, 1)
    first = clients(2323)
    first.type(LOGIN)
    enable(device, 3)
    second, third = clients(2324), clients(2325)
    assert first.type("100") == "OK Controller Active"
    assert second.type("100").startswith("ERR 3")
    third.type(LOGIN)
    third.type("111")
    assert third.type("config get telnet.count") == "OK 3"


def test_fewer_ports_close_only_the_removed_ones(device, clients):
    enable(device, 3)
    first, second, third = clients(2323), clients(2324), clients(2325)
    for client in (first, second, third):
        client.type(LOGIN)

    enable(device, 1)
    assert second.closed() and third.closed()
    assert first.type("100") == "OK Controller Active"
    assert nothing_listens(device, 2324)

    enable(device, 2)                                       # back, but logged out
    assert clients(2324).type("100").startswith("ERR 3")

    enable(device, 0)
    assert first.closed()
    assert nothing_listens(device, 2323)


def test_removing_your_own_port(device, clients):
    enable(device, 1)
    client = clients()
    client.type(LOGIN)
    client.type("111")
    assert client.type("config set telnet.count 0") == "OK"        # reply, then closed
    assert client.closed()
    assert device.command("config get telnet.count") == "OK 0"


def test_moving_the_ports(device, clients):
    enable(device, 2)
    old = clients(2323)
    assert device.command("config set telnet.port 3000") == "OK"
    assert old.closed()
    assert clients(3000).type("100").startswith("ERR 3")
    assert clients(3001).type("100").startswith("ERR 3")
    assert nothing_listens(device, 2323)


def test_every_port_at_once(device, clients):
    enable(device, 5)
    all_five = [clients(2323 + n) for n in range(5)]
    for client in all_five:
        assert client.type(LOGIN) == "OK Logged in as 01"
    assert device.http("GET", "/api/v1/config").status == 200   # sockets to spare
    for client in all_five:
        assert client.type("100") == "OK Controller Active"


def test_settings_survive_a_restart(device, clients):
    enable(device, 1)
    device.restart()
    assert clients().type("100").startswith("ERR 3")


# --- the execution lock ---

def two_logged_in(device, clients):
    enable(device, 2)
    a, b = clients(2323), clients(2324)
    for client in (a, b):
        client.type(LOGIN)
    return a, b


def test_a_command_waits_for_the_lock(device, clients):
    a, b = two_logged_in(device, clients)
    busy_wait(device, a, 10)
    started = time.monotonic()
    assert b.type("100") == "OK Controller Active"
    assert time.monotonic() - started > 0.5                 # it really waited
    assert a.line() == "OK held"


def test_busy_after_the_timeout(device, clients):
    a, b = two_logged_in(device, clients)
    device.command_mode()
    assert device.type(LOGIN).startswith("OK")
    busy_wait(device, a, 50)
    assert b.type("100").startswith("ERR 1")
    assert device.type("100").startswith("ERR 1")
    assert a.line() == "OK held"
    assert b.type("100") == "OK Controller Active"          # and it was not queued


def test_cli_commands_wait_for_the_lock_too(device, clients):
    a, b = two_logged_in(device, clients)
    b.type("111")
    busy_wait(device, a, 50)
    assert b.type("config set wifi.channel 3").startswith("ERR 1")
    assert a.line() == "OK held"
    assert b.type("config get wifi.channel") == "OK 6"             # the set never ran


def test_an_unfinished_import_holds_nothing(device, clients):
    a, b = two_logged_in(device, clients)
    a.type("111")
    assert a.type("config import").startswith("Paste")
    a.send('{"format": 1,\r\n')
    assert b.type("100") == "OK Controller Active"
    a.send(json.dumps({"wifi": {"channel": 3}})[1:] + "\r\n")
    assert a.type("END") == "OK imported"


def test_disconnecting_while_the_lock_is_held(device, clients):
    a, b = two_logged_in(device, clients)
    busy_wait(device, a, 40)
    b.close()                                               # its logout must wait
    assert a.line() == "OK held"
    assert clients(2324).type("100").startswith("ERR 3")
