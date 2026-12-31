// RH-Emu — o caminho rápido do GS por software (D-373) contra o desenho pixel por pixel: a memória do GS inteira tem de
// sair igual, bit a bit, nas cenas ao acaso, nos casos extremos e nas camadas de tela cheia. Também diz quanto custa um pixel.
// Uso: teste_gs_rapido [cenas]
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>

#include "gs_casos.hpp"
#include "../src/core/ps2/gs_gpu.hpp"

using namespace rhemu::ps2;

namespace {
// As imagens que o jogo manda e a tela mostrada, em todos os formatos, contra a conta ponto por ponto (D-442).
int imagens_e_tela(int voltas, bool fila) {
    std::mt19937 g(77);
    const auto R = [&](uint32_t n) { return (uint32_t)(g() % n); };
    int falhas = 0;
    Gs gs;
    if (fila) gs.trocar_desenhista(desenhista_na_fila(desenhista_software()));
    std::vector<uint8_t> ref(kVram + 8);
    static const uint32_t formatos[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH, PSMZ32, PSMZ24, PSMZ16, PSMZ16S};
    for (int k = 0; k < voltas; k++) {
        if (k % 20 == 0) {
            uint8_t* m = gs.vram(true);
            for (uint32_t o = 0; o < kVram; o += 4) { const uint32_t v = g(); std::memcpy(m + o, &v, 4); }
            std::memcpy(ref.data(), m, kVram);
        }
        const uint32_t psm = formatos[R(13)], bits = bits_gs(psm), bp = R(0x4000), bw = 1 + R(16), x0 = R(200), y0 = R(300), L = 1 + R(300), A = 1 + R(40);
        const uint32_t bytes = (L * A * bits + 7) / 8, qwc = (bytes + 15) / 16;
        std::vector<uint32_t> d(4 * (size_t)(6 + qwc));
        const uint32_t cab[] = {4 | 1u << 15, 1u << 28, 0xE, 0, 0, bp | bw << 16 | psm << 24, 0x50, 0, 0, x0 | y0 << 16, 0x51, 0, L, A, 0x52, 0, 0, 0, 0x53, 0, qwc | 1u << 15, 2u << 26, 0, 0};
        std::copy(std::begin(cab), std::end(cab), d.begin());
        for (size_t o = 24; o < d.size(); o++) d[o] = g();
        const uint8_t* q = (const uint8_t*)d.data();
        for (uint32_t o = 0; o < 6 + qwc;) { const uint32_t n = std::min(6 + qwc - o, 1 + R(200)); gs.gif(3, q + 16 * (size_t)o, n), o += n; }   // em pedaços
        const uint8_t* img = q + 96;
        for (uint32_t i = 0; i < L * A; i++) {
            const uint32_t e = endereco_gs(psm, bp, bw, (x0 + i % L) & 2047, (y0 + i / L) & 2047);
            uint8_t* p = &ref[e >> 1];
            if (bits == 4) { const uint32_t v = img[i / 2] >> 4 * (i & 1) & 15; *p = (uint8_t)(e & 1 ? (*p & 15) | v << 4 : (*p & 0xF0) | v); }
            else std::memcpy(p, img + (size_t)i * bits / 8, bits / 8);
        }
        if (std::memcmp(ref.data(), gs.vram(), kVram)) { falhas++, std::printf("FALHOU: imagem %d, formato %02x, %ux%u\n", k, psm, L, A); std::memcpy(gs.vram(true), ref.data(), kVram); }
        // A tela: os dois circuitos, com ou sem mistura.
        struct { uint32_t bp, bw, psm, x, y, l, a, dx, dy; } c[2];
        const uint32_t pmode = (1 + R(3)) | R(2) << 5 | R(2) << 7 | R(256) << 8, fundo = g() & 0xFFFFFF;
        gs.esc_priv(0x00, pmode), gs.esc_priv(0x20, 0), gs.esc_priv(0xE0, fundo);
        for (int j = 0; j < 2; j++) {
            static const uint32_t telas[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S};
            c[j] = {R(512) << 5, 1 + R(12), telas[R(4)], R(40), R(40), 1 + R(300), 2 + R(60), R(30), R(9)};
            gs.esc_priv(0x70 + 0x20 * j, c[j].bp >> 5 | c[j].bw << 9 | c[j].psm << 15), gs.esc_priv(0x74 + 0x20 * j, c[j].x | c[j].y << 11);
            gs.esc_priv(0x80 + 0x20 * j, c[j].dx | c[j].dy << 12), gs.esc_priv(0x84 + 0x20 * j, (c[j].l - 1) | (c[j].a - 1) << 12);
        }
        const bool on[2] = {bool(pmode & 1), bool(pmode & 2)};
        TelaGs t;
        gs.tela(t);
        if (on[0] && on[1] && std::abs((int)c[0].dy - (int)c[1].dy) <= 1 && c[0].bp == c[1].bp) continue;   // o filtro contra tremor muda o tamanho: fica de fora
        const uint32_t mx = on[0] && on[1] ? std::min(c[0].dx, c[1].dx) : c[!on[0]].dx, my = on[0] && on[1] ? std::min(c[0].dy, c[1].dy) : c[!on[0]].dy;
        uint32_t ruins = 0;
        for (uint32_t i = 0; i < t.pixels.size(); i++) {
            const uint32_t x = i % t.largura + mx, y = i / t.largura + my;
            uint32_t r = fundo;
            for (int j = 1; j >= 0; j--) {
                if (!on[j] || (j == 1 && (pmode & 128) && on[0]) || x < c[j].dx || y < c[j].dy || x >= c[j].dx + c[j].l || y >= c[j].dy + c[j].a) continue;
                const uint32_t e = endereco_gs(c[j].psm, c[j].bp, c[j].bw, c[j].x + x - c[j].dx, c[j].y + y - c[j].dy) >> 1;
                uint32_t v = 0;
                std::memcpy(&v, &ref[e], bits_gs(c[j].psm) / 8);
                if (bits_gs(c[j].psm) == 16) v = abrir16_gs(v);
                if (bits_gs(c[j].psm) == 24) v |= 0x80000000u;
                if (j == 0 && (on[1] || (pmode & 128))) {
                    const uint32_t a = pmode & 32 ? pmode >> 8 & 255 : std::min(255u, (v >> 24) * 2);
                    uint32_t s = 0;
                    for (int b = 0; b < 24; b += 8) s |= ((v >> b & 255) * a + (r >> b & 255) * (255 - a)) / 255 << b;
                    v = s;
                }
                r = v & 0xFFFFFF;
            }
            ruins += t.pixels[i] != ((r & 0xFF00) | (r & 255) << 16 | r >> 16);
        }
        if (ruins) falhas++, std::printf("FALHOU: tela %d, %u de %zu pontos\n", k, ruins, t.pixels.size());
    }
    return falhas;
}
// Comandos do GS ao acaso, como um jogo os manda: desenho, imagens, paletas lidas da memória, cópias dentro dela e leitura de volta,
// com o desenho na mesma thread e noutra (D-443). A memória e o que foi lido no caminho têm de ser iguais.
int fila_igual(int voltas) {
    int falhas = 0;
    for (int k = 0; k < voltas; k++) {
        uint64_t h[3] = {};
        std::vector<uint8_t> mem[3];
        for (int f = 0; f < 3; f++) {   // na mesma thread, noutra, e em duas metades (D-446)
            Gs gs;
            gs.trocar_desenhista(f ? desenhista_na_fila(desenhista_software(), f == 2) : desenhista_software());
            std::mt19937 g(900u + (uint32_t)k);
            const auto R = [&](uint32_t n) { return (uint32_t)(g() % n); };
            const auto anotar = [&](const void* p, size_t n) { for (size_t i = 0; i + 8 <= n; i += 8) { uint64_t v; std::memcpy(&v, (const uint8_t*)p + i, 8), h[f] = (h[f] ^ v) * 0x9E3779B97F4A7C15ull, h[f] ^= h[f] >> 31; } };
            const auto reg = [&](uint32_t r, uint32_t a, uint32_t b) { const uint32_t w[8] = {1 | 1u << 15, 1u << 28, 0xE, 0, a, b, r, 0}; gs.gif(3, (const uint8_t*)w, 2); };
            static const uint32_t cores[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S}, texs[] = {PSMCT32, PSMCT16, PSMT8, PSMT4, PSMT8H};
            for (int n = 0; n < 400; n++) {
                const uint32_t o = R(20);
                if (o == 0) reg(0x4C, R(8) << 6, R(4) ? 0 : g());
                else if (o < 3) reg(0x4C, R(8) << 6 | (4 + R(8)) << 16 | cores[R(4)] << 24, R(4) ? 0 : g());
                else if (o == 3) reg(0x4E, (R(8) << 6) | (R(4) ? 0 : R(3)) << 24, R(2));
                else if (o == 4) reg(0x40, 639u << 16, 447u << 16), reg(0x47, R(4) ? 5u << 16 : R(1u << 19), 0), reg(0x42, R(256), R(256)), reg(0x46, R(2), 0);
                else if (o < 8) reg(0x06, R(0x4000) | (1 + R(8)) << 14 | texs[R(5)] << 20 | (3 + R(6)) << 26 | (3 + R(2)) << 30, R(2) | R(8) << 2 | R(0x4000) << 5 | (R(3) ? 0 : 2) << 19 | R(32) << 24 | (1 + R(5)) << 29);
                else if (o < 11) {   // uma imagem, em dois pedaços
                    const uint32_t psm = texs[R(5)], L = 16 * (1 + R(8)), A = 1 + R(40), qwc = (L * A * bits_gs(psm) / 8 + 15) / 16;
                    reg(0x50, 0, R(0x4000) | (1 + R(8)) << 16 | psm << 24), reg(0x51, 0, R(64) | R(64) << 16), reg(0x52, L, A), reg(0x53, 0, 0);
                    std::vector<uint32_t> d(4 + 4 * (size_t)qwc);
                    d[0] = qwc | 1u << 15, d[1] = 2u << 26;
                    for (size_t i = 4; i < d.size(); i++) d[i] = g();
                    const uint32_t c = R(qwc + 1);
                    gs.gif(3, (const uint8_t*)d.data(), c), gs.gif(3, (const uint8_t*)d.data() + 16 * (size_t)c, 1 + qwc - c);
                } else if (o == 11) {
                    const uint32_t psm = cores[R(4)];
                    reg(0x50, R(0x4000) | (1 + R(8)) << 16 | psm << 24, R(0x4000) | (1 + R(8)) << 16 | (R(3) ? psm : cores[R(4)]) << 24), reg(0x51, R(64) | R(64) << 16, R(64) | R(64) << 16 | (R(3) ? 0 : R(4)) << 27);
                    reg(0x52, 1 + R(200), 1 + R(100)), reg(0x53, 2, 0);
                } else if (o == 12 && !R(3)) {   // de volta para o EE
                    const uint32_t L = 16 * (1 + R(4)), A = 1 + R(16);
                    reg(0x50, R(0x4000) | (1 + R(8)) << 16, 0), reg(0x51, R(64), 0), reg(0x52, L, A), reg(0x53, 1, 0);
                    std::vector<uint8_t> d((size_t)L * A * 4);
                    gs.descarregar(d.data(), (uint32_t)d.size() / 16), anotar(d.data(), d.size());
                } else if (o == 13 && !R(4)) {
                    gs.esc_priv(0x00, 2), gs.esc_priv(0x90, R(8) << 1 | 10u << 9), gs.esc_priv(0xA0, 0), gs.esc_priv(0xA4, 639u | 223u << 12);
                    TelaGs t;
                    gs.tela(t), anotar(t.pixels.data(), t.pixels.size() * 4);
                } else {
                    static const uint32_t formas[] = {3, 3, 4, 5, 6, 6, 1, 0};
                    reg(0x00, formas[R(8)] | (R(256) << 3), 0), reg(0x01, g(), 0x3F800000);
                    for (uint32_t v = 3 + R(6); v--;) reg(0x03, R(4096) | R(4096) << 16, 0), reg(0x02, 0x3F000000 + R(1u << 23), 0x3F000000 + R(1u << 23)), reg(0x05, R(640 * 16) | R(448 * 16) << 16, g());
                }
            }
            const uint8_t* m = gs.vram();
            mem[f].assign(m, m + kVram);
        }
        for (int f = 1; f < 3; f++)
            if (h[0] != h[f] || mem[0] != mem[f]) falhas++, std::printf("FALHOU: fila %d, %d thread(s) (%s)\n", k, f, mem[0] != mem[f] ? "memória" : "o que foi lido no meio");
    }
    return falhas;
}
}  // namespace

