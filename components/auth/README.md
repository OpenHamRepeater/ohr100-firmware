# auth

Users, command permissions and login sessions. It implements the
nexus `Authorizer`. `auth::start()` runs it on the device: users, permissions
and idle timeouts are saved as one blob, `auth.users`, with salted password
hashes. A new or factory reset device has `admin` with password `123456`.
Sessions are not saved. Saved data is limited to 4000 bytes.

- A logged in user also has whatever `nobody` is allowed.
- Everyone may always log in and out, whatever the permission lists say.
- Permission `000` means every command; `001` allows targeting other interfaces.
- Sessions end after 30 idle seconds by default.
- There is no lockout after bad passwords yet.

`register_commands()` adds login, logout and user management. Their numbers,
in `auth_commands.hpp`, are provisional. Setting idle timeout `000` means never. The idle timeout commands
can target another interface, which needs `001`.

Tests: `python -m pytest tests/unit/test_auth_host.py`.
