// RH-Emu — PS2: o UNPACK do VIF. Ver vif_unpack.hpp.
#include "vif_unpack.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>
#include <utility>

namespace rhemu::ps2 {

void unpack_devagar(const PedidoUnpack& p) {
    const uint32_t vn = p.cmd >> 26 & 3, vl = p.cmd >> 24 & 3, imm = p.cmd & 0xFFFF, num = (p.cmd >> 16 & 255) ? p.cmd >> 16 & 255 : 256;
    const bool com_masc = p.cmd >> 28 & 1, sem_sinal = imm >> 14 & 1, v45 = vn == 3 && vl == 3;
    const uint32_t cl = p.cycle & 255, wl = (p.cycle >> 8 & 255) ? p.cycle >> 8 & 255 : 256;
    uint32_t a = (imm & 0x3FF) + (imm >> 15 ? p.tops : 0);
    const uint32_t b = 4 >> vl, passo = v45 ? 2 : b * (vn + 1);
    size_t pos = 0;
    const auto pega = [&](size_t o) -> uint32_t {
        uint32_t x = 0;
        if (b && o + b <= p.tam) std::memcpy(&x, p.dados + o, b);
        if (!sem_sinal && b < 4) x = b == 2 ? (uint32_t)(int32_t)(int16_t)x : (uint32_t)(int32_t)(int8_t)x;
        return x;
    };
    for (uint32_t k = 0, ciclo = 0; k < num; k++) {
        const bool tem = wl <= cl || ciclo < cl;   // enchendo: nas linhas a mais não vem dado
        uint32_t x[4] = {};
        if (tem) {
            if (v45) {
                uint16_t c = 0;
                if (pos + 2 <= p.tam) std::memcpy(&c, p.dados + pos, 2);
                x[0] = (c & 31u) << 3, x[1] = (c >> 5 & 31u) << 3, x[2] = (c >> 10 & 31u) << 3, x[3] = (c >> 15 & 1u) << 7;
            } else {
                for (uint32_t i = 0; i < 4; i++) x[i] = pega(pos + (vn == 0 ? 0 : vn == 1 ? i & 1 : i) * b);
            }
            pos += passo;
        }
        uint8_t* o = p.mem + (a & p.lim) * 16;
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t m = com_masc ? p.mask >> (8 * std::min(ciclo, 3u) + 2 * i) & 3 : 0;
            uint32_t r = x[i];
            if (m == 3) continue;
            if (m == 0) {
                if (!v45 && p.mode) {
                    if (p.mode == 1) r += p.row[i];
                    else if (p.mode == 2) r = p.row[i] += r;
                    else p.row[i] = r;
                }
            } else {
                r = m == 1 ? p.row[i] : p.col[std::min(ciclo, 3u)];
            }
            std::memcpy(o + 4 * i, &r, 4);
        }
        a++, ciclo++;
        if (wl <= cl) {
            if (ciclo == wl) ciclo = 0, a += cl - wl;
        } else if (ciclo == wl) {
            ciclo = 0;
        }
    }
}

