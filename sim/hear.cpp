// SPDX-License-Identifier: CERN-OHL-W-2.0
// The G2's receiver (hearer.h) on a computer.   hear FILE.signs   prints the frames in hex, and what it counted on stderr
#include <cstdio>
#include <memory>
#include <vector>
#include "../firmware/src/hearer.h"
int main(int c, char** v) {
    FILE* f = c > 1 ? fopen(v[1], "rb") : stdin; if (!f) return 1; auto h = std::make_unique<opv::Hearer>(); std::vector<uint8_t> b(opv::Hearer::BLOCK);
    auto out = [](const uint8_t* x) { for (int i = 0; i < opv::FRAME; i++) printf("%02X", x[i]); puts(""); };
    while (fread(b.data(), 1, b.size(), f) == b.size()) h->block(b.data(), out);
    auto& k = h->counts; fprintf(stderr, "blocks %u found %u starts %u syncs %u tries %u frames %u offset %.0f Hz, %zu bytes of memory\n", k.blocks, k.found, k.starts, k.syncs, k.tries, k.frames, h->offset, sizeof(opv::Hearer));
}
