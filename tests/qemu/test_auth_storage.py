"""The saved users must be out of reach of the config commands."""
import json


def test_users_are_not_exported(device):
    assert "users" not in json.loads(device.command("export"))["auth"]


def test_users_cannot_be_read_or_changed_as_settings(device):
    for command in ("get auth.users", "set auth.users x", "reset auth.users"):
        assert not device.command(command).startswith("OK")
    doc = json.dumps({"format": 1, "auth": {"users": None}})
    assert device.http("PATCH", "/api/v1/config", doc).status != 200


def test_idle_timeouts_are_settings(device):
    exported = json.loads(device.command("export"))["auth"]
    assert exported == {f"timeout.{port}": 30 for port in range(1, 10)}
    assert not device.command("set auth.timeout.4 65536").startswith("OK")
    assert device.command("set auth.timeout.4 60") == "OK"
    device.restart()
    assert device.command("get auth.timeout.4") == "OK 60"
    assert device.command("get auth.timeout.5") == "OK 30"
