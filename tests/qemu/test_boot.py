"""The firmware starts and comes up in its factory state."""
import re


def test_boots_cleanly(device):
    assert "Starting OpenHamRouter Firmware" in device.log

def test_all_tasks_started(device):
    assert "All tasks started" in device.log

def test_factory_access_point(device):
    device.expect(r'FAKE_RADIO ap ssid="OHR100-[0-9A-F]{6}" password="openhamrepeater"',
                  since=0)
    device.expect(r"FAKE_RADIO mode ap=1 station=0", since=0)
    assert "FAKE_RADIO connect" not in device.log


def test_name_matches_everywhere(device):
    name = device.http("GET", "/api/v1/status").json()["ap"]["ssid"]
    assert re.fullmatch(r"OHR100-[0-9A-F]{6}", name)
    device.expect(f'FAKE_RADIO ap ssid="{name}"', since=0)
    device.expect(f"FAKE_RADIO init hostname={name}", since=0)


def test_survives_power_cycles(device):
    for _ in range(3):
        device.restart()
    assert device.http("GET", "/api/v1/status").status == 200
