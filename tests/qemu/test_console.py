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


def test_backspace_in_command_and_cli_mode(device):
    # BS and DEL, whichever the terminal sends.
    assert device.type("101 01 1239\b456") == "OK Logged in as 01"
    assert device.type("1009\x7f") == "OK Controller Active"
    assert device.type("\b\x7f100") == "OK Controller Active"      # empty line
    assert device.type("111").startswith("OK CLI mode")
    for key in ("\b", "\x7f"):
        assert device.type(f"config get wifi.ap_modx{key}e") == "OK 3"
    assert device.type("exix\b\x7fit") == "OK command mode"

    # The screen is rubbed out too.
    mark = device.mark()
    device._send("ab\x7f")
    device.expect(r"ab\x08 \x08", 5, mark)


def test_serial_settings(device):
    assert device.command("config get uart.baud") == "OK 115200"
    assert device.command("config get uart.flow_control") == "OK none"
    for bad in ("baud 300", "data_bits 6", "parity mark", "stop_bits 3",
                "flow_control rtscts",      # this build has no RTS or CTS pin
                "flow_control dtr"):
        assert device.command(f"config set uart.{bad}").startswith("ERR 4"), bad

    # QEMU's UART carries bytes whatever the settings, so the console keeps
    # working; the log shows what the hardware was given.
    for setting, result in (("baud 9600", r"96\d\d baud, 8N1, flow control none"),
                            ("data_bits 7", r"7N1"),
                            ("parity even", r"7E1"),
                            ("stop_bits 2", r"7E2"),
                            ("flow_control xonxoff", r"flow control xonxoff")):
        mark = device.mark()
        device.command(f"config set uart.{setting}")
        device.expect(rf"Console: .*{result}", 5, mark)

    device.restart()
    device.expect(r"Console: 96\d\d baud, 7E2, flow control xonxoff", 5, since=0)
