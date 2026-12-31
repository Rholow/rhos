// RH-Emu — PS2: o UNPACK em vetores contra o de uma palavra de cada vez (D-445), com pacotes sorteados.
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "../src/core/ps2/vif_unpack.hpp"

int main() {
    using namespace rhemu::ps2;
    std::mt19937 rng(445);
    const auto r = [&](uint32_t n) { return (uint32_t)(rng() % n); };
    std::vector<uint8_t> a(0x4000), b(0x4000);
    for (auto& x : a) x = (uint8_t)rng();
    b = a;
    int falhas = 0;
    uint32_t formatos = 0;
    for (int volta = 0; volta < 200000 && falhas < 10; volta++) {
        const uint32_t vn = r(4), vl = r(4), num = r(8) ? 1 + r(20) : r(256), com_masc = r(2);
        uint32_t row[2][4], col[4];
        for (int k = 0; k < 4; k++) row[0][k] = row[1][k] = rng(), col[k] = rng();
        const uint32_t cl = r(3) ? 1 + r(5) : r(256), wl = r(3) ? 1 + r(cl ? cl : 1) : r(256);
        // Na maioria das vezes, o tamanho certo; às vezes sobra ou falta dado. A cópia é justa para o ASan ver leitura fora dela.
        const uint32_t passo = vl == 3 && vn == 3 ? 2 : (4 >> vl) * (vn + 1), certo = ((num ? num : 256) * passo + 3) & ~3u;
        const std::vector<uint8_t> dados = [&] {
            std::vector<uint8_t> d(r(6) ? certo : r(1100) * 4);
            for (auto& x : d) x = (uint8_t)rng();
            return d;
        }();
        const uint32_t cmd = (0x60 | com_masc << 4 | vn << 2 | vl) << 24 | num << 16 | r(2) << 15 | r(2) << 14 | r(1024), lim = r(4) ? 0x3FF : 0xFF;
        PedidoUnpack p{cmd, wl << 8 | cl, r(2) ? 0 : r(4), (uint32_t)rng(), r(1024), lim, row[0], col, dados.data(), dados.size(), a.data()}, q = p;
        q.row = row[1], q.mem = b.data();
        unpack_devagar(p), unpack_vif(q);
        formatos |= 1u << (vn << 2 | vl);
        if (std::memcmp(a.data(), b.data(), a.size()) || std::memcmp(row[0], row[1], 16)) {
            falhas++, a = b;
            std::printf("FALHOU: comando %08x, CYCLE %04x, modo %u, %zu bytes\n", cmd, p.cycle, p.mode, p.tam);
        }
    }
    if (formatos != 0xFFFF) falhas++, std::printf("FALHOU: faltou formato (%04x)\n", formatos);
    std::printf(falhas ? "%d falha(s)\n" : "vif-unpack: tudo certo\n", falhas);
    return falhas != 0;
}
