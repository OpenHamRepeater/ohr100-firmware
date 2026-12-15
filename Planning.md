# Basic info

This is an effort to create a modern, low-cost repeater controller for amateur radio FM repeaters.
It uses a commonly available ESP32-S3 (ESP32-S3-WROOM1 N16R8) chip and seeks to provide normal repeater features and exciting new functionality.

## Available Tools

These are the tools I have available to use during the development of this repeater

- Rigol DHO804 digital oscilliscope (available on the network)
- Digital multimeter

## Software Development

Before working on the PCB, use breadboards and breakout boards for the components which will be used to get the software working first.

### Phase 0

- setup repo
- Steal a bunch of this from ESPHome
  - its license is MIT and GPL, so it is compatible with a license notice
  - can we just use ESPHome as the base? do we need to reinvent the wheel?
- create build environment/tooling
  - ESPHome has a lot of good foundation, so it might be a good starting point
- A/B firmware slots
- OTA updates

### Phase 1

- serve a basic webpage at the same time
- button on webpage to toggle LED on and off

### Phase 2

- do init of audio codec chip (AK4619VN)
- parrot audio from inputs to outputs
  - just to show the full audio flow works and the ESP32-S3 is powerful enough to deal with the full 4x4 audio
- maybe also implement adjusting input/output gain

### Phase 3

- detect CTCSS tone on the inputs
- detect DTMF

### Phase 4

- mount SD card
- play WAV file from SD card
- record input audio to SD card

### Phase 5

- start beginning of main flow / state machine controlling
- create persistent configuration storage system
  - which input is connected to which output(s)
  - timers for kerchunk prevent, courtesy tone, hangtime, ID interval, etc.
  - callsign for CW ID
  - audio file path for each use case
  - custom macro storage
  - create a backup of the config on the SD card
    - create a command which loads the config from the SD card file
- serial (UART for now, maybe RS232 for final) interface
  - should mimic DTMF commands but can have extended command set
  - maybe a command that switches the serial to a TUI interface
  - MUST have a way to dump the configuration and to load a configuration file
    - the webUI should also provide a way to dump and load the config
  - allow config of WiFi AP or network

### Stretch Goals

- generate synth voice on device
  - alternative is to make a voice pack that is put on the SD card and is used for dynamic things like datetime
- temperature and humidity sensor
- real time clock with battery backup
- APRS callsign detection
  - if someone accidentally transmits APRS to the repeater, we can automatically see who and ask them to check their radio settings so it doesn't continue to happen.
- MQTT status output
  - and maybe control?
- multiple levels of auth
  - multiple user "accounts"/IDs
    - admin can do everything
    - other users get entitlements to macros which can be aliases for commands or who complex macros
    - a "nobody" user which is the default/unauth state; general public
  - examples
    - owner can do everything
    - admin can adjust most stuff
    - net control can adjust some timings or turn of CTCSS
- software squelch/COS
- stream audio to network
  - maybe webRTC
    - this would also allow two way audio
  - maybe sendspin, but that is probably out of scope

## Hardware Development

TODO:

- create a PCB to connect all the needed parts
- decide on pinout of port connections (DB9? RJ45?)
- decide on number/type of available GPIO ports (direct ESP32 GPIO? or use GPIO expander?)
- properly protect components from external interference
  - ESD protection
  - EMF interference protections
  - reverse polarity protection on power pins
- visual IO
  - power LED
  - LEDs showing port mapping?
  - LEDs for each port
    - RX (COS/COR/squelch)
    - TX
    - CTCSS/PL
  - 80 char display or small OLED display?
    - callsign
    - repeat mode (COS,CTCSS,COS+CTCSS,COS/CTCSS)
    - port mapping
    - IP address or AP SSID
  - buttons to allow physical control of basics?
    - port mapping
    - per-port input gain
    - per-port output volume control
    - TX inhibit
    - on-demand ID (CW or voice)
