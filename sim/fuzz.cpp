// SPDX-License-Identifier: CERN-OHL-W-2.0
// Damaged and senseless frames into what reads them, to be built with -fsanitize=address,undefined; and voice frames there and back
#include <cstdio>
#include <memory>
#include <random>
#include "../firmware/src/hearer.h"
#include "../firmware/src/phone.h"
int main() {
    std::mt19937 g(1); uint8_t id[6], s[opv::SOUND], o[opv::SOUND]; uint32_t n; long there = 0, taken = 0, wrong = 0; char c[10]; opv::callsign("N0CALL", id);
    for (int k = 0; k < 400000; k++) {
        for (auto& x : s) x = k % 3 ? uint8_t(g()) : uint8_t(g() % 3 ? 0 : g());
        auto a = std::make_unique<uint8_t[]>(opv::FRAME); opv::voice(id, uint32_t(k), s, a.get());
        there += opv::sound(a.get(), o, n) && !memcmp(o, s, sizeof s) && n == uint32_t(k);
        for (int i = int(g() % 6) + 1; i--;) a[g() % opv::FRAME] = uint8_t(g() % 4 ? g() : 0);
        if (k % 5 == 0) for (int i = 0; i < opv::FRAME; i++) a[i] = uint8_t(g());
        if (opv::sound(a.get(), o, n)) { taken++; wrong += memcmp(o, s, sizeof s) != 0; } opv::station(a.get(), c);
    }
    printf("%ld of 400000 voice frames there and back; of the damaged ones %ld taken, %ld with other sound\n", there, taken, wrong);
    auto h = std::make_unique<opv::Hearer>(); long out = 0; uint8_t b[opv::Hearer::BLOCK]; for (int k = 0; k < 3000; k++) { const int kind = k / 100 % 6; for (int i = 0; i < opv::Hearer::BLOCK; i++) b[i] = kind == 0 ? 0 : kind == 1 ? 0xFF : kind == 2 ? 0x1B : kind == 3 ? uint8_t(g()) : kind == 4 ? uint8_t(i * 37) : uint8_t(g() % 7 ? i / 50 * 85 : g()); h->block(b, [&](const uint8_t*) { out++; }); }
    printf("%ld frames out of a minute of senseless samples\n", out); return there != 400000;
}
