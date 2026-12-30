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
| `GET /api/v1/config` | all settings, **including passwords** (no authentication yet) |
| `GET /api/v1/config/<module>` | one module's settings |
| `PATCH /api/v1/config` | change settings; replies 204 |

Settings use the same document as the `config export` and `config import` commands.
A `PATCH` holds only what changes, `null` resets to the default, and nothing is
saved if any part is invalid. It needs `Content-Type: application/json`.

```sh
curl http://<address>/api/v1/config/wifi
curl -X PATCH -H 'Content-Type: application/json' \
     -d '{"format":1,"wifi":{"channel":11}}' http://<address>/api/v1/config
```

Errors are `{"error": "<reason>"}` with a 4xx or 5xx status.

## Authentication (not implemented)

Every API handler goes through `authorize()` in `api.cpp`; add HTTP basic auth
there. Until then, do not store real passwords on the device.
