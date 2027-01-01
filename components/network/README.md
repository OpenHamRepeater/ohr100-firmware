# network

Joins a Wi-Fi network, with a fallback access point and captive portal.

The access point is `OHR100-` plus the last 3 bytes of its MAC address, at
`192.168.4.1`. Its default password is `openhamrepeater`.

| Setting | Meaning | Default |
|---|---|---|
| `wifi.ssid` | network to join; empty for none | empty |
| `wifi.password` | its password; empty for an open network | empty |
| `wifi.ap_password` | access point password | `openhamrepeater` |
| `wifi.ap_mode` | 0 never, 1 always (never joins), 2 when not connected for 30 min, 3 when not connected | 3 |
| `wifi.ip` | static address of the station; empty for DHCP | empty |
| `wifi.netmask` | static netmask as a prefix length, 1 to 32; 0 if not set | 0 |
| `wifi.gateway` | static gateway | empty |
| `wifi.dns` | static DNS server | empty |

The station uses the static settings instead of DHCP when all four are set.
Changing them reconnects. They do not affect the access point, which is on
channel `kApChannel` (6) and follows the joined network when both are on.

Addresses are IPv4 and stored as `esp_ip4_addr_t`. NTP is set up in
[timekeeping](../timekeeping/README.md).

`network status` shows the connection mode, address, DNS server and NTP server,
and takes `--json`. The address is shown with the netmask length in use, as
`192.168.1.50/24`; JSON has it separately as `netmask`.

A connection attempt has 20 s. After a failure the access point comes on and the
network is retried every 30 s, or every 5 min while someone is using the access
point. In mode 2, a restart or a newly lost connection starts a new 30 minutes.

## Layout

- `policy.cpp`: when to connect and when to run the access point. No ESP-IDF
  dependencies; see `host_test/test_policy.cpp` to run its tests on a PC.
- `radio_wifi.cpp`: the Wi-Fi driver calls.
- `manager.cpp`: the task connecting the two.
- `captive_dns.cpp`, `dns_reply.cpp`: point every name at the access point.

## Ethernet (not implemented)

Add its driver beside `radio_wifi.cpp`; the web server already listens on every
interface. To decide then: whether an Ethernet connection counts as "connected"
for the access point modes.

## Simulated radio

`CONFIG_NET_FAKE_RADIO` swaps `radio_wifi.cpp` for `radio_fake.cpp`, so the rest
of this component can run in QEMU. The test build turns it on.