// D-445: ler a memória espera pelo lote que mexeu naquelas páginas, e só até ele.
int espera_da_placa(int voltas) {
    struct Vigia final : PlacaGs {
        std::vector<uint32_t> b[kFatiasGs][kBlocosGs];
        std::array<int, kPaginasGs> ultimo{};     // último lote que escreveu na página (de 1 em diante)
        int no_ar[kFatiasGs] = {}, lotes = 0, maior = 0, erros = 0, alvo = 0, pedido = 0;
        Vigia() { for (auto& f : b) for (int k = 1; k < kBlocosGs; k++) f[k].resize(kPalavrasGs[k]); }
        const char* nome() const override { return "vigia"; }
        uint32_t* bloco(int f, BlocoGs k) override { return b[f][k].data(); }
        bool enviar(int f, uint32_t, uint32_t, uint32_t, const uint32_t (&)[kBlocosGs]) override {
            erros += no_ar[f] != 0;
            no_ar[f] = ++lotes, ultimo[(size_t)alvo] = lotes;
            return true;
        }
        bool esperar(int f) override {   // os lotes acabam em ordem
            const int n = no_ar[f];
            if (n) maior = std::max(maior, n);
            for (int& x : no_ar) if (x && x <= n) x = 0;
            return true;
        }
        bool trazer(uint8_t*, uint32_t ini, uint32_t n) override {
            int precisa = 0;
            for (uint32_t q = ini >> 13; q < (ini + n) >> 13; q++) precisa = std::max(precisa, ultimo[q]);
            for (const int x : no_ar) erros += x && x <= precisa;
            erros += maior > std::max(pedido, lotes - kFatiasGs + 1);   // esperou mais que o preciso
            return true;
        }
    };
    auto dono = std::make_unique<Vigia>();
    Vigia& p = *dono;
    auto d = desenhista_por_lote(std::move(dono));
    std::mt19937 rng(445);
    for (int k = 0; k < voltas; k++) {
        if (rng() % 3) {
            EstadoGs e{};
            p.alvo = (int)(rng() % 8);
            e.fbp = (uint32_t)p.alvo * 32, e.fbw = 1, e.zmsk = 1, e.prim = 6, e.test_lo = 1u << 16 | 1u << 17, e.colclamp = 1, e.sx1 = 63, e.sy1 = 31;
            const VerticeGs v[2] = {{0, 0, 0, 0, 0, 0, 1, 0, 0}, {64 * 16, 32 * 16, 0, (uint32_t)rng(), 0, 0, 1, 0, 0}};
            d->primitiva(e, v, 6);
            d->fim_do_quadro();
        } else {
            const uint32_t q = rng() % 8, n = 1 + rng() % (8 - q);
            p.maior = 0, p.pedido = *std::max_element(p.ultimo.begin() + q, p.ultimo.begin() + q + n);
            d->para_cpu(false, q << 13, n << 13);
        }
    }
    if (p.erros || p.lotes < voltas / 2) return std::printf("FALHOU: espera da placa: %d erros em %d lotes\n", p.erros, p.lotes), 1;
    return 0;
}

