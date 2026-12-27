"""Settings, driven over the serial console."""
import json

# TODO this whole file will need to change once all interfaces start in command mode

def test_defaults(device):
    assert device.command("get wifi.channel") == "OK 6"
    assert device.command("get wifi.ap_mode") == "OK 3"
    assert device.command("get wifi.ssid") == "OK"


def test_set_get_reset(device):
    assert device.command("set wifi.channel 11") == "OK"
    assert device.command("get wifi.channel") == "OK 11"
    assert device.command("reset wifi.channel") == "OK"
    assert device.command("get wifi.channel") == "OK 6"


def test_text_keeps_spaces_and_symbols(device):
    name = 'My "Home" & <Network>'
    assert device.command(f"set wifi.ssid {name}") == "OK"
    assert device.command("get wifi.ssid") == f"OK {name}"


def test_bad_values_are_refused(device):
    for value in ("99", "0", "six", "1.5", ""):
        assert device.command(f"set wifi.channel {value}").startswith("ERR"), value
    assert device.command("set wifi.password short").startswith("ERR")
    assert device.command("set wifi.nope 1") == "ERR Unknown config name wifi.nope"
    assert device.command("get wifi.channel") == "OK 6"


def test_saved_values_survive_a_restart(device):
    device.command("set wifi.channel 3")
    device.command("set wifi.ap_password kept-password")
    device.restart()
    assert device.command("get wifi.channel") == "OK 3"
    assert device.command("get wifi.ap_password") == "OK kept-password"


def test_export_leaves_out_secrets_unless_asked(device):
    public = json.loads(device.command("export"))
    assert public["format"] == 1
    assert "password" not in public["wifi"] and "ap_password" not in public["wifi"]
    full = json.loads(device.command("export-secrets"))
    assert full["wifi"]["ap_password"] == "openhamrepeater"


def test_import(device):
    document = '{"format":1,\n"wifi":{"channel":2,"ssid":"imported"}}'
    assert device.command(f"import\n{document}\nEND").endswith("OK imported")
    assert device.command("get wifi.channel") == "OK 2"
    assert device.command("get wifi.ssid") == "OK imported"


def test_import_is_all_or_nothing(device):
    document = '{"format":1,"wifi":{"channel":2,"ap_mode":9}}'
    assert "ERR" in device.command(f"import\n{document}\nEND")
    assert device.command("get wifi.channel") == "OK 6"
