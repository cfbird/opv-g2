// SPDX-License-Identifier: CERN-OHL-W-2.0
// Opulent Voice with an SX1262.  A frame has 271 bytes, a packet of the chip at most 8 bytes sync word and 255 bytes data.
//   packets: one packet for each frame, every 40 ms.  The last 64 bits of each frame are not sent; in their place the transmitter is off for a moment, then comes a short preamble.
//            The receiver's error correction fills them in.  Only what the data sheet promises.
//   endless: one packet that never ends.  Its end is moved on again and again while it is on the air.  This works in the STM32WL, which has the same radio (from its revision Y on);
//            nobody seems to have tried it with an SX1262.  If the chip does not go along, it stops after 255 bytes, and we see that.
#pragma once
#include "frame.h"
#include "sx1262.h"
struct Source { virtual bool next(uint8_t* frame) = 0; virtual ~Source() {} };      // false: nothing more to send
struct Report { int frames = 0, late = 0; bool chip = true, cut = false, stopped = false, only255 = false; int least = 1 << 30; };     // chip: it answered;  cut: a packet ended too soon;  least: microseconds, or bytes, that were left at the tightest moment
namespace sender {
constexpr int PREAMBLE = 24, SENT = 263, MOST = 6250;                        // bits; bytes of a frame that go out; frames in one transmission (250 s: the chip's own time limit is 262 s, and a callsign is due every 10 minutes)
constexpr double PERIOD = opv::BITS * Radio::BIT;                            // 40,000.02 us
inline Report packets(Radio& r, Source& s, int most = MOST) {
    Report o; Port& p = r.p; uint8_t f[opv::FRAME], a[opv::AIR], go[4]; Radio::timeout(60000, go);
    bool more = s.next(f); if (more) opv::encode(f, a);
    r.standby(); r.clear(); r.packet(PREAMBLE, 64, 255); r.synthesizer(); double t = double(p.now() + 3000);
    while (more && r.ok) {
        r.write(Radio::SYNCWORD, a, 8); r.buffer(0, a + 8, 255); r.open(go, 4);
        int left = int(t - double(p.now())); if (o.frames && left < o.least) o.least = left;
        if (left < 0) { o.late++; t = double(p.now()) + 20; }
        p.until(int64_t(t + .5), true); r.close(); o.frames++; t += PERIOD;                       // starts with this edge
        more = !(o.stopped = p.stop()) && o.frames < most && s.next(f); if (more) opv::encode(f, a);
        const int64_t e = p.now() + 50000; while (!p.dio1()) if (p.now() > e) { o.cut = true; break; }
        if (r.irq() & Radio::TIMEOUT) o.cut = true;
        r.clear();
        if (o.cut) break;
    }
    r.off(); o.chip = r.ok; return o;
}
inline Report endless(Radio& r, Source& s, int most = MOST) {
    Report o; Port& p = r.p; uint8_t f[opv::FRAME], a[opv::AIR], go[4]; int at = opv::AIR; bool more = true, begun = false; Radio::timeout(most * PERIOD + 100000, go);
    constexpr double BYTE = 8 * Radio::BIT; uint32_t in = 0, out = 0; uint8_t seen = 0;      // bytes loaded and sent so far
    double start = 0, over = 0;                                              // over: when all that is loaded will have been sent.  Corrected each time the chip says how far it is, because its clock is not ours
    auto load = [&](int room) {
        while (room > 0) {
            if (at == opv::AIR) { if (begun && (o.stopped = p.stop())) more = false; if (o.frames == most || !more || !(more = s.next(f))) { more = false; return; } opv::encode(f, a); at = 0; }
            if (begun && (p.watch() || double(p.now()) > over)) { o.cut = true; return; }                                // the source took too long, and the chip has come to the end
            int n = opv::AIR - at < room ? opv::AIR - at : room; r.buffer(uint8_t(in), a + at, n); in += unsigned(n); over += n * BYTE; if (!at) o.frames++; at += n; room -= n;
            if (begun) r.write(Radio::LENGTH, uint8_t(in));                  // the data first, then the end
        }
    };
    r.standby(); r.clear(); load(255); if (!in || !r.ok) { r.off(); o.chip = r.ok; return o; }
    r.write(Radio::WHITENING, r.read(Radio::WHITENING) & ~2); r.packet(64, 0, int(in)); r.write(Radio::TXPTR, 0); r.open(go, 4); r.close(); begun = true; p.ended = 0; start = double(p.now()) + 115; over = start + 64 * Radio::BIT + in * BYTE;
    if (more) r.write(Radio::WHITENING, r.read(Radio::WHITENING) | 2);
    while (r.ok && !o.cut && !p.watch()) {
        if (double(p.now()) > over + 5000) { o.cut = true; break; }        // the chip should have stopped long ago
        if (!more) continue;
        p.until(p.now() + 500, false); if (p.watch()) break;
        if (double(p.now()) > over) { o.cut = true; break; }                 // so late that the address could have gone round
        uint8_t x = r.read(Radio::TXPTR); out += uint8_t(x - seen); seen = x; int ahead = int(in - out); if (ahead < o.least) o.least = ahead;
        if (out) over = double(p.now()) + ahead * BYTE;
        if (ahead < 0) { o.cut = true; break; }
        load(248 - ahead);
    }
    if (more || (r.irq() & Radio::TIMEOUT) || (p.ended && double(p.ended) < over - 1000)) o.cut = true;                   // ended before all of it can have been sent
    o.only255 = o.cut && in > 255 && p.ended && double(p.ended) < start + 64 * Radio::BIT + 263 * BYTE;      // halfway to the 271 bytes of a whole frame
    r.off(); r.write(Radio::WHITENING, r.read(Radio::WHITENING) & ~2); r.write(Radio::LENGTH, 0xFF); r.clear(); o.chip = r.ok; return o;
}
/// The callsign in Morse, 18 words per minute, on the same frequency and with the same power.  A sign is a packet of the right length without deviation, not the chip's carrier mode, because that has no time limit.
/// 1: done;  0: broken off with the button (which has to be let go first);  -1: the chip does not answer
inline int morse(Radio& r, const char* text, int dbm) {
    static const char* const L[] = { ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--..",
        "-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----." };
    const int64_t dit = 1200000 / 18; Port& p = r.p; for (int64_t e = p.now() + 3000000; p.stop() && p.now() < e;) p.until(p.now() + 10000, false);
    uint8_t go[4]; Radio::timeout(4 * dit, go); r.standby(); r.power(dbm, 4); r.modulation(0); r.clear(); int64_t t = p.now() + 100000; bool stopped = false;
    auto hold = [&](int64_t until) { while (p.now() < until && !(stopped = p.stop())) p.until(until - p.now() > 10000 ? p.now() + 10000 : until, false); };
    for (const char* c = text; *c && r.ok && !stopped; c++) {
        int i = *c >= 'A' && *c <= 'Z' ? *c - 'A' : *c >= '0' && *c <= '9' ? *c - '0' + 26 : -1; const char* m = i >= 0 ? L[i] : *c == '/' ? "-..-." : *c == '-' ? "-....-" : "";
        for (; *m && r.ok && !stopped; m++) { const int64_t on = *m == '-' ? 3 * dit : dit; r.packet(int(double(on) / Radio::BIT) - 8, 0, 1); r.synthesizer(); hold(t); if (stopped) break; r.open(go, 4); r.close(); hold(t + on + 2000); r.ready(); if (!p.dio1()) r.off(); r.clear(); t += on + dit; }
        t += 2 * dit;
    }
    r.off(); r.modulation(Radio::SHIFT); r.power(dbm, 0); return !r.ok ? -1 : stopped ? 0 : 1;
}
}
