// RH-Emu — contas comuns aos dois processadores de som da Sony: o SPU do PS1 e o SPU2 do PS2 (S4b, S6). As regras vêm do
// ares (ISC, third_party/ares/ORIGEM.md).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rhemu::ps1 {

inline int32_t vezes(int32_t a, int32_t v) { return (int32_t)((int64_t)a * v >> 15); }
inline int32_t lim16(int32_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

struct Degrau { int32_t inc, passo; };
struct Tabelas {
    Degrau adsr[2][128];
    int16_t gauss[512];
    Tabelas() {
        for (int d = 0; d < 2; d++)
            for (int r = 0; r < 128; r++) {
                Degrau& x = adsr[d][r];
                const int p = d ? -8 + (r & 3) : 7 - (r & 3);
                if (r < 48) x = {0x8000, p * (1 << (11 - (r >> 2)))};
                else x = {std::max(1, 0x8000 >> ((r >> 2) - 11)), p};
            }
        // Curva do interpolador do SPU (a mesma conta do ares para chegar na tabela do aparelho).
        constexpr double pi = 3.14159265358979323846;
        double t[512], soma = 0;
        for (int n = 0; n < 512; n++) {
            const double k = 0.5 + n;
            const double s = std::sin(pi * k * 2.048 / 1024);
            const double a = (std::cos(pi * k * 2.000 / 1023) - 1) * 0.50, b = (std::cos(pi * k * 4.000 / 1023) - 1) * 0.08;
            t[511 - n] = s * (a + b + 1.0) / k;
        }
        for (double x : t) soma += x;
        for (double& x : t) x *= 0x7F80 * 128 / soma;
        for (int f = 0; f < 128; f++) {
            const double d = (t[f] + t[f + 256] + t[511 - f] + t[255 - f] - 0x7F80) / 4;
            for (int k : {f, f + 256, 511 - f, 255 - f}) gauss[k] = (int16_t)std::nearbyint(t[k] - d);
        }
    }
};
inline const Tabelas& tab() {
    static const Tabelas t;
    return t;
}
inline constexpr int16_t kFiltro[20] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246, 10246, -2960, 1332, -616, 266, -103, 35, -10, 2, -1};

}  // namespace rhemu::ps1
