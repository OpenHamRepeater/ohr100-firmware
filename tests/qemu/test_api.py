"""The REST API, the static files and the captive portal redirects."""
import re
from pathlib import Path

import pytest

WWW = Path(__file__).parents[2] / "components" / "web" / "www"


def test_status(device):
    status = device.http("GET", "/api/v1/status").json()
    assert status["ap"]["on"] is True
    assert status["network"] == {"connected": False, "ip": ""}
    assert status["uptime_s"] >= 0 and status["version"]


def test_read_config(device):
    everything = device.http("GET", "/api/v1/config").json()
    one = device.http("GET", "/api/v1/config/wifi?cache=no").json()
    assert everything["format"] == one["format"] and everything["wifi"] == one["wifi"]
    assert "auth" not in one
    assert one["wifi"]["channel"] == 6


def test_network_scan(device):
    reply = device.http("GET", "/api/v1/wifi/scan")
    assert reply.status == 200
    assert reply.json() == {"networks": ["neighbour", "test-drop", "test-ok"]}
    device.expect(r"FAKE_RADIO scan", since=0)


def test_export_includes_passwords(device):
    device.configure("wifi", password="very-secret-1", ap_password="very-secret-2")
    for path in ("/api/v1/config", "/api/v1/config/wifi"):
        text = device.http("GET", path).text
        assert "very-secret-1" in text and "very-secret-2" in text


def test_patch_changes_only_what_it_names(device):
    device.configure("wifi", channel=11)
    wifi = device.http("GET", "/api/v1/config/wifi").json()["wifi"]
    assert (wifi["channel"], wifi["ap_mode"]) == (11, 3)
    device.configure("wifi", channel=None)     # back to the default
    assert device.http("GET", "/api/v1/config/wifi").json()["wifi"]["channel"] == 6


@pytest.mark.parametrize("body", [
    "not json",
    '{"wifi":{}}',
    '{"format":2}',
    '{"format":1,"nope":{}}',
    '{"format":1,"wifi":{"nope":1}}',
    '{"format":1,"wifi":{"channel":"6"}}',
    '{"format":1,"wifi":{"channel":2,"ap_mode":9}}',
    b'{"format":1}\x00',
])
def test_bad_patch_changes_nothing(device, body):
    reply = device.http("PATCH", "/api/v1/config", body,
                        {"Content-Type": "application/json"})
    assert reply.status == 400 and reply.json()["error"]
    assert device.http("GET", "/api/v1/config/wifi").json()["wifi"]["channel"] == 6


def test_patch_needs_json_content_type(device):
    reply = device.http("PATCH", "/api/v1/config", '{"format":1,"wifi":{"channel":2}}',
                        {"Content-Type": "text/plain"})
    assert reply.status == 415


def test_oversized_patch(device):
    reply = device.http("PATCH", "/api/v1/config", "x" * 30000,
                        {"Content-Type": "application/json"})
    assert reply.status == 413
    assert device.http("GET", "/api/v1/status").status == 200


def test_unknown_endpoints(device):
    for path in ("/api/v1/nope", "/api/v1/config/nope"):
        reply = device.http("GET", path)
        assert reply.status == 404 and reply.json()["error"], path
    assert device.http("POST", "/api/v1/config", "{}").status == 405


@pytest.mark.parametrize("path, content_type", [
    ("/", "text/html"), ("/portal", "text/html"), ("/wifi", "text/html"),
    ("/settings", "text/html"), ("/style.css", "text/css"), ("/app.js", "text/javascript"),
])
def test_static_files(device, path, content_type):
    reply = device.http("GET", path)
    assert reply.status == 200
    assert reply.headers["Content-Type"].startswith(content_type)
    assert len(reply.body) > 100


def test_served_page_matches_its_source(device):
    """The title survives minifying, so this holds whether or not it is on."""
    title = re.search(r"<title>.*?</title>", (WWW / "index.html").read_text()).group()
    assert title in device.http("GET", "/").text


@pytest.mark.parametrize("path, host", [
    ("/", "captive.apple.com"),
    ("/generate_204", "connectivitycheck.gstatic.com"),
    ("/hotspot-detect.html", "captive.apple.com"),
    ("/no-such-page", "10.0.2.15"),
])
def test_captive_portal_redirect(device, path, host):
    reply = device.http("GET", path, host=host)
    assert reply.status == 302
    assert reply.headers["Location"] == "http://10.0.2.15/portal"


def test_the_api_needs_a_password(device):
    reply = device.http("GET", "/api/v1/status", auth=False)
    assert reply.status == 401
    wrong = {"Authorization": "Basic QURNSU46OTk5OTk5"}     # ADMIN:999999
    for _ in range(5):
        assert device.http("GET", "/api/v1/status", headers=wrong).status == 401
    assert device.http("GET", "/api/v1/status").status == 429
