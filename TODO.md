
## Misc

- when CLI is added, deny setting/updating any usernames to strings that are not compatible with the command mode input
- add a test which validates that backspace works in command mode and in CLI mode
- fix auth timeouts not working
- add serial/uart settings for things like baudrate, flow control, etc.
- investigate if the refresh() in auth is needed. It seems like an expensive function to need to constantly do. And since we can control all the interacting with the data, we can only reload/refresh when needed instead of in every function

## Networking

- add settings for static IP, mask, gateway, and DNS server
- add setting for NTP server
- add support for ethernet
  - ideally it could be connected to both wifi and ethernet at the same time
  - to begin with, it will connect to ethernet first and fall back to wifi if ethernet is not connected
- add command mode command to read out IP address
  - this gets complicated with dual connection, but maybe just pick one of the IPs
- at some point it should support IPv6, but that can be in a much later version
