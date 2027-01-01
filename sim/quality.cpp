// SPDX-License-Identifier: CERN-OHL-W-2.0
#include <cstdio>
#include <cmath>
#include <memory>
#include <random>
#include <vector>
#include <algorithm>
#include "../firmware/src/hearer.h"
// How well do the soft bits agree with the nearest codeword (Decoder::agreement): noise, the right place, the best place beside it?
int main() {
    std::mt19937 g(4); std::normal_distribution<float> N; auto dec = std::make_unique<opv::Decoder>(); static int8_t r[8192]; uint8_t o[134];
    auto q = [&](uint32_t from, bool& same, const uint8_t* want) { dec->run(r, 8191, from, o); same = want && !memcmp(o, want, 134); return double(dec->agreement); };
    auto show = [](const char* n, std::vector<double> v) { if (v.empty()) { printf("%-44s none\n", n); return; } std::sort(v.begin(), v.end()); auto p = [&](double a) { return v[size_t(a * double(v.size() - 1))]; }; printf("%-44s n %6zu  min %.3f  1%% %.3f  50%% %.3f  99%% %.3f  max %.3f\n", n, v.size(), v[0], p(.01), p(.5), p(.99), v.back()); };
    std::vector<double> v; for (int k = 0; k < 6000; k++) { for (int i = 0; i < 3000; i++) r[i] = int8_t(std::clamp(N(g) * 40.f, -127.f, 127.f)); bool s; v.push_back(q(0, s, nullptr)); } show("noise", v);
    for (double es : { 1.5, 3., 5., 12. }) { std::vector<double> right, wrong, beside; for (int k = 0; k < 1500; k++) {
        std::vector<int> b; std::vector<std::vector<uint8_t>> F; for (int n = 0; n < 3; n++) { uint8_t f[134], a[271]; if (n == 1 || k % 2) for (auto& x : f) x = uint8_t(g()); else memset(f, 0, 134); opv::encode(f, a); F.push_back({ f, f + 134 }); for (int i = 0; i < 2168; i++) b.push_back(a[i / 8] >> (7 - i % 8) & 1); }
        // MSK seen at the boundaries: d = +-1 plus noise, soft bit = product by min
        float s = float(std::sqrt(.5 / std::pow(10, es / 10))); std::vector<float> d(b.size() + 1); int st = 1; for (size_t i = 0; i <= b.size(); i++) { d[i] = float(st) + s * N(g); if (i < b.size()) st *= b[i] ? 1 : -1; }
        for (size_t i = 0; i < b.size() && i < 8192; i++) { float m = std::min(std::fabs(d[i]), std::fabs(d[i + 1])); r[i] = int8_t(std::clamp(((d[i] >= 0) == (d[i + 1] >= 0) ? m : -m) * 48, -127.f, 127.f)); }
        bool same; double x = q(2168 + 24, same, F[1].data()); (same ? right : wrong).push_back(x); double best = 0; for (int e = -304; e <= 304; e += 8) if (e) best = std::max(best, q(uint32_t(2168 + 24 + e), same, nullptr)); if (k < 100) beside.push_back(best); }
        printf("Es/N0 %.1f dB\n", es); show("  right place, frame right", right); show("  right place, some bits wrong", wrong); show("  the best place 8 to 304 beside it", beside); }
}
