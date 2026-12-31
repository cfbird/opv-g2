#!/bin/bash
# SPDX-License-Identifier: CERN-OHL-W-2.0
# The Station G2 on USB:   board.sh backup | flash | restore [FILE]     PORT=/dev/ttyACM0
# backup reads the whole memory and compares; it holds the mesh firmware with its settings and KEYS, so it goes to ~/g2-backup, for the owner only, and never into a repository.
# flash writes our firmware, and only if there is a backup of this very board.  restore writes the newest backup back, or FILE.
set -eu; case ${1:-} in backup|flash|restore) ;; *) echo "board.sh backup | flash | restore [FILE]"; exit 2;; esac
T=${G2_TOOLS:-~/.local/share/g2-tools}; P=${PORT:-/dev/ttyACM0}; B=~/g2-backup; H=$(cd "$(dirname "$0")/.." && pwd); F=${G2_BUILD:-$T/build}/station-g2; SIZE=16777216; OURS="Opulent Voice sender"
[ -e "$P" ] || { echo "nothing at $P; is the G2 plugged in?"; exit 1; }
E() { "$T/venv/bin/python" "$T/pio/packages/tool-esptoolpy/esptool.py" --chip esp32s3 --port "$P" --baud 921600 "$@"; }
S() { E --before no_reset --after no_reset_stub "$@"; }                      # esptool's helper keeps running between the calls, so the firmware on the board does not start and change anything
touch12() { "$T/venv/bin/python" -c 'import serial,sys; s=serial.Serial(sys.argv[1],1200); s.dtr=False; s.close()' "$P" > /dev/null 2>&1 || true; sleep 4; }      # Meshtastic ignores the usual reset; opened at 1200 baud it goes to download mode
start() { "$T/venv/bin/python" -c 'import serial,sys,time; s=serial.Serial(); s.port=sys.argv[1]; s.dtr=s.rts=False; s.open(); time.sleep(.3); s.rts=True; time.sleep(.2); s.rts=False; time.sleep(.2); s.close()' "$P" > /dev/null 2>&1; }      # esptool leaves the lines so that the next restart would end in download mode again: first both off, then the restart
trap 'E --before no_reset --after hard_reset read_mac > /dev/null 2>&1 || true; sleep 1; start || echo "now press the restart button on the G2"' EXIT
I=$(E --after no_reset_stub flash_id) || { touch12; I=$(E --after no_reset_stub flash_id); } || { echo "no answer. Hold the download button, press restart, let go after 5 seconds, try again"; exit 1; }
grep -q 'flash size: 16MB' <<< "$I" || { echo "not 16 MB of flash: this is no Station G2"; exit 1; }
M=$(sed -n 's/^MAC: *//p' <<< "$I" | head -1 | tr -d ':'); [ -n "$M" ] || { echo "no board number"; exit 1; }
good() { [ -f "$1" ] && [ "$(stat -c %s "$1")" = $SIZE ] && [ "$(sha256sum < "$1")" = "$(cat "$1.sha256" 2>/dev/null)" ]; }
newest() { ls -t "$B/$M"-*.bin 2>/dev/null | head -1 || true; }
case $1 in
backup) umask 077; mkdir -p "$B"; f=$B/$M-$(date +%Y%m%d-%H%M%S).bin; [ ! -e "$f" ] || { echo "just done"; exit 1; }; t=$(mktemp "$B/part-XXXXXX"); S read_flash 0 $SIZE "$t" || { rm "$t"; echo "reading failed, nothing kept"; exit 1; }
    if grep -q "$OURS" "$t"; then rm "$t"; echo "our own firmware is on the board; nothing to back up, older backups stay as they are"; exit 1; fi
    S verify_flash 0 "$t" || { rm "$t"; echo "the second look differs, nothing kept; try again"; exit 1; }
    sha256sum < "$t" > "$f.sha256"; mv -n "$t" "$f"; chmod 400 "$f" "$f.sha256"; good "$f" && echo "backup complete and compared: $f";;
flash) f=$(newest); [ -n "$f" ] && good "$f" || { echo "no complete backup of this board: board.sh backup first"; exit 1; }
    S write_flash --flash_size 16MB 0x0 "$F/bootloader.bin" 0x8000 "$F/partitions.bin" 0xe000 "$T/pio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" 0x10000 "$F/firmware.bin"; echo "written; back to the mesh with: board.sh restore $f";;
restore) f=${2:-$(newest)}; [ -n "$f" ] || { echo "no backup of this board"; exit 1; }; case $(basename "$f") in "$M"-*) ;; *) echo "that is a backup of another board"; exit 1;; esac; good "$f" || { echo "$f is damaged"; exit 1; }
    S write_flash --flash_mode keep --flash_freq keep --flash_size keep 0 "$f"; echo "the G2 is as it was";;
esac
