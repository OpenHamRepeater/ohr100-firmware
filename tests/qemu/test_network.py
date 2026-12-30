"""
Joining networks and falling back to the access point, with the simulated radio.

Failed connections take the firmware's real 20 s timeout. The 30 minute limit of
ap_mode 2 is covered by the unit tests, which have a simulated clock.
"""
import time

ON = r"Access point on"
OFF = r"Access point off"


def status(device):
    return device.http("GET", "/api/v1/status").json()


def test_portal_dns_answers_any_name(device):
    for name in ("captive.apple.com", "example.org"):
        assert device.dns_lookup(name) == "10.0.2.15"


def test_joining_a_network(device):
    mark = device.mark()
    device.configure("wifi", ssid="test-ok", password="password123")
    device.expect(OFF, 10, mark)
    device.expect(r'FAKE_RADIO connect ssid="test-ok" password="password123"', 10, mark)
    device.expect(r'Connected to "test-ok"', 10, mark)
    assert status(device)["ap"]["on"] is False
    assert status(device)["network"] == {"connected": True, "ip": "192.168.1.50"}
    assert device.dns_lookup("example.org") is None


def test_joined_network_is_rejoined_after_restart(device):
    device.configure("wifi", ssid="test-ok")
    device.expect(r'Connected to "test-ok"', 10)
    mark = device.mark()
    device.restart()
    device.expect(r'Connected to "test-ok"', 10, mark)


def test_access_point_returns_when_joining_fails(device):
    mark = device.mark()
    device.configure("wifi", ssid="nowhere")
    device.expect(OFF, 10, mark)
    started = time.monotonic()
    device.expect(r'Could not connect to "nowhere"', 30)
    device.expect(ON, 5)
    assert 15 < time.monotonic() - started < 30
    assert status(device)["network"]["connected"] is False
    assert device.dns_lookup("example.org") == "10.0.2.15"


def test_access_point_returns_when_the_link_is_lost(device):
    mark = device.mark()
    device.configure("wifi", ssid="test-drop")
    device.expect(r'Connected to "test-drop"', 10, mark)
    device.expect(r'Could not connect to "test-drop"', 40)
    device.expect(ON, 5)


def test_forgetting_the_network(device):
    device.configure("wifi", ssid="test-ok")
    device.expect(r'Connected to "test-ok"', 10)
    device.configure("wifi", ssid="")
    device.expect(ON, 10)
    assert status(device)["network"]["connected"] is False


def test_ap_mode_always_does_not_join(device):
    mark = device.mark()
    device.configure("wifi", ap_mode=1, ssid="test-ok")
    time.sleep(6)
    assert "FAKE_RADIO connect" not in device.log[mark:]
    assert status(device)["ap"]["on"] is True


def test_ap_mode_never(device):
    device.command("config set wifi.ap_mode 0")
    device.expect(OFF, 10)
    assert device.dns_lookup("example.org") is None


def test_new_access_point_password_is_applied(device):
    device.configure("wifi", ap_password="another-password")
    device.expect(r'FAKE_RADIO ap ssid="OHR100-\w+" password="another-password"', 10)
