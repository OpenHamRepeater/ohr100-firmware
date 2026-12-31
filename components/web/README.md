# web

The web UI and the REST API behind it.

The UI is the static files in `www/`. They are built into the firmware, so the
UI and API always match and update together. To add a file, list it in
`CMakeLists.txt` and in the table in `server.cpp`.

The build minifies each file into the build directory with `minify.py` and embeds
that copy. To embed the files as written, turn off **Web UI → Minify the web
files** in `idf.py menuconfig` (`CONFIG_WEB_MINIFY`). The dev container has the tools installed. Elsewhere, install them once
into ESP-IDF's Python environment (with ESP-IDF activated):

```sh
python -m pip install -r components/web/requirements.txt
```

## REST API

| Request | Does |
|---|---|
| `GET /api/v1/status` | version, uptime, access point and network state |
| `GET /api/v1/config` | all settings, **including Wi-Fi passwords** |
| `GET /api/v1/config/<module>` | one module's settings |
| `PATCH /api/v1/config` | change settings; replies 204 |

Settings use the same document as the `config export` and `config import` commands.
A `PATCH` holds only what changes, `null` resets to the default, and nothing is
saved if any part is invalid. It needs `Content-Type: application/json`.

```sh
curl -u ADMIN:123456 http://<address>/api/v1/config/wifi
curl -u ADMIN:123456 -X PATCH -H 'Content-Type: application/json' \
     -d '{"format":1,"wifi":{"channel":11}}' http://<address>/api/v1/config
```

Errors are `{"error": "<reason>"}` with a 4xx or 5xx status.

## Authentication

Every API request needs HTTP basic auth with a user's name (lowercase is converted to uppercase) and
password. `GET` needs permission `004` (REST read) and `PATCH` needs `005`
(REST write). Permission `000` includes both. `005` can replace the user list, so
it amounts to full control.

After 5 wrong passwords in a row, a client address gets one try every 30
seconds (`429`). Command mode logins are not limited.

The files in `www/` are public. Pages other than the portal send you to
`/login`, which keeps the login in the browser until the tab closes. There is no
encryption, so use it only on a trusted network.
