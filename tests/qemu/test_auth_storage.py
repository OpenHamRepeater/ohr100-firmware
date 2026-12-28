"""The saved users must be out of reach of the config commands."""
import json


def test_users_are_not_exported(device):
    assert "auth" not in json.loads(device.command("export"))


def test_users_cannot_be_read_or_changed_as_settings(device):
    for command in ("get auth.users", "set auth.users x", "reset auth.users"):
        assert not device.command(command).startswith("OK")
    doc = json.dumps({"format": 1, "auth": {"users": None}})
    assert device.http("PATCH", "/api/v1/config", doc).status != 200
