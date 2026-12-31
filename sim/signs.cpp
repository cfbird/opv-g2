// SPDX-License-Identifier: CERN-OHL-W-2.0
// signs.h against simulated pins: every sample there, none moved, and late ones noticed
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include "pins.h"
int bad = 0; void report(const std::string& s, bool ok) { printf("%s %s\n", ok ? "ok   " : "WRONG", s.c_str()); bad += !ok; }
int pattern(int64_t n) { uint64_t x = uint64_t(n) * 0x9E3779B97F4A7C15ull; x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; return int(x >> 40 & 3); }
struct Got { Signs s; int64_t wrong = 0, shift = -1, first = 0; double lo = 1, hi = 0; };
Got run(FakePins p, uint32_t want, bool taken = true) {
    static std::vector<uint8_t> all; all.assign(want / 4 + 8, 0); std::vector<uint8_t> ring(32768); std::atomic<uint32_t> head { 0 }, tail { 0 }; Got r; p.iq = pattern; p.g.seed(p.seed); p.log = true;
    auto carry = [&] { uint32_t h = head, t = tail; if (h - t < 4096 && h * 4 < want) return; for (; t != h; t++) if (t < all.size()) all[t] = ring[t % ring.size()]; tail = t; }; if (taken) p.each = carry;
    Signs1<FakePins>(p, r.s).run(ring.data(), uint32_t(ring.size()), head, tail, want, p.step); if (taken) { uint32_t t = tail; for (; t != head; t++) if (t < all.size()) all[t] = ring[t % ring.size()]; }
    auto bit = [&](uint32_t n) { return all[n / 4] >> 2 * (n % 4) & 3; };
    for (int64_t d = 0; d < 80000 && r.shift < 0 && r.s.samples > 64; d++) { int same = 0; for (uint32_t k = 0; k < 64; k++) same += bit(k) == pattern(d + k); if (same >= 60) r.shift = d; }
    if (r.shift >= 0) for (uint32_t k = 0; k < r.s.samples; k++) r.wrong += bit(k) != pattern(r.shift + k);
    for (double x : p.where) { r.lo = std::min(r.lo, x); r.hi = std::max(r.hi, x); } return r;
}
std::string text(const Got& r) { char b[300]; snprintf(b, sizeof b, "%u samples, %lld wrong, %u late (worst %u clocks), %u bytes not taken, %u slips, phase %d (%d %%), looked at %.2f to %.2f of a sample%s%s", r.s.samples, (long long)r.wrong, r.s.late, r.s.worst, r.s.full, r.s.slips, r.s.phase, r.s.sure, r.lo, r.hi, r.s.fault ? ", " : "", r.s.fault ? r.s.fault : ""); return b; }
int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    for (int step : { 16, 20, 32, 40, 64 }) {                                // all five filters, each with many phases, clock errors and speeds of the counter's bus
        Got w; int n = 0; bool ok = true; for (double reading : { 8., 18., 30. }) for (int k = 0; k < 24; k++) { FakePins p; p.step = step; p.phase = k * 2.71 + 5; p.ppm = k % 2 ? 40 : -40; p.lag = k % 3 * .7 - .7; p.reading = reading; p.seed = uint32_t(k + 1); Got r = run(p, 40000); ok &= r.shift >= 0 && !r.s.fault && r.s.samples == 40000 && !r.wrong && !r.s.late && !r.s.full && !r.s.slips; if (r.lo < w.lo) w.lo = r.lo; if (r.hi > w.hi) w.hi = r.hi; if (r.wrong || r.s.late || r.s.fault) w = r; n++; }
        char b[160]; snprintf(b, sizeof b, "%d clocks a sample, %d cases: looked at %.2f to %.2f of a sample", step, n, w.lo, w.hi); report(b + (ok ? std::string() : " | " + text(w)), ok);
    }
    // 16 clocks (the 467 kHz filter) leave little room: with 13 cycles a round it already warns, though no sample is wrong
    for (double round : { 7., 8., 9., 10. }) for (int step : { 16, 40 }) { if (step == 16 && round > 9) continue; bool ok = true; uint32_t tries = 0, late = 0; for (int k = 0; k < 40; k++) { FakePins p; p.step = step; p.round = round; p.phase = k * 1.37; p.ppm = 10; p.seed = uint32_t(k + 1); Got r = run(p, 20000); ok &= r.shift >= 0 && !r.wrong && !r.s.late && !r.s.fault; tries = std::max(tries, r.s.tries); late += r.s.late; }
        report(std::to_string(step) + " clocks, " + std::to_string(int(round) + 3) + " cycles for a round of the looking loop: at most " + std::to_string(tries) + " in vain, " + std::to_string(late) + " late", ok); }
    { FakePins p; p.step = 40; p.round = 12; Got r = run(p, 20000); report("15 cycles a round, as long as the clock: it is noticed: " + text(r) + ", tries " + std::to_string(r.s.tries), r.s.tries > 20 || r.s.fault); }
    for (double lag : { -1.5, 0., 1.5 }) { bool ok = true; Got w; for (int k = 0; k < 20; k++) { FakePins p; p.step = 40; p.lag = lag; p.phase = k * 1.37; p.seed = uint32_t(k + 1); Got r = run(p, 20000); ok &= lag == 0 ? r.s.before + r.s.after < 10 && !r.wrong : lag < 0 ? r.s.after > 30 && r.s.after > r.s.before : r.s.before > 40 && r.s.before > r.s.after; w = r; } report("MISO " + std::string(lag < 0 ? "1.5 cycles ahead of" : lag > 0 ? "1.5 cycles behind" : "together with") + " BUSY: before " + std::to_string(w.s.before) + ", after " + std::to_string(w.s.after) + "; " + std::to_string(w.wrong) + " of 20000 wrong", ok); }
    { FakePins p; p.step = 40; p.ppm = 20; Got r = run(p, 12000000); report("30 s at 400,000 samples a second: " + text(r), r.shift >= 0 && r.s.samples == 12000000 && !r.wrong && !r.s.late && !r.s.slips); }
    { FakePins p; p.step = 40; p.stall = 1e-4; p.pause = 1500; Got r = run(p, 400000); report("pauses of 3 to 9 us: noticed, and nothing moves: " + text(r), r.shift >= 0 && r.s.late > 20 && r.wrong > 0 && r.wrong <= r.s.late && !r.s.slips); }
    { FakePins p; p.step = 40; p.stall = 1e-6; p.pause = 500000; Got r = run(p, 4000000); report("pauses of 1 to 3 ms (impossible with the interrupts off) are noticed too: " + text(r), r.s.slips > 0); }
    { FakePins p; p.step = 40; Got r = run(p, 400000, false); report("nobody takes the bytes: " + text(r), r.s.full == 100000 - 32768); }
    { FakePins p; p.step = 40; p.stops = 1; Got r = run(p, 4000); report("no clock: " + text(r), r.s.fault && !r.s.samples); }
    { FakePins p; p.step = 40; p.stops = 60e6; Got r = run(p, 400000); report("the clock stops: " + text(r), r.s.fault && r.s.samples > 1000 && r.s.samples < 400000); }
    { FakePins p; p.step = 40; p.hz = 32e6; Got r = run(p, 4000); report("a clock of 32 MHz: " + text(r), r.s.fault); }
    { FakePins p; p.step = 40; p.still = true; Got r = run(p, 4000); report("MISO without a signal: " + text(r), r.s.fault && !r.s.samples); }
    { FakePins p; p.step = 40; int k = 0; p.button = [&k] { return ++k > 500; }; Got r = run(p, 400000); report("the button: " + text(r), r.shift >= 0 && r.s.samples == 2004 && !r.wrong); }
    puts(bad ? "WRONG" : "all right"); return bad > 0;
}
