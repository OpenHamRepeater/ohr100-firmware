"""Saved users: exported without passwords, replaced by import."""
import json

import pytest


def users(*extra, admin_password="2468"):
    """An import document for auth.users."""
    everyone = [
        {"id": 0, "name": "nobody", "password": "", "commands": []},
        {"id": 1, "name": "admin", "password": admin_password, "commands": [0]},
        *extra,
    ]
    return {"format": 1, "auth": {"users": everyone}}


def exported_users(device):
    return json.loads(device.command("config export"))["auth"]["users"]


def test_export_redacts_passwords(device):
    admin = exported_users(device)[1]
    assert admin == {"id": 1, "name": "ADMIN", "password": "000000", "commands": [0]}


def test_import_replaces_users_and_they_survive_a_restart(device):
    operator = {"id": 7, "name": "op", "password": "1357", "commands": [300]}
    document = json.dumps(users(operator))
    assert device.command(f"config import\n{document}\nEND").endswith("OK imported")
    device.restart()
    device.admin_password = "2468"
    assert [u["name"] for u in exported_users(device)] == ["NOBODY", "ADMIN", "OP"]
    assert exported_users(device)[2] == {**operator, "name": "OP", "password": "000000"}
    assert "1357" not in device.command("config export")


def test_redacted_export_is_refused_and_changes_nothing(device):
    document = json.loads(device.command("config export"))
    document["wifi"]["ap_mode"] = 2
    reply = device.http("PATCH", "/api/v1/config", document)
    assert reply.status == 400 and "redacted" in reply.json()["error"]
    assert device.command("config get wifi.ap_mode") == "OK 3"


def test_large_user_list_imports_both_ways(device):
    commands = list(range(100, 1000))
    everyone = [{"id": i, "name": f"user{i}", "password": "1357",
                 "commands": commands if i == 2 else [100]} for i in range(2, 30)]
    reply = device.http("PATCH", "/api/v1/config", users(*everyone))
    assert reply.status == 204, reply.text
    device.admin_password = "2468"
    # An export with real passwords filled in must still be importable.
    document = json.loads(device.command("config export"))
    for user in document["auth"]["users"][1:]:
        user["password"] = "1357"
    reply = device.http("PATCH", "/api/v1/config", document)
    assert reply.status == 204, reply.text
    one_user_per_line = json.dumps(users(*everyone)).replace("}, {", "},\n{")
    assert len(one_user_per_line) > 4096
    assert device.command(f"config import\n{one_user_per_line}\nEND").endswith("OK imported")


@pytest.mark.parametrize("document", [
    users({"id": 2, "name": "a b", "password": "", "commands": []}),
    users(admin_password="000000"),
    users(admin_password=""),
    users({"id": 1, "name": "again", "password": "", "commands": []}),
    users({"id": 2, "name": "x", "password": "", "commands": [1.5]}),
    users({"id": 2, "name": "x", "password": "", "commands": [], "extra": 1}),
    users({"id": 2, "name": "x", "commands": []}),
    {"format": 1, "auth": {"users": []}},
    {"format": 1, "auth": {"users": {}}},
])
def test_bad_imports_are_refused(device, document):
    reply = device.http("PATCH", "/api/v1/config", document)
    assert reply.status == 400, reply.text
    assert [u["id"] for u in exported_users(device)] == [0, 1]


def test_users_cannot_be_read_or_changed_as_settings(device):
    for command in ("config get auth.users", "config set auth.users x", "config reset auth.users"):
        assert not device.command(command).startswith("OK")
    doc = json.dumps({"format": 1, "auth": {"users": None}})
    assert device.http("PATCH", "/api/v1/config", doc).status != 200


def test_idle_timeouts_are_settings(device):
    exported = json.loads(device.command("config export"))["auth"]
    del exported["users"]
    assert exported == {f"timeout.{port}": 30 for port in range(1, 10)}
    assert not device.command("config set auth.timeout.4 65536").startswith("OK")
    assert device.command("config set auth.timeout.4 60") == "OK"
    device.restart()
    assert device.command("config get auth.timeout.4") == "OK 60"
    assert device.command("config get auth.timeout.5") == "OK 30"
