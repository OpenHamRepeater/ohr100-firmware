#!/usr/bin/env bash
# Run idf.py inside Espressif's Docker image, e.g.:
#   tools/idf-docker.sh build
#   tools/idf-docker.sh set-target esp32s3
# Override the image with IDF_IMAGE. Flashing from a container needs a device
# passthrough; use a native install (see docs/development.md) for flash/monitor.
set -euo pipefail
cd "$(dirname "$0")/.."
IDF_IMAGE="${IDF_IMAGE:-espressif/idf:v6.1.1}"
exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$PWD:/project" -w /project "$IDF_IMAGE" idf.py "$@"
