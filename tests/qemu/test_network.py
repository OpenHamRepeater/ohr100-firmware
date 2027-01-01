"""
Joining networks and falling back to the access point, with the simulated radio.

Failed connections take the firmware's real 20 s timeout. The 30 minute limit of
ap_mode 2 is covered by the unit tests, which have a simulated clock.
"""
import json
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


STATIC = {"ip": "192.168.1.77", "netmask": 24,
          "gateway": "192.168.1.1", "dns": "192.168.1.2"}


def test_static_address_replaces_dhcp(device):
    device.configure("wifi", ssid="test-ok", **STATIC)
    device.expect(r"FAKE_RADIO static ip=192.168.1.77 prefix=24 "
                  r"gateway=192.168.1.1 dns=192.168.1.2", 10)
    device.expect(r'Connected to "test-ok", address 192.168.1.77', 10)
    output = device.command("network status")
    assert "IP address: 192.168.1.77/24" in output
    status = json.loads(device.command("network status --json"))
    assert (status["ip"], status["netmask"]) == ("192.168.1.77", 24)
    assert "DNS server: 192.168.1.2" in output

    mark = device.mark()
    device.configure("wifi", ip="")
    device.expect(r"FAKE_RADIO dhcp", 10, mark)
    device.expect(r'Connected to "test-ok", address 192.168.1.50', 10, mark)
    assert "IP address: 192.168.1.50/24" in device.command("network status")   # not /0


def test_bad_addresses_are_refused(device):
    for command in ("config set wifi.ip 300.1.1.1", "config set wifi.netmask 33",
                    "config set wifi.netmask 255.255.255.0", "config set wifi.ip 192.168.1.010",
                    "wifi set gateway nonsense", "config set time.ntp_server bad_name"):
        assert device.command(command).startswith("ERR"), command


def test_time_status_before_any_sync(device):
    assert device.command("config set time.ntp_server 192.0.2.10") == "OK"
    assert "NTP server: 192.0.2.10" in device.command("network status")
    assert "Last NTP sync: never" in device.command("time status")


def test_addresses_survive_export_import_and_restart(device):
    device.configure("wifi", **STATIC)
    wifi = device.http("GET", "/api/v1/config/wifi").json()["wifi"]
    assert {key: wifi[key] for key in STATIC} == STATIC
    device.restart()
    assert device.command("config get wifi.gateway") == "OK 192.168.1.1"
    assert device.command("wifi reset ip") == "OK"
    assert device.http("GET", "/api/v1/config/wifi").json()["wifi"]["ip"] == ""
