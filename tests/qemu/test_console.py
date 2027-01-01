"""The serial console: command mode first, CLI mode on request."""
import time


def test_starts_in_command_mode(device):
    assert device.type("100").startswith("ERR 3")          # not logged in
    assert device.type("config export").startswith("ERR 4")       # not a CLI yet
    assert device.type("101 01 999999").startswith("ERR 3")
    assert device.type("101 01 123456") == "OK Logged in as 01"
    assert device.type("1 0 0") == "OK Controller Active"
    assert device.type("998").startswith("ERR 2")
    assert device.type("102") == "OK Logged out"
    assert device.type("100").startswith("ERR 3")


def test_cli_mode_and_back(device):
    assert device.type("111").startswith("ERR 3")
    device.type("101 01 123456")
    assert device.type("111").startswith("OK CLI mode")
    assert device.type("config get wifi.ap_mode") == "OK 3"
    assert device.type("exit") == "OK command mode"
    assert device.type("100") == "OK Controller Active"    # still logged in


def test_users_made_by_command_survive_a_restart(device):
    device.type("101 01 123456")
    assert device.type("103 07 7980").startswith("OK")     # user 07, "OP"
    assert device.type("105 07 7777").startswith("OK")
    assert device.type("106 07 100").startswith("OK")
    assert device.type("108 006").startswith("OK")         # 60 s on this port

    device.restart()
    assert device.type("101 07 7777") == "OK Logged in as 07"
    assert device.type("100") == "OK Controller Active"
    assert device.type("111").startswith("ERR 3")
    assert device.type("109").startswith("ERR 3")
    device.type("101 01 123456")
    assert device.type("109") == "OK 6"


def test_whoami_and_comments(device):
    assert device.type("101 01 123456 ; log in") == "OK Logged in as 01"
    assert device.type("110 ; who am I") == "OK 01 ADMIN"
    assert device.type("111").startswith("OK CLI mode")
    assert device.type("config get wifi.ap_mode ; the AP's") == "OK 3"


def test_active_cli_user_stays_logged_in(device):
    assert device.type("101 01 123456").startswith("OK")
    assert device.type("108 001").startswith("OK")          # 10 s, to be quick
    assert device.type("111").startswith("OK CLI mode")
    # Well past the timeout in total, typing only what needs no permission.
    for line in ("help", "no such command", "help", "help"):
        time.sleep(4)
        mark = device.mark()
        device._send(f"{line}\n")
        device.expect(r"config export|Unknown command", 5, mark)
    assert device.type("config get wifi.ap_mode") == "OK 3"

    time.sleep(11)                                          # really idle
    assert device.type("config get wifi.ap_mode").startswith("ERR 3")


def test_arrow_keys_are_ignored(device):
    assert device.type("\x1b[A101 01 \x1b[D123456\x1bOB") == "OK Logged in as 01"


def test_prompt_shows_the_mode(device):
    mark = device.mark()
    device._send("\n")
    device.expect(r"> ", 5, mark)
    device.type("101 01 123456")
    device.type("111")
    mark = device.mark()
    device._send("\n")
    device.expect(r"# ", 5, mark)


def test_idle_timeout_is_announced(device):
    assert device.type("101 01 123456").startswith("OK")
    assert device.type("108 001").startswith("OK")          # 10 s
    device.expect(r"Logged out: idle timeout\n> ", 15)      # without typing anything
    assert device.type("100").startswith("ERR 3")
