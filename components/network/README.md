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
| `wifi.channel` | access point channel (follows the joined network when both are on) | 6 |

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
