# auth

Users, command permissions and login sessions. It implements the
nexus `Authorizer`. Nothing is saved yet, and passwords are hashed by whatever
`PasswordHasher` it is given; the firmware one comes with storage.

- A logged in user also has whatever `nobody` is allowed.
- Permission `000` means every command; `001` allows targeting other interfaces.
- Sessions end after 30 idle seconds by default.
- There is no lockout after bad passwords yet.

Tests: `python -m pytest tests/unit/test_auth_host.py`.
