# auth

Users, command permissions and login sessions. It implements the
nexus `Authorizer`. Nothing is saved yet, and passwords are hashed by whatever
`PasswordHasher` it is given; the firmware one comes with storage.

- A logged in user also has whatever `nobody` is allowed.
- Everyone may always log in and out, whatever the permission lists say.
- Permission `000` means every command; `001` allows targeting other interfaces.
- Sessions end after 30 idle seconds by default.
- There is no lockout after bad passwords yet.

`register_commands()` adds login, logout and user management. Their numbers,
in `auth_commands.hpp`, are provisional. Setting idle timeout `000` means never. The idle timeout commands
can target another interface, which needs `001`.

Tests: `python -m pytest tests/unit/test_auth_host.py`.
