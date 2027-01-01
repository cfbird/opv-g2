#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Tests page.html in Chromium: a stand-in for the G2 serves it, a sound file is the microphone, a script presses the button; then the page listens, and a script records what it plays.   page.py SPEECH.opv CHANNEL"""
import base64, hashlib, os, socket, ssl, struct, subprocess, sys, tempfile, threading, time, shutil
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools")); import where; where.gse(); import numpy as np, speech
H = os.path.dirname(os.path.abspath(__file__)); W = os.path.expanduser("~/snap/chromium/common/g2test"); os.makedirs(W, exist_ok=True); wav = W + "/mic.wav"; d = speech.Decoder(); src = np.concatenate([d.decode(x) for x in speech.load(sys.argv[1])[int(sys.argv[2]) - 1]]); speech.wav(wav, src)
PRESS = b"""<script>const go=(n)=>document.getElementById("talk").dispatchEvent(new PointerEvent(n,{pointerId:1,bubbles:true,cancelable:true}));document.getElementById("call").value="n0call";document.getElementById("start").click();
let k=setInterval(()=>{if(document.getElementById("talk").disabled)return;clearInterval(k);setTimeout(()=>go("pointerdown"),500);setTimeout(()=>go("pointerup"),6500);setTimeout(()=>ws.send("done "+document.getElementById("say").textContent+" | "+document.getElementById("facts").textContent),7500);setTimeout(()=>document.getElementById("ear").click(),8000)},100);setTimeout(()=>ws.send("done late: "+document.getElementById("say").textContent),20000);
let q=setInterval(()=>{if(!out||!play)return;clearInterval(q);const r=out.createScriptProcessor(4096,1,1);play.connect(r);r.connect(out.destination);r.onaudioprocess=e=>{if(open)ws.send(e.inputBuffer.getChannelData(0).slice())}},5);let was="";setInterval(()=>{const w=document.getElementById("who").textContent;if(w!=was&&open)ws.send("who "+w);was=w;if(w=="Somebody is talking"&&!window.half){window.half=1;setTimeout(()=>document.getElementById("ear").click(),1500);setTimeout(()=>document.getElementById("ear").click(),3500)}},50)</script>"""
log = []; sound = []; done = threading.Event(); held = False; ear = 1; lock = threading.Lock(); played = []; whos = []; ended = threading.Event(); N = 220; LOST = (40, 90, 91); STALL = 150
packets = speech.load(sys.argv[1])[int(sys.argv[2]) - 1][:N]; N = len(packets)
def message(kind, d): return bytes([0x80 | kind, len(d)]) + d
def radio(s):
    """What the G2 sends while it hears a station"""
    try:
        time.sleep(1); t = time.time(); r = np.random.default_rng(1); last = 0
        with lock: s.sendall(message(1, b'{"from":"W1AW/7","over":0,"frames":0,"sounds":0}'))
        for k, p in enumerate(packets):
            if k in LOST: continue
            last = max(last, k * .04 + (r.uniform(0, .12) if r.random() < .2 else 0) + (.4 if k == STALL else 0)); time.sleep(max(0, t + last - time.time()))
            with lock: s.sendall(message(2, struct.pack(">I", 1000 + k) + p))
        time.sleep(.5)
        with lock: s.sendall(message(1, b'{"from":"W1AW/7","over":1,"frames":%d,"sounds":%d}' % (N, N - len(LOST))))
        time.sleep(2)
        for k, p in enumerate(packets[:100]):                                # another one whose beginning got lost; the page stops listening in the middle of it
            time.sleep(max(0, t + N * .04 + 3.5 + k * .04 - time.time()))
            if any(v == "l0" for _, v in log): break
            with lock: s.sendall(message(2, struct.pack(">I", 7 + k) + p))
        time.sleep(5)
    except OSError: pass
    ended.set()
def serve(s):
    global held, ear
    try:
        r = b""
        while b"\r\n\r\n" not in r:
            x = s.recv(4096)
            if not x: return
            r += x
        if b"GET /ws" not in r:
            p = open(H + "/../firmware/src/page.html", "rb").read() + PRESS if r.startswith(b"GET / ") else b""; s.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(p) + p); return
        k = [l.split(b": ")[1] for l in r.split(b"\r\n") if l.lower().startswith(b"sec-websocket-key")][0]; s.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + base64.b64encode(hashlib.sha1(k + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest()) + b"\r\n\r\n")
        f = s.makefile("rb")
        while True:
            a, b = f.read(2); n = b & 127; n = struct.unpack(">H", f.read(2))[0] if n == 126 else n; m = f.read(4); v = bytes(x ^ m[i % 4] for i, x in enumerate(f.read(n))); t = time.time()
            if a & 15 == 2: played.append((t, np.frombuffer(v, np.float32))) if len(v) > 1000 else sound.append((t, v, held)); continue
            if a & 15 == 8: return
            v = v.decode()
            if v.startswith("who "): whos.append(v[4:]) if v[4:] not in whos[-1:] else None; continue
            if v != "?": log.append((round(t, 2), v))
            if v == "l1" and sum(x == "l1" for _, x in log) > 1: ear = 0          # the second time: as if the button on the G2 had been pressed
            elif v == "l1": threading.Thread(target=radio, args=(s,), daemon=True).start()
            if v in "01": held = v == "1"
            if v.startswith("done"): done.set()
            j = b'{"state":%d,"sent":%d,"gaps":0,"hz":925100000,"dbm":-9,"ear":%d}' % (held, len(sound), ear)
            with lock: s.sendall(message(1, j))
    except (OSError, ValueError, ssl.SSLError): pass
    finally: s.close()
