// SPDX-License-Identifier: CERN-OHL-W-2.0
// The SX1262 as a receiver: one-bit I/Q from two pins.  With 0xE4 in register 0x0587 the chip, in FSK reception, puts a 16 MHz clock on BUSY and the signs of its filtered signal on MISO:
// I while the clock is high, Q while it is low, a new pair every 16 to 64 clocks.  It then answers no commands, and it does not transmit.
// Found by Jefferson Pimenta (https://github.com/jeffersonpimenta/sx1262-re), who also showed the way used here: a counter in the ESP32-S3 counts the clock, so a look that comes too late can spoil its own sample, but never move the later ones.
#pragma once
#include <atomic>
#include <cstdint>
#define SIGNS_INLINE inline __attribute__((always_inline))
struct Signs {
    uint32_t samples = 0, late = 0, worst = 0, full = 0, slips = 0;          // late: looks that may have come after the sample's end;  worst: the latest, in clocks;  full: bytes lost because nobody took them;  slips: the counter went round unseen
    int phase = -1, sure = 0; const char* fault = nullptr;                   // phase: at which clock of a sample the pins change;  sure: per cent of the changes seen there
    uint32_t before = 0, after = 0, tries = 0;                               // of 1000 looks at I, how many saw something else a cycle earlier or later (then MISO lags behind BUSY, or is ahead of it);  the most looks it ever took
};
/// Takes what the chip hears as it comes, 2,000 bytes (20 ms) at a time, on the other core
struct Listening { static constexpr uint32_t BLOCK = 2000; virtual void block(const uint8_t* b) = 0; virtual bool enough() = 0; virtual ~Listening() {} };
/// Pins: high() and low() look at both pins three times in a row until the clock was high (low) all the time, and return how many of PATIENCE tries are left, 0 for none.
/// Four samples to a byte, the first one lowest; of each pair bit 0 is I and bit 1 is Q
template <class Pins> class Signs1 {
public:
    static constexpr int WRAP = 32000;                                       // the counter begins anew here; every sample length has to go into it
    static constexpr uint32_t CYCLES = 15;                                   // of the processor (240 MHz) in one clock
    Pins& p; Signs& s;
    SIGNS_INLINE Signs1(Pins& pins, Signs& signs) : p(pins), s(signs) {}
    /// Ring: its size is a power of 2.  head: bytes put in, tail: bytes taken out by the other core
    SIGNS_INLINE void run(uint8_t* ring, uint32_t size, std::atomic<uint32_t>& head, const std::atomic<uint32_t>& tail, uint32_t want, int step) {
        if (step < 8 || step > 64 || WRAP % step) { s.fault = "no such sample length"; return; }
        if (!clock() || !changes(step)) return;
        int target = p.count(); target = (target / step + 2) * step + (s.phase + step / 2 - 8 + step) % step; while (target >= WRAP) target -= WRAP;      // the middle of a sample, one or two from now.  8: looking takes a few clocks, here and in changes()
        uint32_t byte = 0, h = 0, began = 0;
        for (uint32_t n = 0; n < want; n++) {
            int d; uint32_t tries = 0; while ((d = since(target)) >= WRAP / 2) if (++tries > 100000) { s.fault = "the clock has stopped"; return; }
            const int i = high(), q = low(); if ((i | q) < 0) { s.fault = "the clock has stopped"; return; }
            d = since(target); if (uint32_t(d) > s.worst) s.worst = uint32_t(d); if (d > step / 2 + 3) s.late++;      // asked afterwards: from here on it may already be the next sample
            byte |= uint32_t(i | q << 1) << 2 * (n & 3); target += step; if (target >= WRAP) target -= WRAP;
            if ((n & 3) != 3) continue;
            if (h - tail.load(std::memory_order_acquire) >= size) s.full++; else ring[h & (size - 1)] = uint8_t(byte);
            head.store(++h, std::memory_order_release); byte = 0; s.samples = n + 1; if (p.stop()) return;
            if ((n & 1023) == 1023) {                                        // did it take as long as it should?  A round of the counter is 32,000 clocks, and nothing else would show it
                const uint32_t c = p.cycles(), took = c - began, should = 1024 * uint32_t(step) * CYCLES; if (began && took > should + WRAP * CYCLES / 2) s.slips++; began = c | 1;
            }
        }
    }
private:
    SIGNS_INLINE int since(int target) { int d = p.count() - target; return d < 0 ? d + WRAP : d; }
    // MISO while the clock is high, or low: the middle one of three looks in a row, all within the same half.  -1: that never happens
    SIGNS_INLINE int high() { uint32_t a, b, c; return p.high(a, b, c) ? (b & p.miso() ? 1 : 0) : -1; }
    SIGNS_INLINE int low() { uint32_t a, b, c; return p.low(a, b, c) ? (b & p.miso() ? 1 : 0) : -1; }
    SIGNS_INLINE bool clock() {                                              // 16 MHz, and does the counter begin anew where it should?
        if (high() < 0 || low() < 0) { s.fault = "no clock on BUSY"; return false; }
        const uint32_t t = p.cycles(); int last = p.count(), top = last; uint32_t sum = 0, c;
        do { const int k = p.count(); sum += uint32_t(k < last ? k + WRAP - last : k - last); if (k > top) top = k; last = k; c = p.cycles(); } while (c - t < 1200000);      // 5 ms: 80,000 clocks, two and a half rounds
        if (top >= WRAP) { s.fault = "the counter does not begin anew"; return false; }
        if (sum < 79200 || sum > 80800) { s.fault = "the clock on BUSY is not 16 MHz"; return false; }
        return true;
    }
    SIGNS_INLINE bool changes(int step) {                                    // at which clock of a sample does MISO change?
        uint16_t seen[64]; for (int i = 0; i < 64; i++) seen[i] = 0;
        const uint32_t dat = p.miso(); uint32_t all = 0, early = 0, tardy = 0;
        for (uint32_t k = 0; k < 4000; k++) {
            uint32_t a, b, c; const uint32_t n = p.high(a, b, c); if (!n) { s.fault = "the clock has stopped"; return false; }
            if (Pins::PATIENCE - n > s.tries) s.tries = Pins::PATIENCE - n;
            early += ((a ^ b) & dat) != 0; tardy += ((c ^ b) & dat) != 0;
            const uint32_t t = p.cycles(), pause = k * 7 % 31; while (p.cycles() - t < pause) {}      // never the same rhythm as the clock
        }
        s.before = early / 4; s.after = tardy / 4;
        int last = high(), then = p.count();
        for (uint32_t k = 0; k < 400000 && all < 2000; k++) {                // as short as possible: how well a change can be placed depends on how often this looks
            const int x = high(), now = p.count(); if (x < 0) { s.fault = "the clock has stopped"; return false; }
            int gap = now - then; if (gap < 0) gap += WRAP;
            if (x != last && gap < 12) { seen[now % step]++; all++; }
            last = x; then = now;
        }
        if (all < 200) { s.fault = "MISO does not change"; return false; }
        int best = 0; uint32_t most = 0; for (int i = 0; i < step; i++) { uint32_t v = 0; for (int j = 0; j < 5; j++) v += seen[(i + j) % step]; if (v > most) { most = v; best = i; } }      // five clocks in a row, because the looks are three or four clocks apart
        uint32_t sum = 0; for (int j = 0; j < 5; j++) sum += uint32_t(j) * seen[(best + j) % step];
        s.phase = (best + int((sum + most / 2) / most)) % step; s.sure = int(100 * most / all); return true;      // their average
    }
};
