#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Runs firmware/src/selftest.h on the real G2: it is its own phone, over its own encrypted Wi-Fi page, and hears a recording.  Nothing is transmitted.   selftest.py FILE.signs
   Build and flash first:  export G2_BUILD=~/.local/share/g2-tools/build-selftest; PLATFORMIO_BUILD_FLAGS=-DG2_SELFTEST tools/build.sh && tools/board.sh flash      and the normal version afterwards, without G2_BUILD"""
import os, subprocess, sys, zlib
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H + "/../tools"); import voice; from record import Ears; import put
d = open(sys.argv[1], "rb").read(); F = voice.split(bytes.fromhex(subprocess.run([H + "/../build/hear", sys.argv[1]], capture_output=True, text=True).stdout.replace("\n", ""))); S = [x[1] for x in map(voice.sound, F) if x]
g = Ears("/dev/ttyACM0"); put.load(g, d); print(g.line("listening on", 40)); g.say("replay"); print(g.line("replayed", len(d) / 1e5 + 5)); text = []
while (l := g.line("", 60)) is not None and l != "selftest over": text.append(l); print(l)
ok = f"listening 1: {len(S)} sounds, 0 missing, crc {zlib.crc32(b''.join(S)):08x}," in "\n".join(text) and any(l.startswith("page:") and ", complete," in l for l in text) and any(l.startswith("listening 2: ") for l in text) and sum(l == "  the G2 still listens for the phone: 0" for l in text) == 2 and not any("NO CONN" in l or "BROKEN" in l for l in text); print(f"expected {len(S)} sounds, crc {zlib.crc32(b''.join(S)):08x}:", "all right" if ok else "WRONG"); sys.exit(not ok)
