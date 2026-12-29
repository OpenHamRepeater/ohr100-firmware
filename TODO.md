
## Misc

- add an auth command which returns the currently logged in user's ID and name
  - use 110 for this "whoami" command
  - move the "Switch text interface to CLI mode" to 111
- add comment support to text-based interfaces. ignore anything on a line after (and including) `;`
- swap order of command and user in auth kGrantCommand and kRevokeCommand
- store/export/import `admin` and `nobody` usernames as uppercase to match what a user can input via the command mode (ASCII input is limited to uppercase and numbers)
- when CLI is added, deny setting/updating any usernames to strings that are not compatible with the command mode input
- add a test which validates that backspace works in command mode and in CLI mode
- fix auth timeouts not working
- TODO add serial/uart settings for things like baudrate, flow control, etc.

## Networking

- add settings for static IP, mask, gateway, and DNS server
- add setting for NTP server
- add support for ethernet
  - ideally it could be connected to both wifi and ethernet at the same time
  - to begin with, it will connect to ethernet first and fall back to wifi if ethernet is not connected
- add command mode command to read out IP address
  - this gets complicated with dual connection, but maybe just pick one of the IPs
- at some point it should support IPv6, but that can be in a much later version
