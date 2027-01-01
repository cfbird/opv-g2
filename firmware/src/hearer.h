// SPDX-License-Identifier: CERN-OHL-W-2.0
// Opulent Voice from one-bit I/Q: 400,000 samples a second go in, four to a byte as signs.h packs them, with the station 25 kHz above the middle; frames of 134 bytes come out.
// Runs on the ESP32-S3 and on a computer.  Three steps: a filter that takes whole bytes through tables; carrier and symbol clock, found with a Fourier transform and then followed; the frame decoder (sync word, Viterbi, whitening).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "frame.h"
namespace opv {
struct Cx { float r, i; };
inline Cx operator*(Cx a, Cx b) { return { a.r * b.r - a.i * b.i, a.r * b.i + a.i * b.r }; }
/// The frame decoder: soft bits in the order of the air (positive: zero, the upper tone) to 134 bytes
class Decoder {
public:
    static constexpr int CODED = 2144, STEPS = FRAME * 8, EXTRA = 48;        // the code is a ring; the decoder starts this many steps early and ends as many late
    float agreement = 0;                                                     // of the soft bits with the nearest codeword: noise gets 0.80 to 0.83, frames without an error 0.88 to 1, the best wrong place beside a frame always less than the right one (sim/quality.cpp)
    static constexpr float ENOUGH = .87f;
    Decoder() {
        for (int t = 0, row = 64, col = 0; t < 2 * (STEPS + EXTRA); t++) { if (t < CODED) place[t] = uint16_t((67 * col + row) ^ 7); if (++col == 32) { col = 0; if (++row == 67) row = 0; } }
        unsigned l = 0xFF; for (int i = 0; i < FRAME; i++) { uint8_t w = 0; for (int b = 0; b < 8; b++) { w = uint8_t(w << 1 | (l >> 7 & 1)); l = (l << 1 | ((l >> 7 ^ l >> 6 ^ l >> 4 ^ l >> 2) & 1)) & 0xFF; } white[i] = w; }
        for (int s = 0; s < 32; s++) kind[s] = uint8_t(parity(unsigned(s) << 1 & 0x4F) << 1 | parity(unsigned(s) << 1 & 0x6D));      // the two code bits on the way from state s with a zero
    }
    /// ring: soft bits, its size a power of 2;  from: where the 2144 bits after the sync word begin.  True if it is a frame
    bool run(const int8_t* ring, uint32_t mask, uint32_t from, uint8_t* out) {
        int sum = 0, said = 0; for (int i = 0; i < CODED; i++) { const int x = ring[(from + uint32_t(i)) & mask]; sum += std::abs(x); said += x != 0; }
        if (said < CODED * 3 / 4) { agreement = 0; return false; }              // zeros would pass for a frame of ones
        const int scale = (7504 << 14) / std::max(sum, CODED); uint8_t three[256]; for (int x = -128; x < 128; x++) three[x + 128] = uint8_t(std::clamp(((4 << 14) - x * scale) >> 14, 0, 7));      // three bits: 0 a sure zero, 7 a sure one
        uint16_t m[2][64] = {}; int total = 0;
        for (int t = 0; t < TOTAL; t++) {
            const int k = 2 * (t % STEPS), a = three[ring[(from + place[k]) & mask] + 128], b = three[ring[(from + place[k + 1]) & mask] + 128]; total += std::abs(2 * a - 7) + std::abs(2 * b - 7);
            const uint32_t cost[4] = { uint32_t(a + b), uint32_t(a + 7 - b), uint32_t(7 - a + b), uint32_t(14 - a - b) }; const uint16_t* o = m[t & 1]; uint16_t* n = m[~t & 1]; const uint8_t* g = kind; uint32_t lo = 0, hi = 0;
            for (int half = 0; half < 2; half++) { hi = lo; lo = 0;          // states s and s + 32 lead to 2s and 2s + 1; both generators have their first and last bit set, so the other three ways cost the same or the opposite.  The upper half of the states comes first
                o = m[t & 1] + (half ? 0 : 16); n = m[~t & 1] + (half ? 0 : 32); g = kind + (half ? 0 : 16);
                for (int s = 0; s < 16; s++) {
                    const uint32_t c = cost[*g++], d = 14 - c, p = o[0], q = o[32]; o++; const uint32_t w = p + c, x = q + d, y = p + d, z = q + c; lo >>= 2;
                    if (x < w) { n[0] = uint16_t(x); lo |= 1u << 30; } else n[0] = uint16_t(w);
                    if (z < y) { n[1] = uint16_t(z); lo |= 1u << 31; } else n[1] = uint16_t(y);
                    n += 2;
                }
            }
            back[t][0] = lo; back[t][1] = hi;
        }
        const uint16_t* e = m[TOTAL & 1]; unsigned s = unsigned(std::min_element(e, e + 64) - e); const int metric = e[s]; uint8_t r = 0; agreement = float(14 * TOTAL - 2 * metric) / float(total);
        for (int t = TOTAL - 1; t >= EXTRA; t--) { const unsigned bit = s & 1; s = s >> 1 | (back[t][s >> 5] >> (s & 31) & 1) << 5; if (t >= STEPS + EXTRA) continue; const int k = STEPS + EXTRA - 1 - t; r = uint8_t(r | bit << (k & 7)); if ((k & 7) == 7) { out[k >> 3] = r; r = 0; } }
        for (int i = 0; i < FRAME; i++) out[i] ^= white[i];
        return agreement >= ENOUGH;
    }
private:
    static constexpr int TOTAL = STEPS + 2 * EXTRA;
    uint16_t place[CODED]; uint8_t white[FRAME], kind[32]; uint32_t back[TOTAL][2];
};
class Hearer {
public:
    static constexpr int RATE = 400000, BLOCK = 2000;                        // bytes: 20 ms
    struct Counts { uint32_t blocks = 0, found = 0, starts = 0, syncs = 0, tries = 0, frames = 0; } counts;
    uint32_t (*tick)() = nullptr; struct Cost { uint32_t search = 0, filter = 0, symbols = 0, decode = 0; } cost;      // the time each part took for the last block, if tick is a clock
    float offset = 0, level = 0;                                             // the station's distance from its frequency in Hz; how much of the received power is the station's, 0 to 1
    Hearer() {
        // the filter: a windowed sine of 32 taps, 48 kHz to either side, and with it the turn by 25 kHz.  A byte is a quarter of a turn, that is done in filter()
        float h[TAPS], sum = 0; for (int i = 0; i < TAPS; i++) { const float x = float(i) - (TAPS - 1) / 2.f, w = .5f + .5f * std::cos(2 * Pi * x / (TAPS + 1)); h[i] = w * std::sin(2 * Pi * .12f * x) / (Pi * x); sum += std::fabs(h[i]); }
        for (float& x : h) x *= 22000 / sum;
        for (int half = 0; half < 2; half++) for (int k = 0; k <= TAPS / 4; k++) for (int b = 0; b < 256; b++) {
            Cx s { 0, 0 }; for (int i = 0; i < 4; i++) { const int l = 4 * k + (half ? 1 : 3) - i; if (l < 0 || l >= TAPS) continue; const float a = Pi * (float(k) / 2 - float(i) / 8); const Cx x { b >> 2 * i & 1 ? h[l] : -h[l], b >> 2 * i & 2 ? h[l] : -h[l] }, y = x * Cx { std::cos(a), std::sin(a) }; s.r += y.r; s.i += y.i; }
            const int32_t v = int32_t(std::lround(s.r)) * 65536 + int32_t(std::lround(s.i)); if (half) table2[k][b] = v; else if (k < TAPS / 4) table[k][b] = v;
        }
        // one symbol seen through a cosine and a sine of a quarter turn: their sum and difference are the two tones.  Between the samples (1.845 to a symbol) a windowed sine interpolates; 64 places
        for (int p = 0; p < PLACES; p++) for (int i = 0; i < REACH; i++) {
            float c = 0, s = 0; const float at = float(i - REACH / 2 + 1) - (float(p) + .5f) / PLACES;      // this sample's place, seen from the middle of the symbol
            for (int j = 0; j < 32; j++) { const float t = ((float(j) + .5f) / 32 - .5f) * SYMBOL, d = at - t, w = std::fabs(d) < 3.2f ? .5f + .5f * std::cos(Pi * d / 3.2f) : 0, g = (std::fabs(d) < 1e-3f ? 1 : std::sin(Pi * d) / (Pi * d)) * w / 32; c += g * std::cos(Pi / 2 * t / SYMBOL); s += g * std::sin(Pi / 2 * t / SYMBOL); }
            cosine[p][i] = c; sine[p][i] = s;
        }
        for (int i = 0; i < N / 4; i++) turn[i] = { std::cos(2 * Pi * float(i) / N), -std::sin(2 * Pi * float(i) / N) };
    }
    /// The next BLOCK bytes.  f(const uint8_t* frame) is called for every frame
    template <class F> void block(const uint8_t* b, F&& f) {
        memmove(bytes, bytes + BLOCK, KEEP); memcpy(bytes + KEEP, b, BLOCK); counts.blocks++;      // the block before stays, and a little more for the filter
        cost = {}; const bool before = locked; if (!locked) search();
        catch_up(f); if (before && !tracking) { search(); if (tracking) catch_up(f); }      // the station has gone: has another one come?
    }
    /// The samples to come do not follow the last ones
    void restart() { tracking = locked = fresh = false; memset(bytes, 0x1B, sizeof bytes); }
private:
    static constexpr float Pi = 3.14159265f, SYMBOL = 100000.f / 54200;      // samples to a symbol after the filter, which gives one for every byte
    static constexpr int TAPS = 32, KEEP = 32 + BLOCK, REACH = 8, PLACES = 64, N = 4096, SOFT = 4096, PIECE = BLOCK / 5;
    int32_t table[TAPS / 4][256], table2[TAPS / 4 + 1][256]; float cosine[PLACES][REACH], sine[PLACES][REACH]; Cx turn[N / 4], a[N]; uint8_t bytes[KEEP + BLOCK] = {}; Decoder dec;
    uint32_t time() const { return tick ? tick() : 0; }
    static Cx open(int32_t v) { const int32_t i = int16_t(v); return { float((v - i) >> 16), float(i) }; }
    Cx filter(const uint8_t* p) const { return open(table[0][p[0]] + table[1][p[-1]] + table[2][p[-2]] + table[3][p[-3]] + table[4][p[-4]] + table[5][p[-5]] + table[6][p[-6]] + table[7][p[-7]]); }      // at the last sample of byte p
    Cx filter2(const uint8_t* p) const { return open(table2[0][p[0]] + table2[1][p[-1]] + table2[2][p[-2]] + table2[3][p[-3]] + table2[4][p[-4]] + table2[5][p[-5]] + table2[6][p[-6]] + table2[7][p[-7]] + table2[8][p[-8]]); }      // two samples earlier
    // ---- Is there a station?  Squared, minimum shift keying has two lines, half the symbol rate above and below twice the carrier; their distance in phase is the symbol clock.
    void transform() {                                                       // radix 4, results in digit-reversed order
        for (int n = N, step = 1; n > 1; n >>= 2, step <<= 2) { const int q = n / 4;
            for (int k = 0; k < q; k++) { const Cx w1 = turn[k * step], w2 = w1 * w1, w3 = w1 * w2;
                for (Cx* x = a + k; x < a + N; x += n) { const Cx s = { x[0].r + x[2 * q].r, x[0].i + x[2 * q].i }, d = { x[0].r - x[2 * q].r, x[0].i - x[2 * q].i }, u = { x[q].r + x[3 * q].r, x[q].i + x[3 * q].i }, v = { x[q].r - x[3 * q].r, x[q].i - x[3 * q].i };
                    x[0] = { s.r + u.r, s.i + u.i }; x[q] = Cx { d.r + v.i, d.i - v.r } * w1; x[2 * q] = Cx { s.r - u.r, s.i - u.i } * w2; x[3 * q] = Cx { d.r - v.i, d.i + v.r } * w3; } } }
    }
    static int digits(int k) { k &= N - 1; int r = 0; for (int i = 0; i < 6; i++) { r = r << 2 | (k & 3); k >>= 2; } return r; }
    static float power(Cx x) { return x.r * x.r + x.i * x.i; }
    struct Clock { const Hearer& h; uint32_t& sum, t; Clock(const Hearer& x, uint32_t& s) : h(x), sum(s), t(x.time()) {} ~Clock() { sum += h.time() - t; } };
    void search() {
        const Clock clock(*this, cost.search); float all = 0; const uint8_t* p = bytes + KEEP;
        for (int n = 0; n < BLOCK; n++) for (int half = 1; half >= 0; half--) { const Cx x = half ? filter2(p + n) : filter(p + n); float g = n & 1 ? -1e-6f : 1e-6f; const Cx y { g * (x.r * x.r - x.i * x.i), 2 * g * x.r * x.i }; a[2 * n + 1 - half] = y; all += power(y); }
        for (int i = 2 * BLOCK; i < N; i++) a[i] = { 0, 0 };
        transform(); static constexpr float WIDTH = 2.f * RATE / 4 / N;        // 48.8 Hz of the squared signal
        constexpr int LINE = 555, SPAN = 205;                                // 27.1 kHz; 5 kHz of the station to either side
        int k = 0; float best = -1; for (int i = -SPAN; i <= SPAN; i++) { const float v = power(a[digits(LINE + i)]) + power(a[digits(i - LINE)]); if (v > best) { best = v; k = i; } }
        const Cx A = a[digits(LINE + k)], B = a[digits(k - LINE)]; strength = best / (all + 1e-20f); const bool found = best > 22 * all && std::min(power(A), power(B)) > 5 * all; if (!found) { if (!tracking) level = 0; return; }
        counts.found++;
        auto at = [&](int i) { return std::sqrt(power(a[digits(LINE + i)]) + power(a[digits(i - LINE)])); }; const float l = at(k - 1), c = std::sqrt(best), r = at(k + 1), fine = r > l ? r / (r + c) : -l / (l + c);      // between two bins, from their ratio
        const float twice = (float(k) + fine) * WIDTH, hz = twice / 2;
        // boundaries between symbols are where both lines have the same phase; places in units of the filter's samples from the block's first
        const float t0 = std::atan2(B.i * A.r - B.r * A.i, B.r * A.r + B.i * A.i) / (2 * Pi) * SYMBOL;
        const float off = tracking ? std::remainder(t0 - .5f - (place + SYMBOL / 2), SYMBOL) : 0; if (tracking && std::fabs(hz - offset) < 60 && std::fabs(off) < SYMBOL / 6 && strength < 1.3f * first) return;
        const bool back = !tracking || strength >= 1.3f * first;             // much clearer than at the first time: then only a part of that block had the station in it, and the phase calculated from it was poor.  Otherwise it is another station, or something that is none: not back then, for that takes time, and some signals would ask for it in every block
        first = strength;
        // the upper line's phase there is twice the carrier's
        const float w = 2 * Pi * (float(LINE + k) + fine) / N, two = std::atan2(A.i, A.r) - Pi * fine * float(2 * BLOCK) / N + w * 2 * t0; begin(hz, t0 - .5f + SYMBOL / 2, two / 2 - 2 * Pi * hz / 100000 * (t0 - .5f), back);
    }
    float strength = 0, first = 0;
    // ---- Following it
    template <class F> void catch_up(F&& f) { if (fresh && earlier) follow(bytes + KEEP - BLOCK, f); if (tracking) follow(bytes + KEEP, f); }      // a transmission may have begun in the block before, too weak or too short there to be noticed
    bool tracking = false, locked = false; Cx osc { 1, 0 }, spin { 1, 0 }, w { 1, 0 }; float place = 0, drift = 0, size = 0, one = 1; Cx C1 { 0, 0 }, S1 { 0, 0 }; float d1 = 0, p1 = 0; Cx v[REACH + PIECE]; bool fresh = false, earlier = false;
    int8_t soft[SOFT] = {}; uint32_t ns = 0, hard = 0, began = 0, next = 0; int miss = 0; uint32_t cand[16]; int nc = 0;
    void begin(float hz, float centre, float phase, bool back) {
        tracking = true; locked = false; counts.starts++; offset = hz; osc = { 1, 0 }; const float a = -2 * Pi * hz / 100000; spin = { std::sin(a), -std::cos(a) };      // with the quarter turn back for every byte
        drift = 0; size = 0; fresh = true; nc = 0; miss = 0; hard = 0; began = ns;
        // all that was measured in this block; now to the first symbol in it, or in the block before it
        earlier = back; if (back) { centre += BLOCK; phase += a * BLOCK; } const float n = std::floor(centre / SYMBOL); place = centre - n * SYMBOL; start = std::remainder(phase - std::remainder(n, 4.f) * Pi / 2, 2 * Pi); d1 = p1 = 0; C1 = S1 = { 0, 0 };
    }
    float start = 0;
    template <class F> void follow(const uint8_t* p, F&& f) {
        if (fresh) for (int i = 0; i < REACH; i++) v[PIECE + i] = { 0, 0 };
        if (fresh) { fresh = false; w = { std::cos(-start), std::sin(-start) }; }
        for (const uint8_t* end = p + BLOCK; p < end; p += PIECE) {
            const uint32_t t = time(); memmove(v, v + PIECE, REACH * sizeof(Cx)); Cx o = osc; const Cx s = spin;
            for (int n = 0; n < PIECE; n++) { v[REACH + n] = filter(p + n) * o; o = o * s; }
            const float g = 1.5f - .5f * power(o); osc = { o.r * g, o.i * g }; const uint32_t t2 = time(), d = cost.decode; cost.filter += t2 - t;
            while (place < PIECE - REACH / 2) { symbol(f); if (!tracking) return; }
            place -= PIECE; cost.symbols += time() - t2 - (cost.decode - d);
        }
    }
    template <class F> void symbol(F&& f) {
        const int fine = int((place + REACH) * PLACES), n = (fine >> 6) - REACH, q = fine & (PLACES - 1); const Cx* x = v + REACH + n - REACH / 2 + 1; const float *c = cosine[q], *s = sine[q]; Cx C { 0, 0 }, S { 0, 0 };
        static_assert(REACH == 8 && PLACES == 64); for (int i = 0; i < REACH; i += 2) { const float a = c[i], b = s[i], r = x[i].r, j = x[i].i, e = c[i + 1], g = s[i + 1], k = x[i + 1].r, l = x[i + 1].i; C.r += a * r; C.i += a * j; S.r += b * r; S.i += b * j; C.r += e * k; C.i += e * l; S.r += g * k; S.i += g * l; }
        C = C * w; S = S * w;                                                // the carrier's phase is taken out, and a quarter turn for every symbol
        // d: the phase at the boundary before this symbol, +1 or -1 times the size.  The half before it lies in the last symbol, the half after it in this one
        const float d = p1 + C.r - S.r; p1 = C.i + S.i; const float m = std::min(std::fabs(d), std::fabs(d1)); const bool up = (d >= 0) == (d1 >= 0);      // same sign: the last symbol was the upper tone
        size = size == 0 ? std::fabs(d) + 1 : std::max(size + (std::fabs(d) - size) * (1.f / 64), 1.f); const float near = size * one; one = near > .5f && near < 1.5f ? one * (2 - near) : 1 / size;      // one: its reciprocal, followed by Newton's rule, which spares a division, but only near the right value
        // what was the last symbol's phase?  Its tone is known now
        const float y = up ? C1.i - S1.r - (C1.r + S1.i) : C1.i + S1.r + (C1.r - S1.i), e = std::clamp((d1 >= 0 ? y : -y) * one * .7071f, -1.f, 1.f);
        drift += e * 2e-5f; const float t = drift + e * .0046f; const Cx r { -t, -1 }; w = w * r; const float g = 1.5f - .5f * power(w); w = { w.r * g, w.i * g };       // a quarter turn back, and a little
        place += SYMBOL - (up ? e : -e) * .0046f * 2 / Pi * SYMBOL; C1 = C; S1 = S; d1 = d;
        const int b = int(std::min(m * one * 48, 127.f)); put(int8_t(up ? b : -b), f);
    }
    // ---- Frames
    bool decode(uint32_t from, uint8_t* o) { const uint32_t t = time(); counts.tries++; const bool good = dec.run(soft, SOFT - 1, from, o); cost.decode += time() - t; return good; }
    // How well does the sync word fit just before here?  -1 to 1
    float sync(uint32_t at) const { int c = 0, all = 0; for (uint32_t i = 0; i < 24; i++) { const int y = soft[(at - 24 + i) & (SOFT - 1)]; c += SYNC >> (23 - i) & 1 ? -y : y; all += std::abs(y); } return all ? float(c) / float(all) : 0; }
    static constexpr uint32_t BESIDE = 304;                                  // a frame read 8 to 304 symbols beside its place is nearly a codeword too, because the interleaver and the code hardly notice
    template <class F> void put(int8_t x, F&& f) {
        soft[ns++ & (SOFT - 1)] = x; hard = (hard << 1 | (x < 0)) & 0xFFFFFF; uint8_t o[FRAME];
        if (locked) {
            if (ns != next + 2144) return;
            const bool synced = sync(next) >= .7f, good = decode(next, o); miss = synced ? 0 : miss + 1;
            if (good) { counts.frames++; f(static_cast<const uint8_t*>(o)); }      // a sync word alone keeps the place, but what came with it is not worth having
            if (synced || (good && miss < 3)) next += BITS; else { locked = tracking = false; nc = 0; }
            return;
        }
        if (ns - began >= 24 && __builtin_popcount(hard ^ SYNC) <= 7 && sync(ns) >= .75f) { counts.syncs++; if (nc < 16) cand[nc++] = ns; }
        if (nc && ns - cand[0] >= 2144 + BESIDE) {                           // the first one, and all that began soon after it: the best one counts
            const uint32_t first = cand[0]; uint32_t at = 0; float best = 0; int k = 0; for (; k < nc && cand[k] - first <= BESIDE; k++) if (decode(cand[k], o) && dec.agreement > best) { best = dec.agreement; at = cand[k]; }
            if (best > 0 && k < nc && cand[k] - at <= BESIDE) cand[--k] = at;      // one more is near enough to be compared with the best
            else if (best > 0) k = nc;
            for (int i = k; i < nc; i++) cand[i - k] = cand[i];
            nc -= k; if (best > 0 && !nc) { decode(at, o); counts.frames++; f(static_cast<const uint8_t*>(o)); locked = true; miss = 0; next = at + BITS; nc = 0; }
        }
        if (!locked && ns - began > uint32_t(nc ? 5 : 3) * BITS) { tracking = false; nc = 0; }      // nothing came of it
    }
};
}
