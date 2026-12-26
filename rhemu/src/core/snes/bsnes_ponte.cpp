// RH-Emu — DSP-1, DSP-2, DSP-4 e ST-0010 do bsnes (GPL 3 ou mais nova, third_party/bsnes-chips/ORIGEM.md), num arquivo só.
#include <cmath>
#include <cstdint>
#include <cstring>

#include "chips.hpp"

#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wparentheses"
#endif

namespace rhemu::snes_chips {
namespace {

using int8 = int8_t;
using int16 = int16_t;
using int32 = int32_t;
using uint8 = uint8_t;
using uint16 = uint16_t;
using uint32 = uint32_t;
using bool8 = uint8_t;
using uint = unsigned;

#define DSP1_CPP
#include "../../../third_party/bsnes-chips/dsp1emu.hpp"
#include "../../../third_party/bsnes-chips/dsp1emu.inc"
#include "../../../third_party/bsnes-chips/dsp2.hpp"
#include "../../../third_party/bsnes-chips/dsp2.inc"
#include "../../../third_party/bsnes-chips/st0010.hpp"
#include "../../../third_party/bsnes-chips/st0010.inc"

namespace d4 {
#define DSP4_CPP
inline uint16 READ_WORD(uint8* a) { return (uint16)(a[0] | a[1] << 8); }
inline uint32 READ_DWORD(uint8* a) { return a[0] | a[1] << 8 | a[2] << 16 | (uint32)a[3] << 24; }
inline void WRITE_WORD(uint8* a, uint16 d) { a[0] = (uint8)d, a[1] = (uint8)(d >> 8); }
#include "../../../third_party/bsnes-chips/dsp4emu.inc"
}  // namespace d4

Dsp1 dsp1;
DSP2 dsp2;
ST0010 st010;

}  // namespace

void nec_ligar(Nec q) {
    switch (q) {
        case Nec::Dsp1: dsp1.reset(); break;
        case Nec::Dsp2: std::memset(static_cast<void*>(&dsp2), 0, sizeof dsp2), dsp2.power(); break;
        case Nec::Dsp4: std::memset(&d4::DSP4_vars, 0, sizeof d4::DSP4_vars), d4::InitDSP4(); break;
        case Nec::St010: st010.power(); break;
    }
}

uint8_t nec_ler(Nec q, uint32_t a) {
    switch (q) {
        case Nec::Dsp1: return a & 1 ? dsp1.getSr() : dsp1.getDr();
        case Nec::Dsp2: return dsp2.read(a, 0);
        case Nec::Dsp4:
            if (a & 1) return 0x80;
            d4::dsp4_address = (uint16)a;
            d4::DSP4GetByte();
            return d4::dsp4_byte;
        case Nec::St010: return st010.read(a, 0);
    }
    return 0;
}

void nec_esc(Nec q, uint32_t a, uint8_t v) {
    switch (q) {
        case Nec::Dsp1: if (!(a & 1)) dsp1.setDr(v); break;
        case Nec::Dsp2: dsp2.write(a, v); break;
        case Nec::Dsp4:
            if (a & 1) break;
            d4::dsp4_address = (uint16)a, d4::dsp4_byte = v;
            d4::DSP4SetByte();
            break;
        case Nec::St010: st010.write(a, v); break;
    }
}

void nec_estado(Nec q, StateHandler* sh) {
    const auto area = [&](void* p, size_t n) { sh_handleByteArray(sh, static_cast<uint8_t*>(p), (int)n); };
    switch (q) {
        case Nec::Dsp1: area(&dsp1, sizeof dsp1); break;
        case Nec::Dsp2: area(&dsp2, sizeof dsp2); break;
        case Nec::Dsp4: area(&d4::DSP4, sizeof d4::DSP4), area(&d4::DSP4_vars, sizeof d4::DSP4_vars); break;
        case Nec::St010: area(st010.ram, sizeof st010.ram); break;
    }
}

}  // namespace rhemu::snes_chips
