# The basics of commands

## Definitions

- Port: a Radio port which supplies some or all of the following lines:
  - RX audio
  - TX audio
  - PTT
  - COS/COR squelch break detection
  - PL/CTCSS detect
  - PL/CTCSS encode
- Serial Console: A serial connection to the controller, via UART/RS-232 or via a TCP/telnet socket
- Action: a command or CLI call from an Interface
- Handler: a function in a command class which is called by the nexus when it recieves an action
- Nexus: the controller which interfaces pass actions. components register commands with it and the nexus will pass actions to the Handler if allowed (see [Auth details](#auth))
- Interface: A radio port or serial console; an access method which supports running commands via DTMF or text. Radio ports are interfaces 1-3, UART is 4 and Telnet is 5-9
- Radio Port: the ports connecting radios to the controller. These have control signals as well as audio in and out. The port also provides a DTMF decoder which is used as an Interface.
- Command Mode: simple, digit-only interaction mode. This mode is fully compatible with DTMF and only uses digits available in DTMF.
- CLI Mode: an interactive, text-based control mode. This can only be used by interfaces which support full ASCII text (serial console, telnet). All interfaces start in Command mode and can enter CLI Mode via a command

## Auth

### Authentication

The factory defaults creates two users: "admin" (user ID 1) and "nobody" (user ID 0). These users can't be deleted but can have their permissions changed.
New users can be created to allow for limited access. For example a "net control" account which can adjust the hangtime or a "operator" user which can adjust some settings without full admin control.

### Authorization

Users can have a list of commands they are allowed to run. By default, the admin user is allowed to run a special command "000" which allows running all commands. This can be removed, but removing it without other permissions added will cause a lockout of the controller. See the [permissions recovery instructions](#recovering-from-broken-permissions) for details on fixing this situation.
Interfaces default to the "nobody" user, which by default can only run login and logout to elevate to another user's permissions. Permissions can be added to "nobody", but "login" and "logout" can not ever be removed.

Interacting with an interface other than the one a command came in on also needs permission for the special command "001". The serial console is never a radio port, so interacting with a radio port from it needs "001".

#### Recovering from broken permissions

If you get into a situation where permissions are removed from a user and you can't access any user with sufficient permissions to add new permissions, you can press and hold the "USER RESET" button inside the controller for more than 10 seconds. This will reset users and permissions to factory defaults ("admin" can do anything, "nobody" can only login and logout; default password "123456"). It will not alter any other settings. It will also logout all interfaces.

## basic serial and DTMF

Since these are only 0-9 and A-D, every command/action needs to have an identifier which fits in that character space.

### Command Structure

Commands have a 3-digit command ID (`100`-`999`; `000`-`099` are reserved for permissions) and optional arguments. Getters and setters have separate command IDs. User IDs are 2 digits and passwords are digits only.

A command that acts on an interface can take one extra trailing digit, the interface ID. If it is omitted, the calling interface is used. Arguments before it have a fixed length.

Spaces are ignored in command mode on the serial console.

### Letter Lookup Table

Some commands (like setting the callsign) need letters. Send each character as its two-digit ASCII code, on DTMF and in serial command mode alike. Only codes 32-99 can be sent. Passwords and numbers are sent as plain digits.

This table shows the codes for digits and uppercase letters.

| Letter/Number | Value |
| --- | --- |
| 0 | 48 |
| 1 | 49 |
| 2 | 50 |
| 3 | 51 |
| 4 | 52 |
| 5 | 53 |
| 6 | 54 |
| 7 | 55 |
| 8 | 56 |
| 9 | 57 |
| A | 65 |
| B | 66 |
| C | 67 |
| D | 68 |
| E | 69 |
| F | 70 |
| G | 71 |
| H | 72 |
| I | 73 |
| J | 74 |
| K | 75 |
| L | 76 |
| M | 77 |
| N | 78 |
| O | 79 |
| P | 80 |
| Q | 81 |
| R | 82 |
| S | 83 |
| T | 84 |
| U | 85 |
| V | 86 |
| W | 87 |
| X | 88 |
| Y | 89 |
| Z | 90 |

## Serial CLI

For more advanced control and status of the controller, a CLI is accessible via the serial console. The serial console defaults to "command mode" which uses the same command structure as the ports' DTMF.
Switching to the "CLI mode" changes the serial console to a more traditional CLI interface with a command prompt, text commands, and more verbose output.
