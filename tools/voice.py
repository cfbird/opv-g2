#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Speech as Opulent Voice frames for g2.py, and back.  Uses speech.py and voices.py of the DVB-S2 receiver's repository, see where.py.
  voice.py make SPEECH.opv CHANNEL CALL OUT.frames [SECONDS]     stops at the quietest place within 1.5 s of SECONDS
  voice.py wav IN.frames OUT.wav [SENT.frames]                   decodes the sound, lost frames filled in; with SENT: compares"""
import os, struct, sys
import where; where.gse(); import numpy as np, speech, voices as v
def frame(s, n, sound):
    rtp = struct.pack(">BBHII", 0x80, 96, n & 0xFFFF, 1920 * n & 0xFFFFFFFF, int.from_bytes(s[2:], "big")) + sound; udp = struct.pack(">HHHH", 57373, 57373, 8 + len(rtp), 0) + rtp
    ip = struct.pack(">BBHHHBBH4s4s", 0x45, 0xB8, 20 + len(udp), n & 0xFFFF, 0x4000, 64, 17, 0, bytes([192, 0, 2, 1]), bytes([192, 0, 2, 255])); ip = ip[:10] + struct.pack(">H", v.checksum(ip)) + ip[12:]
    f = s + b"\xBB\xAA\xDD\0\0\0" + v.cobs(ip + udp); assert len(f) == 134; return f
def sound(f):
    """(number, 80 bytes) or None"""
    try: d = v.uncobs(f[12:]); return (struct.unpack(">I", d[32:36])[0] // 1920, d[40:]) if len(d) == 120 and v.checksum(d[:20]) == 0 else None
    except Exception: return None
def split(b): return [b[i:i + 134] for i in range(0, len(b) - 133, 134)]
def pcm(S, first, last): d = speech.Decoder(); return np.concatenate([d.decode(S.get(n)) for n in range(first, last + 1)])
if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["make"] and len(a) in (5, 6):
        L = speech.load(a[1])[int(a[2]) - 1]; n = len(L)
        if len(a) == 6:
            p = pcm(dict(enumerate(L)), 0, n - 1).astype(float).reshape(-1, 1920); e = np.sqrt((p ** 2).mean(1)); e = np.convolve(np.pad(e, 3, "edge"), np.ones(7) / 7, "valid"); w = int(float(a[5]) * 25); lo, hi = max(1, w - 37), min(n, w + 38); n = lo + int(np.argmin(e[lo:hi])) if lo < hi else n
        open(a[4], "wb").write(b"".join(frame(v.station(a[3]), k, L[k]) for k in range(n))); print("%d frames, %.1f s" % (n, n / 25))
    elif a[:1] == ["wav"] and len(a) in (3, 4):
        F = split(open(a[1], "rb").read()); S = dict(x for x in map(sound, F) if x); n = max(S); p = pcm(S, 0, n); speech.wav(a[2], p); print("%d frames, %d with sound, numbers %d to %d, %d missing in between; station %s" % (len(F), len(S), min(S), n, n + 1 - min(S) - len(S), {f[:6].hex() for f in F}))
        if len(a) == 4: T = split(open(a[3], "rb").read()); print("same as sent, byte for byte: %d of %d" % (len(set(F) & set(T)), len(T)))
    else: sys.exit(__doc__)
