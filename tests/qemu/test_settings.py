"""Settings, driven over the serial console."""
import json

# TODO this whole file will need to change once all interfaces start in command mode

def test_defaults(device):
    assert device.command("config get wifi.channel") == "OK 6"
    assert device.command("config get wifi.ap_mode") == "OK 3"
    assert device.command("config get wifi.ssid") == "OK"


def test_set_get_reset(device):
    assert device.command("config set wifi.channel 11") == "OK"
    assert device.command("config get wifi.channel") == "OK 11"
    assert device.command("config reset wifi.channel") == "OK"
    assert device.command("config get wifi.channel") == "OK 6"


def test_text_keeps_spaces_and_symbols(device):
    name = 'My "Home" & <Network>'
    assert device.command(f"config set wifi.ssid {name}") == "OK"
    assert device.command("config get wifi.ssid") == f"OK {name}"


def test_bad_values_are_refused(device):
    for value in ("99", "0", "six", "1.5", ""):
        assert device.command(f"config set wifi.channel {value}").startswith("ERR"), value
    assert device.command("config set wifi.password short").startswith("ERR")
    assert device.command("config set wifi.nope 1") == "ERR 4 Unknown config name wifi.nope"
    assert device.command("config get wifi.channel") == "OK 6"


def test_saved_values_survive_a_restart(device):
    device.command("config set wifi.channel 3")
    device.command("config set wifi.ap_password kept-password")
    device.restart()
    assert device.command("config get wifi.channel") == "OK 3"
    assert device.command("config get wifi.ap_password") == "OK kept-password"


def test_export_includes_passwords(device):
    full = json.loads(device.command("config export"))
    assert full["format"] == 1
    assert full["wifi"]["password"] == ""
    assert full["wifi"]["ap_password"] == "openhamrepeater"


def test_import(device):
    document = '{"format":1,\n"wifi":{"channel":2,"ssid":"imported"}}'
    assert device.command(f"config import\n{document}\nEND").endswith("OK imported")
    assert device.command("config get wifi.channel") == "OK 2"
    assert device.command("config get wifi.ssid") == "OK imported"


def test_import_is_all_or_nothing(device):
    document = '{"format":1,"wifi":{"channel":2,"ap_mode":9}}'
    assert "ERR" in device.command(f"config import\n{document}\nEND")
    assert device.command("config get wifi.channel") == "OK 6"
