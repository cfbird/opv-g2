// SPDX-License-Identifier: CERN-OHL-W-2.0
// Opulent Voice as the chip's one-bit samples would show it
#pragma once
#include <cmath>
#include <random>
#include <vector>
#include "../firmware/src/frame.h"
// MSK at 400 kS/s, 25 kHz above the middle as in the chip, one-bit samples, with a little noise.  The bits are those for the chip: a one is the upper tone
struct Air {
    std::vector<uint8_t> b; std::mt19937 g { 7 }; std::normal_distribution<double> N; double ph = .3, t = 0; int n = 0; uint8_t v = 0;
    void one(double re, double im) { v = uint8_t(v | (re > 0) << (2 * n) | (im > 0) << (2 * n + 1)); if (++n == 4) { b.push_back(v); v = 0; n = 0; } }
    void msk(const std::vector<int>& bits, double ppm = 0, double noise = .25) {
        const double rate = 54200 * (1 + ppm * 1e-6) / 400000; double turned = 0; size_t k = 0;                        // turned: quarter turns of the bits before this one
        for (t = 0; (k = size_t(t)) < bits.size();) { const double s = bits[k] ? 1 : -1, p = ph + M_PI / 2 * (turned + s * (t - double(k))); one(std::cos(p) + noise * N(g), std::sin(p) + noise * N(g)); ph += 2 * M_PI * 25500 / 400000; t += rate; if (size_t(t) != k) turned += s; }
    }
    void silence(int samples) { for (int i = 0; i < samples; i++) one(N(g), N(g)); }
};
static void frame(std::vector<int>& bits, const uint8_t* f) { uint8_t a[271]; opv::encode(f, a); for (int i = 0; i < 2168; i++) bits.push_back(a[i / 8] >> (7 - i % 8) & 1); }
