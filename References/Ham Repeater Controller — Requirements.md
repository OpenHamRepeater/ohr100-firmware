# Ham Repeater Controller — Requirements

Draft v0.1 · December 14, 2026 · US (FCC Part 97), analog FM

## Summary

Build a **two-tier controller**: a small real-time core (microcontroller) that owns transmit keying, ID, timers and audio routing, plus an optional Linux module for the web interface and internet linking. The repeater must stay legal and on the air if the Linux side crashes or the network drops.

The baseline is three radio ports (repeater, link, spare or remote base), which matches the established [Arcom RC210](https://www.arcomcontrollers.com/index.php/rc210/rc210-board).

Regulatory items below come from the rules. Priorities and numeric targets are proposed design choices unless a source is named.

## Regulatory requirements

Source: [47 CFR Part 97](https://www.ecfr.gov/current/title-47/chapter-I/subchapter-D/part-97).

| Rule | What it says | What it means for the design |
| --- | --- | --- |
| §97.119 ID | Call sign at the end of each communication and at least every 10 minutes during it. Automatic CW ID at 20 WPM or less; voice ID in English. | ID timers that cannot be disabled by accident. Cap CW speed at 20 WPM. Default interval under 10 minutes. |
| §97.205 Repeaters | Automatic control is allowed. Only on 10 m and shorter bands, with some segments excluded. Access may be limited. Functions users trigger on the input are not remote control. | Restricted-access modes are fine. DTMF user features are fine. |
| §97.105, §97.109 Control | The control operator ensures proper operation. Automatic control must stop if the FCC says so. | A reliable way to shut the transmitter off, locally and remotely. |
| §97.213 Telecommand | Control link is wireline (including internet) or an auxiliary station. Transmission limited to 3 minutes if the control link fails. No unauthorized transmissions. License copy and contact label posted at the site. | Fail-safe link supervision, authentication, hardware time-out. |
| §97.201 Auxiliary | RF control and link stations only on 2 m and shorter, excluding some segments. | Note this in link port setup. |
| §97.113 Prohibited | No music, no messages encoded to hide meaning, no broadcasting. US government weather may be retransmitted only occasionally. | No musical tones. No encrypted over-air control. NOAA rebroadcast must not be routine. |
| §97.115(c) Third party | No third-party traffic under automatic control, except data. | Think carefully before adding autopatch or similar features. Leave it out of version 1. |

Also plan for frequency coordination. In North Carolina and neighboring southeastern states that is [SERA](https://www.qsl.net/k/kd4ozi/DEC/FREQUENCY%20CAB.htm), and coordination can require CTCSS.

If you sell boards or kits rather than building a few for yourself, check FCC Part 15 obligations for digital devices.

## Functional requirements

M = must, S = should, C = could.

### Repeat and access

| ID | Requirement | Pri |
| --- | --- | --- |
| F-01 | Per-port access mode: COS, CTCSS, COS and CTCSS, COS or CTCSS | M |
| F-02 | Programmable hang time, courtesy tone delay and anti-kerchunk timer | M |
| F-03 | Time-out timer (default 180 s), reset after the courtesy tone, with announcement | M |
| F-04 | Squelch tail elimination using audio delay | S |
| F-05 | DTMF muting, selectable per port | M |
| F-06 | CTCSS encode control, including drop before PTT release | S |
| F-07 | DCS decode and encode | C |

### Identification and announcements

| ID | Requirement | Pri |
| --- | --- | --- |
| F-10 | CW ID generator with adjustable tone, level and speed | M |
| F-11 | Initial, pending and in-progress ID logic; polite ID that avoids talking over users | M |
| F-12 | Recorded voice IDs and messages, with rotation | S |
| F-13 | Custom courtesy tones per port, so users can tell which source they hear | S |
| F-14 | Time, tail messages and scheduled net announcements | S |

### Control and programming

| ID | Requirement | Pri |
| --- | --- | --- |
| F-20 | DTMF decoder on every port with protected command prefixes | M |
| F-21 | Transmitter disable and enable by control operator, state kept through power loss | M |
| F-22 | Macros and a day-of-week scheduler | S |
| F-23 | Web interface and USB console; configuration export and import | S |
| F-24 | Field firmware update with rollback | S |

### Linking and site monitoring

| ID | Requirement | Pri |
| --- | --- | --- |
| F-30 | Any-to-any port routing with monitor mix or mute | M |
| F-31 | AllStarLink or EchoLink through the Linux module | S |
| F-32 | Remote base frequency, offset and tone control over serial | C |
| F-33 | Measure supply voltage, temperature, forward and reflected power, with alarms | S |
| F-34 | Alarm inputs (door, AC fail) and switched outputs (fan, amplifier) | S |
| F-35 | Time-stamped event log and real-time clock with network sync | S |

### Safety and security

| ID | Requirement | Pri |
| --- | --- | --- |
| F-40 | PTT released during reset, boot, update and crash | M |
| F-41 | Independent hardware watchdog and maximum key-down limit | M |
| F-42 | Physical transmit-disable switch and status LEDs for COS, tone, PTT and DTMF | M |
| F-43 | No default passwords; encrypted network management, preferably over VPN | M |
| F-44 | Lockout after repeated bad DTMF codes; codes easy to change, since anyone can hear them | S |

## Electrical requirements

### Radio port signals

| Signal | Direction | Proposed requirement |
| --- | --- | --- |
| Receive audio | In | AC coupled, over 10 kΩ, software gain for about 20 mVrms to 3 Vpp, flat or de-emphasized source |
| Transmit audio | Out | AC coupled, adjustable from millivolts to 5 Vpp, about 600 Ω source |
| COS | In | 0 to 15 V tolerant, selectable polarity, switchable pull-up, over 10 kΩ |
| CTCSS detect | In | Same as COS |
| PTT | Out | Open drain, active low, at least 40 V and 200 mA, off by default |
| CTCSS encode control | Out | Open drain |
| Ground | — | Common audio and logic return |

For reference, the [RC210 hardware manual](https://www.arcomcontrollers.com/documents/rc210/rc2104_1hardware.pdf) accepts logic high of 5 to 15 V or a low near ground, with selectable polarity. Consider copying its DB9 pinout so existing cables work (check the manual for the full pinout). Also treat 3.3 V logic as a valid high; many newer interfaces use it.

Radios differ a lot. A Motorola MaxTrac, for example, needs about 50 mV per kHz of deviation at the mic input and has [DC voltage on that pin](https://www.qsl.net/kb8qeu/GM300/MaxTrac_Repeater_Interfacing_101.html). Wide gain range and blocking capacitors are essential.

### Audio performance

| Item | Proposed target |
| --- | --- |
| Sampling | 24 kHz or higher, 16 bits or more |
| Voice path | 300 to 3000 Hz, within ±1 dB |
| Flat path for links | About 20 Hz to 5 kHz |
| Emphasis | Switchable 6 dB per octave de-emphasis and pre-emphasis per port |
| CTCSS | 67.0 to 254.1 Hz; high-pass filter to remove received tone |
| Distortion and noise | Under 1% THD, over 60 dB signal to noise |
| Latency | Under 10 ms, not counting the adjustable 0 to 200 ms squelch tail delay |
| Setup aids | Level meters, test tones, per-port calibration stored in memory |

### Power, protection and environment

| Item | Proposed target |
| --- | --- |
| Supply | 13.8 V nominal; works from 10 to 16 V for battery backup |
| Protection | Fuse, reverse polarity, surge clamping on power input |
| Consumption | Core under 2 W so it runs long on battery |
| ESD | Every external pin, design goal ±8 kV contact (IEC 61000-4-2) |
| RF immunity | Metal enclosure, filtering at every connector, solid ground plane |
| Isolation | Optional audio transformers and optocouplers per port |
| Temperature | −20 to +60 °C for unheated sites |
| Clock backup | Replaceable cell or supercapacitor |

Antenna-line lightning protection and RF exposure evaluation belong to the site design, not this board.

## Suggested architecture

- **Core:** microcontroller such as an STM32H7 or RP2350, audio codecs, and hardware PTT watchdog. It handles everything marked M.
- **Linux module (optional):** Raspberry Pi Compute Module class board for web, logging and internet linking, talking to the core over USB or serial.
- **AllStarLink note:** a September 2026 forum answer says [only CM108, CM109 and CM119 audio chips work](https://community.allstarlink.org/t/sound-card-wm8960-and-cos-ptt-via-gpio-rpi/24998). Put one on the Linux side if you want that support.
- **Alternative:** a Linux-only design running [SvxLink](https://github.com/sm0svx/svxlink/wiki/Hardware) is much faster to build, but depends on the operating system for basic repeater functions.

## Build phases and acceptance tests

1. **One-port core:** COS, CTCSS, PTT, CW ID, timers, DTMF disable.
2. **Full controller:** three ports, audio delay, voice messages, web setup, telemetry.
3. **Linking:** internet module and remote base.

Before putting it on a hill, verify:

- ID goes out on schedule over a long continuous conversation and after it ends.
- Pulling power, resetting or crashing either processor never leaves PTT stuck.
- The time-out timer works with COS stuck active.
- Disable command survives a power cycle.
- No false keying or DTMF decodes with a full-power transmitter next to the board.
- A week-long soak test across the temperature range.

## Open questions

- Is this for your own repeater, a club, or a product or kit?
- Which repeater or radios will it connect to first?
- Do you need to coexist with digital modes such as Fusion, DMR or D-STAR? This draft covers analog FM only.
- Does the site have internet and backup power?
