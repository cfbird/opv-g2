// SPDX-License-Identifier: CERN-OHL-W-2.0
// What has once fooled the G2's receiver (hearer.h), each with the input that did it
#include <cstdio>
#include <cmath>
#include <memory>
#include <random>
#include <vector>
#include "../firmware/src/hearer.h"
static int bad = 0; static void want(bool ok, const char* what, double a = 0, double b = 0) { printf("%s %s (%g, %g)\n", ok ? "ok   " : "WRONG", what, a, b); bad += !ok; }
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
struct Out { int good = 0, wrong = 0; opv::Hearer::Counts c; };
static Out hear(Air& a, const std::vector<std::vector<uint8_t>>& F) {
    a.silence(40000); auto h = std::make_unique<opv::Hearer>(); Out o; auto f = [&](const uint8_t* x) { bool ok = false; for (auto& y : F) ok |= !memcmp(x, y.data(), 134); ok ? o.good++ : o.wrong++; };
    for (size_t i = 0; i + opv::Hearer::BLOCK <= a.b.size(); i += opv::Hearer::BLOCK) h->block(&a.b[i], f);
    o.c = h->counts; return o;
}
int main() {
    auto d = std::make_unique<opv::Decoder>(); static int8_t r[4096]; uint8_t o[134]; std::mt19937 g(3);
    want(!d->run(r, 4095, 0, o), "all zeros are no frame", d->agreement); r[2143] = -1; want(!d->run(r, 4095, 0, o), "nor is a single bit", d->agreement);
    for (int i = 0; i < 800; i++) r[i] = int8_t(g() & 1 ? 40 : -40);
    want(!d->run(r, 4095, 0, o), "nor 800 of 2144", d->agreement);
    std::vector<std::vector<uint8_t>> F; for (int k = 0; k < 20; k++) { std::vector<uint8_t> f(134); for (auto& x : f) x = uint8_t(g()); F.push_back(f); }
    // a sync word 380 symbols before the first frame, and the frame read 128 symbols too early fits nearly as well
    int first = 0, good = 0, wrong = 0; const int R = 60;
    for (int k = 0; k < R; k++) {
        Air a; a.g.seed(unsigned(k)); a.silence(30000 + int(g() % 8000)); std::vector<int> b; for (int i = 0; i < 900; i++) b.push_back(int(g() & 1));
        for (int at : { 380, 128 }) for (int i = 0; i < 24; i++) b[size_t(900 - at + i)] = !(0x02B8DB >> (23 - i) & 1);
        for (int n = 0; n < 5; n++) frame(b, F[size_t(n)].data());
        a.msk(b); Out x = hear(a, F); good += x.good; wrong += x.wrong; first += x.good == 5;
    }
    want(good >= R * 5 * 97 / 100 && !wrong, "false sync words 380 and 128 before the first: frames right of 300, wrong", good, wrong); printf("      all five frames in %d of %d\n", first, R);
    for (double ppm : { -100., 100., 200. }) { Air a; a.silence(30000); std::vector<int> b; for (auto& f : F) frame(b, f.data()); a.msk(b, ppm); Out x = hear(a, F); if (ppm < 150) want(x.good >= 19 && !x.wrong, "clock wrong, ppm; right of 20", ppm, x.good); else want(!x.wrong, "clock further off than it can follow, ppm: nothing wrong comes out", ppm, x.wrong); printf("      %u starts in %u blocks\n", x.c.starts, x.c.blocks); }
    for (double noise : { 0., .001, 3. }) { Air a; a.silence(20000); for (int k = 0; k < 20; k++) for (int i = 0; i < 20000; i++) { a.ph += 2 * M_PI * 25000 / 400000; a.one(std::cos(a.ph) + (k & 1) * noise * a.N(a.g), .2); } std::vector<int> b; for (auto& f : F) frame(b, f.data()); a.msk(b); Out x = hear(a, F); want(x.good >= 19 && !x.wrong, "after a jumping level: right of 20, wrong", x.good, x.wrong); }
    puts(bad ? "WRONG" : "all right"); return bad > 0;
}