// O pacote do UNPACK, um vetor de quatro palavras de cada vez (D-445): sem linhas a mais (WL <= CL) e com os dados todos aqui, que é
// como os jogos mandam. O resto (enchendo, modos 2 e 3, dado faltando) vai pelo
// unpack_devagar.
namespace {
typedef uint32_t Quatro __attribute__((vector_size(16)));
struct PacoteVif {
    const uint8_t* d;
    uint8_t* mem;
    uint32_t a, lim, num, cl, wl;
    bool puro;                            // sem máscara nem soma: o dado vai como veio
    Quatro usa[4], soma[4], fixo[4], fica[4];   // por linha do ciclo (da quarta em diante, a mesma)
    uint32_t fim = ~0u;                   // daqui em diante, os dados estão em d_fim
    const uint8_t* d_fim = nullptr;
};
template <uint32_t VN, uint32_t VL, bool SEM_SINAL>
inline Quatro ler_vif(const uint8_t* d) {
    if constexpr (VN == 3 && VL == 3) {
        uint16_t c;
        std::memcpy(&c, d, 2);
        return Quatro{(c & 31u) << 3, (c >> 5 & 31u) << 3, (c >> 10 & 31u) << 3, (c >> 15 & 1u) << 7};
    } else {
        using T = std::conditional_t<VL == 0, uint32_t, std::conditional_t<VL == 1, std::conditional_t<SEM_SINAL, uint16_t, int16_t>, std::conditional_t<SEM_SINAL, uint8_t, int8_t>>>;
        constexpr uint32_t n = VN == 0 ? 1 : VN == 1 ? 2 : 4;
        T t[n];
        std::memcpy(t, d, sizeof t);
        if constexpr (n == 1) { const uint32_t x = (uint32_t)(int32_t)t[0]; return Quatro{x, x, x, x}; }
        else if constexpr (n == 2) { const uint32_t x = (uint32_t)(int32_t)t[0], y = (uint32_t)(int32_t)t[1]; return Quatro{x, y, x, y}; }
        else if constexpr (VL == 0) { Quatro r; std::memcpy(&r, t, 16); return r; }
        else {
            typedef T Quarto __attribute__((vector_size(4 * sizeof(T))));
            Quarto q;
            std::memcpy(&q, t, sizeof q);
            typedef int32_t QuatroS __attribute__((vector_size(16)));
            return (Quatro)__builtin_convertvector(q, QuatroS);
        }
    }
}
template <uint32_t VN, uint32_t VL, bool SEM_SINAL>
void unpack(const PacoteVif& p) {
    constexpr uint32_t passo = VN == 3 && VL == 3 ? 2 : (4 >> VL) * (VN + 1);
    const uint8_t* d = p.d;
    uint32_t a = p.a;
    for (uint32_t k = 0, ciclo = 0; k < p.num; k++, d += passo) {
        if (VN == 2 && k == p.fim) d = p.d_fim;
        uint8_t* o = p.mem + (a & p.lim) * 16;
        Quatro x = ler_vif<VN, VL, SEM_SINAL>(d);
        if (!p.puro) {
            const uint32_t c = std::min(ciclo, 3u);
            Quatro antes;
            std::memcpy(&antes, o, 16);
            x = ((x + p.soma[c]) & p.usa[c]) | p.fixo[c] | (antes & p.fica[c]);
        }
        std::memcpy(o, &x, 16);
        a++;
        if (++ciclo == p.wl) ciclo = 0, a += p.cl - p.wl;
    }
}
template <uint32_t K>   // K = VN << 3 | VL << 1 | sem sinal
constexpr auto unpack_de() -> void (*)(const PacoteVif&) {
    if constexpr ((K >> 1 & 3) == 3 && K >> 3 != 3) return nullptr;
    else return &unpack<(K >> 3), (K >> 1 & 3), (K & 1) != 0>;
}
template <size_t... K>
constexpr std::array<void (*)(const PacoteVif&), sizeof...(K)> tabela_unpack(std::index_sequence<K...>) { return {unpack_de<K>()...}; }
constexpr auto kUnpack = tabela_unpack(std::make_index_sequence<32>{});
}  // namespace

void unpack_vif(const PedidoUnpack& u) {
    const uint32_t vn = u.cmd >> 26 & 3, vl = u.cmd >> 24 & 3, imm = u.cmd & 0xFFFF, num = (u.cmd >> 16 & 255) ? u.cmd >> 16 & 255 : 256;
    const bool com_masc = u.cmd >> 28 & 1, v45 = vn == 3 && vl == 3;
    const uint32_t cl = u.cycle & 255, wl = (u.cycle >> 8 & 255) ? u.cycle >> 8 & 255 : 256, b = 4 >> vl, passo = v45 ? 2 : b * (vn + 1);
    const auto direto = kUnpack[vn << 3 | vl << 1 | (imm >> 14 & 1)];
    if (!direto || wl > cl || u.mode > 1 || (size_t)num * passo > u.tam) return unpack_devagar(u);
    PacoteVif p{u.dados, u.mem, (imm & 0x3FF) + (imm >> 15 ? u.tops : 0), u.lim, num, cl, wl, !com_masc && (v45 || !u.mode), {}, {}, {}, {}};
    if (!p.puro)
        for (uint32_t c = 0; c < 4; c++)
            for (uint32_t i = 0; i < 4; i++) {
                const uint32_t m = com_masc ? u.mask >> (8 * c + 2 * i) & 3 : 0;
                p.usa[c][i] = m == 0 ? ~0u : 0, p.fica[c][i] = m == 3 ? ~0u : 0;
                p.soma[c][i] = !v45 && u.mode ? u.row[i] : 0, p.fixo[c][i] = m == 1 ? u.row[i] : m == 2 ? u.col[c] : 0;
            }
    // No V3 a quarta palavra é o começo do vetor seguinte: os dois últimos leem de uma cópia com zeros depois.
    uint8_t fim[2 * 12 + 16] = {};
    if (vn == 2) {
        p.fim = num > 2 ? num - 2 : 0;
        const size_t de = (size_t)p.fim * passo;
        std::memcpy(fim, u.dados + de, std::min(u.tam - de, (size_t)(num - p.fim) * passo + 4 * b));
        p.d_fim = fim;
    }
    direto(p);
}

}  // namespace rhemu::ps2