def listen():
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); D = os.path.expanduser("~/.config/g2-opv/"); c.load_cert_chain(D + "cert.pem", D + "key.pem"); l = socket.create_server(("127.0.0.1", 8443))
    while True:
        s, _ = l.accept()
        def one(s=s):
            try: serve(c.wrap_socket(s, server_side=True))
            except OSError: pass
        threading.Thread(target=one, daemon=True).start()
threading.Thread(target=listen, daemon=True).start()
p = subprocess.Popen(["chromium", "--headless=new", "--no-first-run", "--user-data-dir=" + W + "/profile", "--ignore-certificate-errors", "--autoplay-policy=no-user-gesture-required", "--use-fake-device-for-media-stream", "--use-fake-ui-for-media-stream", "--use-file-for-fake-audio-capture=" + wav, "https://127.0.0.1:8443/"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
done.wait(45); ended.wait(30); p.terminate(); p.wait(10); print("messages:", log); S = [x for _, x, _ in sound]; t = np.array([x for x, _, _ in sound]); print(len(S), "sound packets, sizes", sorted({len(x) for x in S}), ", outside the press:", sum(not h for _, _, h in sound))
talk = len(S) > 140 and all(len(x) == 80 for x in S) and all(h for _, _, h in sound)
if len(S) > 50:
    print("40 ms apart: %.2f ms on average, longest wait %.0f ms" % (np.diff(t).mean() * 1e3, np.diff(t).max() * 1e3)); d = speech.Decoder(); y = np.concatenate([d.decode(x) for x in S]).astype(float)
    e = lambda v: np.sqrt((v[:len(v) // 480 * 480].reshape(-1, 480) ** 2).mean(1)); a, b = e(y), e(np.tile(src, 4).astype(float)); a = a - a.mean(); c = [np.dot(a, b[i:i + len(a)] - b[i:i + len(a)].mean()) / np.sqrt(np.dot(a, a) * ((b[i:i + len(a)] - b[i:i + len(a)].mean()) ** 2).sum()) for i in range(len(b) - len(a))]; talk &= max(c) > .7; print("loudness over time matches the original to %.2f (1 = the same)" % max(c)); speech.wav(W + "/heard.wav", y.clip(-32768, 32767))
# ---- listening: where in the played sound is each half second of the original?
d = speech.Decoder(); o = np.concatenate([d.decode(x) for x in packets]).astype(float); stop = next((u for u, v in log if v == "l0"), 0); rest = [x for u, x in played if stop + .3 < u < stop + 1.9]; quiet = stop > 0 and len(rest) > 5 and max(abs(x).max() for x in rest) == 0; y = np.concatenate([x for u, x in played]).astype(float)[:int(48000 * (N * .04 + 3))] if played else np.zeros(1); speech.wav(W + "/played.wav", (y * 32767).clip(-32768, 32767)); print("the page said:", whos); at = []; z = np.r_[0, np.cumsum(y ** 2)]
for k in range(0, N - 12, 12):
    a = o[k * 1920:(k + 12) * 1920]; a = a - a.mean()
    if len(y) < 60000 or np.sqrt((a ** 2).mean()) < 100: continue
    n = 1 << 20; c = np.fft.irfft(np.fft.rfft(y, n) * np.conj(np.fft.rfft(a, n)), n)[:len(y) - len(a)]; e = np.sqrt(np.maximum((z[len(a):] - z[:-len(a)])[:len(c)] * (a ** 2).sum(), 1e-9)); i = int(np.argmax(c / e)); at.append((k, i / 48000 - k * .04, (c / e)[i]))
for k, t, c in at: print(f"  from {k * .04:5.2f} s: played {t - at[0][1]:+.3f} s off, likeness {c:.3f}")
good = len(at) > 10 and all(c > .9 for k, t, c in at if not any(k <= l < k + 13 for l in LOST + (STALL,))) and all(-.002 < t - at[0][1] < (.09 if k + 12 < STALL else .5) for k, t, c in at if c > .9)
words = whos == ["Not listening.", "Nobody is talking.", "W1AW/7 is talking", f"Last: W1AW/7, {N * .04:.0f} s, {N - len(LOST)} of {N - len(LOST)} sound packets arrived.", "Somebody is talking", "Not listening.", "Nobody is talking.", "The G2 has stopped listening."]
for what, ok in (("talking", talk), ("the sound it plays", good), ("what it says", words), ("silence after stopping", quiet)): print("ok   " if ok else "WRONG", what)
print("all right" if talk and good and words and quiet else "WRONG"); sys.exit(not (talk and good and words and quiet))