int main(int argc, char** argv) {
    const int cenas = argc > 1 ? std::atoi(argv[1]) : 40;
    int falhas = 0;
    const auto igual = [&](Desenhista& a, Desenhista& b, const char* nome, int k) {
        if (!std::memcmp(a.para_cpu(false, 0, kVram), b.para_cpu(false, 0, kVram), kVram) && a.pixels == b.pixels) return;
        falhas++, std::printf("FALHOU: %s %d (%d em mil palavras diferentes)\n", nome, k, gs_casos::comparar(a, b, 0));
    };
    auto r = desenhista_software(), s = desenhista_software(false);
    for (int k = 1; k <= 3 * cenas; k++) conferir_gs(*r, *s, 0, 1000u + (uint32_t)k, 1 + (uint32_t)k % 40), igual(*r, *s, "cena", k);
    const auto parte = r->envios;
    std::printf("primitivas pelo caminho rápido: %llu nas cenas", (unsigned long long)parte);
    for (int k = 1; k <= cenas; k++) gs_casos::cena(*r, 500u + (uint32_t)k, 24, k % 8 == 0), gs_casos::cena(*s, 500u + (uint32_t)k, 24, k % 8 == 0), igual(*r, *s, "extremos", k);
    std::printf(", %llu nos extremos\n", (unsigned long long)(r->envios - parte));
    if (parte < 1000 || r->envios - parte < 100) falhas++, std::printf("FALHOU: quase nada foi pelo caminho rápido\n");
    double ms[2];
    for (int k = 0; k < 2; k++) {
        const auto t = std::chrono::steady_clock::now();
        gs_casos::camadas(k ? *s : *r, 12, 2);
        ms[k] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    }
    igual(*r, *s, "camadas", 0);
    gs_casos::sem_sentido(*r, 7);   // sem resposta certa: só não pode sair da memória
    std::printf("camadas de tela cheia: %.1f ms pixel por pixel, %.1f ms pelo caminho rápido (%.1f vezes)\n", ms[1], ms[0], ms[1] / ms[0]);
    falhas += imagens_e_tela(25 * cenas, false) + imagens_e_tela(10 * cenas, true) + fila_igual(cenas) + espera_da_placa(5000);
    std::printf(falhas ? "%d falha(s)\n" : "teste_gs_rapido: tudo certo\n", falhas);
    return falhas != 0;
}
