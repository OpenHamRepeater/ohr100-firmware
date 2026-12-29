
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
