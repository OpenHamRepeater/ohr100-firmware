
## Misc

- add a test which validates that backspace works in command mode and in CLI mode
- fix auth timeouts not working
  - I logged in to admin, ran a 100 healthcheck, waited several minutes and then was able to run 100 healthcheck again (only admin has 100 permissions, so if the login timeout worked, the login session would be invalid and it should have used nobody which does not have permission).
- add serial/uart settings for things like baudrate, flow control, etc.
- investigate if the refresh() in auth is needed. It seems like an expensive function to need to constantly do. And since we can control all the interacting with the data, we can only reload/refresh when needed instead of in every function

## CLI commands

pretty much any of the informational commands should default to outputting data as a table or a newline separated list of Key: Value pairs. It should also have a way to output the same data as JSON by adding `--json` at the end of the command.

The error message for an unknown command should include information pointing the user to use the "help" command

### Logging/debugging

- debug save-coredump <filepath>
  - save a copy of the coredump partition to storage (SD card) as a binary blob at the provided file path
- debug log-to-disk [filepath]
  - begin appending logs to the filepath. Does not survive a reboot. An empty file path turns of logging to disk
- debug log-to-udp [ip_or_hostname] [port]
  - begin sending log lines as UDP packets to the specified IP/hostname and port. Omitting the IP and/or port disables logging to UDP

### Network related

- wifi status
  - Mode (AP or Station)
  - RSSI
  - Connected Station SSID
  - TODO once this setting is added/implemented
    - Configured wifi TX power level
- wifi set ap_password
- wifi set ssid
- wifi set password
- wifi set power
- `network status`
  - connection mode (ethernet or wifi)
  - IP address
  - DNS server
  - NTP server
- `time status`
  - current time
  - last NTP sync


## Time

- functionality to set a schedule on which to run a macro
  - needs to have enough flexibility for scheduling at a time every day, on specific days, on the Nth wednesday of the month
  - cron syntax could handle all this complexity, but might be hard to parse and hard user experience
- optional sync to a configured NTP server
- will need a battery backed RTC chip/module
  - preferably something with a rechargeable battery so it hopefully never needs to be replaced
- should have option for clock readouts (e.g. `the time is now 8 P M`)

## Networking

- remove wifi.channel config setting and just make it a compile time constant
- add settings for static IP, mask, gateway, and DNS server
- add setting for NTP server
- add support for ethernet
  - ideally it could be connected to both wifi and ethernet at the same time
  - to begin with, it will connect to ethernet first and fall back to wifi if ethernet is not connected
- add command mode command to read out IP address
  - this gets complicated with dual connection, but maybe just pick one of the IPs
- at some point it should support IPv6, but that can be in a much later version

### Create network configuration webUI page

- should have a general configuration settings section at the top
  - IP address, mask, and gateway
  - DNS server
  - NTP server
  - Connection Priority: ethernet or wifi
  - 
- Underneath, two side by side 
