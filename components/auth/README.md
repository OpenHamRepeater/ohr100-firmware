# auth

Users, command permissions and login sessions. It implements the
nexus `Authorizer`. `auth::start()` runs it on the device: users and
permissions are saved as one blob, `auth.users`, with salted password hashes.
Idle timeouts are ordinary settings in seconds, `auth.timeout.1` to
`auth.timeout.9`. A new or factory reset device has `admin` with password `123456`.
Sessions are not saved. Saved data is limited to 4000 bytes.

- A logged in user also has whatever `nobody` is allowed.
- Everyone may always log in and out, whatever the permission lists say.
- Permission `000` means every command; `001` allows targeting other interfaces.
- `002` and `003` are CLI read and write; `004` and `005` are REST API read and
  write.
- Names that are not empty are unique. The web UI logs in by name.
- Sessions end after 30 idle seconds by default. Running an allowed command
  restarts the timer, as does any line entered in CLI mode.

`register_commands()` adds login, logout and user management. Their numbers,
in `auth_commands.hpp`, are provisional. Setting idle timeout `000` means never. The idle timeout commands
can target another interface, which needs `001`.

Tests: `python -m pytest tests/unit/test_auth_host.py`.

## Usernames

Usernames hold only letters and digits, as command mode can type them, and are
stored uppercase. Lowercase is converted; an import with any other character is
refused. Other characters in names saved by earlier firmware are dropped.

## Export and import

`config export` lists users as `auth.users`. Passwords show as `000000` (`""` if the user
has none). To import, replace every `000000` with a real password, or remove the
`users` key to leave the users alone. An import replaces all users, ends all
sessions, and needs `nobody` and an `admin` with a password.
