// SPDX-License-Identifier: CERN-OHL-W-2.0
// The two pins of the SX1262 while it shows its samples, for signs.h on the computer.  Time goes on with every look, about as it does on the ESP32-S3.
#pragma once
#include <functional>
#include <random>
#include <vector>
#include "../firmware/src/signs.h"
struct FakePins {
    std::function<int(int64_t)> iq;                                          // sample number -> bit 0 I, bit 1 Q
    int step; double phase = 0, ppm = 0, lag = .3, reading = 18, other = 14, stall = 0, pause = 0, stops = 1e18, hz = 16e6; int64_t from = 0; bool still = false; uint32_t seed = 1;      // phase: clocks;  lag: MISO after BUSY, processor cycles;  reading: cycles to read the counter;  other: what the loops do besides, between two readings;  stall: chance of a pause of `pause` cycles
    double t = 0; std::minstd_rand g { seed }; std::vector<double> where;      // for the test: at which part of a sample every look was
    double clocks(double at) { return at >= stops ? clocks(stops - 1) : at * hz / 240e6 * (1 + ppm * 1e-6) + phase; }
    double chance() { return double(g()) / 2147483647.; }
    uint32_t one() { t += 1; const double c = clocks(t), d = clocks(t - lag); const bool busy = c - floor(c) < .5, i = d - floor(d) < .5; const int64_t n = int64_t(floor(d / step)); const int v = still ? 0 : iq(n); return uint32_t(busy) << 1 | uint32_t(i ? v & 1 : v >> 1); }
    static constexpr uint32_t PATIENCE = 500; double round = 8; uint32_t miso() { return 1; }     // round: cycles of the loop around three looks, without them
    uint32_t high(uint32_t& a, uint32_t& b, uint32_t& c) { for (uint32_t n = PATIENCE; n; n--) { look(a, b, c); if (a & c & 2) return n; } return 0; }
    uint32_t low(uint32_t& a, uint32_t& b, uint32_t& c) { for (uint32_t n = PATIENCE; n; n--) { look(a, b, c); if (!((a | c) & 2)) return n; } return 0; }
    void look(uint32_t& a, uint32_t& b, uint32_t& c) { a = one(); b = one(); if (log) { const double x = clocks(t - lag) / step; seen = x; } c = one(); t += round; }
    int count() { if (stall > 0 && chance() < stall) t += pause * (.5 + chance()); t += reading * (.7 + .6 * chance()) / 2; const int64_t n = int64_t(floor(clocks(t))) - from; t += reading / 2 + other; return int(n % Signs1<FakePins>::WRAP); }
    uint32_t cycles() { t += 2; return uint32_t(int64_t(t)); }
    std::function<bool()> button; bool stop() { t += 12; if (log) where.push_back(seen - floor(seen)); if (each) each(); return button && button(); }
    std::function<void()> each; bool log = false; double seen = 0;
};
