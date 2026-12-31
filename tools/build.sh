#!/bin/bash
# SPDX-License-Identifier: CERN-OHL-W-2.0
# Builds the firmware.  G2_TOOLS holds PlatformIO (venv/) and everything it fetches; the finished image holds the Wi-Fi password, so it stays there too, outside the project.
# The first time:  python3 -m venv ~/.local/share/g2-tools/venv && ~/.local/share/g2-tools/venv/bin/pip install platformio      (then about 2.5 GB more come with the first build)
set -eu; umask 077; T=${G2_TOOLS:-~/.local/share/g2-tools}; H=$(cd "$(dirname "$0")/.." && pwd); S=${G2_SECRET:-~/.config/g2-opv}; W=$T/project
[ -s "$S/wifi.txt" ] || "$H/tools/secret.sh"
mkdir -p "$W"; ln -sfn "$H/firmware/platformio.ini" "$W/platformio.ini"; ln -sfn "$H/firmware/src" "$W/src"; ln -sfn "$S" "$W/secret"
export PLATFORMIO_CORE_DIR=$T/pio PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_BUILD_DIR=${G2_BUILD:-$T/build}; "$T/venv/bin/pio" run -d "$W" "$@"
