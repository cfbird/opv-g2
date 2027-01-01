// SPDX-License-Identifier: CERN-OHL-W-2.0
// Opulent Voice: 134 bytes of a frame to the 271 bytes on the air (sync word, then 2144 coded bits)
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
namespace opv {
constexpr int FRAME = 134, AIR = 271, BITS = AIR * 8;
constexpr uint32_t SYNC = 0x02B8DB;
inline int parity(unsigned x) { return __builtin_parity(x); }
/// A one is the lower tone in Opulent Voice and the upper one in the SX1262, so every bit goes out inverted.
inline void encode(const uint8_t* in, uint8_t* air) {
    uint8_t r[FRAME]; unsigned s = 0xFF;                                    // whitening: x^8 + x^7 + x^5 + x^3 + 1
    for (int i = 0; i < FRAME; i++) { uint8_t w = 0; for (int b = 0; b < 8; b++) { w = uint8_t(w << 1 | (s >> 7 & 1)); s = (s << 1 | ((s >> 7 ^ s >> 6 ^ s >> 4 ^ s >> 2) & 1)) & 0xFF; } r[i] = in[i] ^ w; }
    memset(air, 0, AIR); for (int i = 0; i < 3; i++) air[i] = uint8_t(SYNC >> (16 - 8 * i));
    unsigned q = 0; for (int b = 5; b >= 0; b--) q = q << 1 | (r[0] >> b & 1);     // the code is a ring: it starts with the state it ends with, the last six bits of byte 0
    int k = 0;
    for (int i = FRAME - 1; i >= 0; i--) for (int b = 7; b >= 0; b--) {      // convolutional code 171 / 133, last byte first
        unsigned in1 = r[i] >> b & 1, v = in1 << 6 | q; q = (q << 1 | in1) & 0x3F;
        for (int m : { 0x67, 0x76 }) { if (parity(v & m)) { int p = k % 32 * 67 + k / 32; air[3 + p / 8] |= uint8_t(1 << (p & 7)); } k++; }      // 67 x 32 interleaver
    }
    for (int i = 0; i < AIR; i++) air[i] ^= 0xFF;
}
/// Callsign to 6 bytes, base 40.  False if it cannot be one.
inline bool callsign(const char* c, uint8_t* out) {
    int n = int(strlen(c)); int letters = 0, digits = 0; uint64_t v = 0; if (n < 3 || n > 9) return false;
    for (int i = n - 1; i >= 0; i--) { char x = c[i]; int letter = x >= 'A' && x <= 'Z', digit = x >= '0' && x <= '9', d = letter ? x - 'A' + 1 : digit ? x - '0' + 27 : x == '-' ? 37 : x == '/' ? 38 : -1; if (d < 0) return false; letters += letter; digits += digit; v = v * 40 + unsigned(d); }
    if (!letters || !digits) return false;
    for (int i = 0; i < 6; i++) out[i] = uint8_t(v >> (40 - 8 * i));
    return true;
}
/// And back: at most 9 characters and a zero
inline void station(const uint8_t* in, char* c) { uint64_t v = 0; for (int i = 0; i < 6; i++) v = v << 8 | in[i]; int n = 0; for (; v && n < 9; v /= 40) c[n++] = "?ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/?"[v % 40]; c[n] = 0; }
/// The test frame of ORI's modem (opv-mod -B): station, token, and bytes that count
inline void test(const uint8_t* station, uint32_t number, uint8_t* f) { memcpy(f, station, 6); const uint8_t t[6] = { 0xBB, 0xAA, 0xDD, 0, 0, 0 }; memcpy(f + 6, t, 6); for (int i = 12; i < FRAME; i++) f[i] = uint8_t(number + unsigned(i - 12)); }
}
