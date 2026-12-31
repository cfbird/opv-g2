#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Hears Opulent Voice stations with a USRP B210 and plays them.   hear.py [freq=925.1] [gain=65] [seconds=600] [live=1] [save=FOLDER] [file=RECORDING.i16] [iq=NEW.i16] [mute=1]
Each transmission is played when it is over, so that the loudspeaker does not get into the microphone; live=1: at once.  Receives only.  Ctrl-C ends it.
iq: keeps everything the radio hears, the callsign in Morse as well, 8.7 MB a second; file= plays it again.
file: a recording of 16-bit I/Q, 2.168 MS/s, 300 kHz below the station.  The receiver is ORI's opv-demod; where.py says where it has to be."""
import os, signal, subprocess, sys, tempfile, threading, time, queue
import where; where.gse(); import numpy as np, speech, voices as v
o = dict(x.split("=", 1) for x in sys.argv[1:]); FS = 2168000; A = v.A; done = threading.Event(); out = queue.Queue(); level = [0., 0.]
DEMOD = where.ori("opv-demod"); UHD = next((p + "/examples/rx_samples_to_file" for p in ("/usr/libexec/uhd", "/usr/lib/uhd") if os.path.exists(p + "/examples/rx_samples_to_file")), "rx_samples_to_file")
def sound(f):
    try: d = v.uncobs(f[12:]); return (int.from_bytes(d[32:36], "big") // 1920, d[40:]) if len(d) == 120 and v.checksum(d[:20]) == 0 and d[24:26] == b"\0\x64" and d[28] == 128 else None
    except Exception: return None
def call(f):
    n = int.from_bytes(f[:6], "big"); s = ""
    while n: s += A[n % 40]; n //= 40
    return s
signal.signal(signal.SIGTERM, signal.default_int_handler); rx = None; keep = open(o["iq"], "xb") if "iq" in o else None
if "file" in o: src = open(o["file"], "rb")
else:
    d = tempfile.mkdtemp(); os.mkfifo(d + "/iq"); rx = subprocess.Popen([UHD, "--args", "type=b200,master_clock_rate=34.688e6", "--rate", str(FS), "--freq", str(float(o.get("freq", 925.1)) * 1e6 - 3e5), "--gain", o.get("gain", "65"), "--ant", "TX/RX", "--bw", "2.5e6", "--duration", o.get("seconds", "600"), "--type", "short", "--file", d + "/iq", "--continue"], stdout=open(d + "/log", "w"), stderr=subprocess.STDOUT)
    got = []; t = threading.Thread(target=lambda: got.append(open(d + "/iq", "rb")), daemon=True); t.start(); t.join(25)
    if not got: rx.terminate(); sys.exit("the B210 does not start: " + open(d + "/log").read()[-400:])
    src = got[0]
dem = subprocess.Popen([DEMOD, "-s", "-c", "-r", "-q"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
def feed():
    n = 21680; m = np.exp(-2j * np.pi * 300e3 / FS * np.arange(n)).astype(np.complex64); p = 1; step = np.exp(-2j * np.pi * 300e3 / FS * n); gain = 0          # 10 ms at a time
    try:
        while not done.is_set():
            b = src.read(4 * n)
            if keep: keep.write(b)
            if len(b) < 4 * n: break
            x = np.frombuffer(b, np.int16).astype(np.float32).view(np.complex64) * m * p; p *= step; r = float(np.sqrt(np.mean(np.abs(x) ** 2))) + 1e-9; gain = gain or (600 / r if r > .5 else 0); y = np.empty(2 * n, np.float32); y[::2] = x.real; y[1::2] = x.imag; dem.stdin.write((y * gain).clip(-32000, 32000).astype(np.int16).tobytes())
    except (BrokenPipeError, ValueError): pass
    try: dem.stdin.close()
    except OSError: pass
def take():
    while len(f := dem.stdout.read(134)) == 134: out.put((time.time(), f))
    out.put(None)
RAW = b"--raw" in subprocess.run(["pw-play", "--help"], capture_output=True).stdout; CMD = ["pw-cat", "-p", "--raw", "--rate", "48000", "--channels", "1", "--format", "s16", "-"] if RAW else ["paplay", "--raw", "--rate=48000", "--channels=1", "--format=s16le"]
def play(pcm):
    if o.get("mute") != "1": subprocess.run(CMD, input=pcm.astype(np.int16).tobytes(), stderr=subprocess.DEVNULL)
def sound40(D, x):                                                             # a damaged sound packet counts as a missing one
    try: y = np.asarray(D.decode(x), np.int16).reshape(-1)
    except Exception: y = np.zeros(0, np.int16)
    return y if len(y) == 1920 else sound40(D, None) if x is not None else np.zeros(1920, np.int16)
def finish(S, F, k):
    n = [x[0] for x in S]; S = [x for i, x in enumerate(S) if abs(x[0] - sorted(n[max(0, i - 4):i + 5])[len(n[max(0, i - 4):i + 5]) // 2]) < 750]         # bit errors can hit the frame number: more than 30 s away from its neighbours is impossible
    if not S: print("only damaged frames", flush=True); return
    n = [x[0] for x in S]; first, last = min(n), max(n); d = dict(S); D = speech.Decoder(); pcm = np.concatenate([sound40(D, d.get(i)) for i in range(first, last + 1)]) if last - first < 7500 else np.zeros(1)
    print("%s  %s: %.1f s, %d frames with sound, %d missing, %d empty; loudest %.0f %%" % (time.strftime("%H:%M:%S"), call(F[0]), len(n) / 25, len(d), last - first + 1 - len(d), len(F) - len(S), 100 * np.abs(pcm.astype(float)).max() / 32768), flush=True)
    if "save" in o: os.makedirs(o["save"], exist_ok=True); speech.wav("%s/%02d.wav" % (o["save"], k), pcm); open("%s/%02d.frames" % (o["save"], k), "wb").write(b"".join(F))
    if not live: play(pcm)
live = o.get("live") == "1"; player = subprocess.Popen(CMD, stdin=subprocess.PIPE, stderr=subprocess.DEVNULL) if live and o.get("mute") != "1" else None; LD = speech.Decoder()
feeder = threading.Thread(target=feed, daemon=True); feeder.start(); threading.Thread(target=take, daemon=True).start()
print("listening" + ("" if "file" in o else " at %s MHz, gain %s" % (o.get("freq", "925.1"), o.get("gain", "65"))), flush=True); S, F, k, quiet = [], [], 0, .5
try:
    while True:
        try: x = out.get(timeout=quiet)
        except queue.Empty: x = 0
        if x:
            s = sound(x[1]); F.append(x[1])
            if s:
                S.append(s)
                try: player and (player.stdin.write(sound40(LD, s[1]).tobytes()), player.stdin.flush())
                except OSError: player = None; print("no loudspeaker any more", flush=True)
        elif S or F:
            k += 1
            if S:
                try: finish(S, F, k)
                except Exception as e: print("this one could not be played: %r" % e, flush=True)                     # listening and recording go on
            else: print("%s  %s: %d frames without sound" % (time.strftime("%H:%M:%S"), call(F[0]), len(F)), flush=True)
            S, F = [], []
        if x is None: break
        if x == 0 and rx and rx.poll() is not None: break
except KeyboardInterrupt: pass
done.set(); rx and rx.terminate(); dem.kill(); feeder.join(5); keep and keep.close()
