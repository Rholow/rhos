// RH-Emu — a IPU do PS2 (D-118): toca cinco vídeos livres feitos por nós (dados/ipu-video.py: MPEG-1 e MPEG-2, só I, com P e
// B, com campos, as duas tabelas, as duas varreduras, os dois quantizadores e matrizes próprias) pelos mesmos comandos que
// os jogos usam e compara com o desenho original. Confere também IDEC, CSC, PACK, SETVQ e SETTH, a entrada pingando de 16 em
// 16 bytes, a saída tirada aos poucos e o estado salvo no meio.
// Uso: teste_ipu [--gravar <vídeo> <arquivo.yuv>]
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/core/ps2/ipu.hpp"
#include "dados/ipu-video.hpp"

using rhemu::ps2::Ipu;
namespace {
int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) falhas++, std::printf("FALHOU %s:%d: ", __FILE__, __LINE__), std::printf(__VA_ARGS__), std::printf("\n"); } while (0)

Ipu ipu;
std::vector<uint8_t> entrada;
size_t dado = 0;
bool pinga = false, salva = false;
int interrupcoes = 0;
uint8_t* destino = nullptr;
uint32_t falta = 0;
void dar() {
    if (pinga) { if (dado < entrada.size() && ipu.receber(&entrada[dado], 1)) dado += 16; return; }
    dado += 16 * (size_t)ipu.receber(entrada.data() + dado, (uint32_t)(entrada.size() - dado) / 16);
}
void trocar() {   // salva, estraga e carrega
    std::vector<uint8_t> s;
    rhemu::Arq a;
    a.s = &s, ipu.estado(a);
    ipu.reiniciar();
    a = {}, a.lendo = true, a.p = s.data(), a.fim = s.data() + s.size(), ipu.estado(a);
    CONFERE(a.ok && a.p == a.fim, "o estado não voltou");
}
void andar() {
    for (int k = 0; (ipu.ocupada() || falta) && k < 100000; k++) {
        dar();
        if (salva && k % 7 == 3) trocar();
        ipu.rodar();
        const uint32_t n = ipu.entregar(destino, pinga ? std::min(falta, 3u) : falta);
        destino += n * 16, falta -= n;
    }
    CONFERE(!ipu.ocupada() && !falta, "a IPU travou no byte %zu de %zu, faltam %u blocos", dado, entrada.size(), falta);
}
typedef uint8_t u8;
typedef uint32_t u32;
typedef int16_t s16;
constexpr int TL = 96, TA = 64;
void ipu_cmd(u32 v) { ipu.comando(v); }
u32 ipu_resp() { andar(); return ipu.ler(0); }
void ipu_ctrl(u32 v) { ipu.controle(v); }
u32 ipu_bp() { return ipu.ler(0x20); }
u32 ipu_fim() { return ipu.ler(0x10); }
void ipu_pegar(void* d, u32 n) { destino = static_cast<uint8_t*>(d), falta = n / 16; }
void ipu_chegou() { andar(); }
#include "dados/ipu-tocador.h"

// O mesmo desenho do ipu-video.py.
constexpr int kN = 9;
Quadro desenho(int f) {
    Quadro q;
    for (int j = 0; j < TA; j++) for (int i = 0; i < TL; i++) {
        int v = 40 + i + ((i * i + j * j * 2 + f * 60) >> 7 & 31) + (j >> 1);
        const int dx = i - 20 - 5 * f, dy = j - 30 - (j & 1 ? f : -f);
        if (dx * dx + dy * dy < 144) v = 225 - ((dx * dx + dy * dy) >> 1);
        q.y[j * TL + i] = (u8)std::min(v, 235);
    }
    for (int j = 0; j < TA / 2; j++) for (int i = 0; i < TL / 2; i++)
        q.c[0][j * TL / 2 + i] = (u8)(64 + i * 2 + f * 2), q.c[1][j * TL / 2 + i] = (u8)(200 - j * 3 - (i >> 1));
    return q;
}
double sinal(const Quadro& a, const Quadro& b) {   // PSNR
    double e = 0;
    const u8 *x = a.y, *y = b.y;
    for (size_t k = 0; k < sizeof a; k++) e += (x[k] - y[k]) * (x[k] - y[k]);
    return e == 0 ? 99 : 10 * std::log10(255.0 * 255.0 * (double)sizeof a / e);
}
constexpr uint8_t kPadraoIntra[64] = {8,  16, 16, 19, 16, 19, 22, 22, 22, 22, 22, 22, 26, 24, 26, 27, 27, 27, 26, 26, 26, 26, 27, 27, 27, 29, 29, 29, 34, 34, 34, 29,
                                      29, 29, 27, 27, 29, 29, 32, 32, 34, 34, 37, 38, 37, 35, 35, 34, 35, 38, 38, 40, 40, 40, 48, 48, 46, 46, 56, 56, 58, 69, 69, 83};
struct V { const char* nome; const uint32_t* d; size_t n; double minimo; };
#define VIDEO(n, m) {#n, kVideo##n, sizeof kVideo##n, m}
const V videos[] = {VIDEO(Intra, 41), VIDEO(Simples, 38), VIDEO(Campos, 38), VIDEO(Mpeg1, 38), VIDEO(Grosso, 27)};
void carregar(const V& v) {
    ipu.reiniciar();
    // As matrizes de fábrica, mandadas antes do vídeo como o jogo faz.
    entrada.assign(kPadraoIntra, kPadraoIntra + 64), entrada.insert(entrada.end(), 64, 16), dado = 0;
    ipu_cmd(0), ipu_resp(), ipu_cmd(5u << 28), ipu_resp(), ipu_cmd(5u << 28 | 1u << 27), ipu_resp();
    ipu_ctrl(1u << 30), ipu_cmd(0), ipu_resp();
    entrada.assign((const uint8_t*)v.d, (const uint8_t*)v.d + v.n), dado = 0;
    t_iniciar();
}
std::vector<Quadro> tocar(const V& v) {
    carregar(v);
    std::vector<Quadro> r;
    int c = -1;
    while (falhas < 5) {
        const int q = t_quadro(&c);
        if (q >= 0) r.push_back(tq[q]);
        if (q == -2) break;
    }
    r.push_back(tq[t.depois]);
    return r;
}
// YCbCr -> RGB do console, escrito aqui de novo: é a referência do IDEC e do CSC.
uint32_t cor(const Quadro& q, int x, int y) {
    const int l = 0x95 * std::max(0, q.y[y * TL + x] - 16) >> 6, i = (y >> 1) * TL / 2 + (x >> 1), u = q.c[0][i] - 128, v = q.c[1][i] - 128;
    const auto c = [](int k) { k = (k + 1) >> 1; return (uint32_t)(k < 0 ? 0 : k > 255 ? 255 : k); };
    return c(l + (0xCC * v >> 6)) | c(l + (-0x68 * v >> 6) + (-0x32 * u >> 6)) << 8 | c(l + (0x102 * u >> 6)) << 16 | 0x80000000u;
}
void cores() {
    ipu.mais = dar, pinga = salva = false;
    const Quadro q = tocar(videos[0])[0];
    std::vector<uint32_t> certo(TL * TA), rgb(TL * TA);
    std::vector<uint8_t> mbs;
    for (int m = 0; m < TL * TA / 256; m++) {
        const int mx = m % (TL / 16) * 16, my = m / (TL / 16) * 16;
        for (int k = 0; k < 256; k++) certo[(size_t)(m * 256 + k)] = cor(q, mx + (k & 15), my + (k >> 4));
        for (int k = 0; k < 256; k++) mbs.push_back(q.y[(my + (k >> 4)) * TL + mx + (k & 15)]);
        for (int c = 0; c < 2; c++) for (int k = 0; k < 64; k++) mbs.push_back(q.c[c][(my / 2 + (k >> 3)) * TL / 2 + mx / 2 + (k & 7)]);
    }
    // ---- IDEC: o quadro inteiro direto em RGB32
    carregar(videos[0]);
    int cod = -1;
    t_rgb = rgb.data(), t_quadro(&cod), t_rgb = nullptr;
    CONFERE(rgb == certo && !t_erros, "IDEC: a imagem saiu diferente");
    // ---- CSC em 32 e em 16 bits
    const auto novo = [&](std::vector<uint8_t> e) { ipu.reiniciar(), entrada = std::move(e), entrada.resize((entrada.size() + 31) & ~size_t(15)), dado = 0; };
    novo(mbs), std::fill(rgb.begin(), rgb.end(), 0);
    ipu_pegar(rgb.data(), (uint32_t)rgb.size() * 4), ipu_cmd(7u << 28 | TL * TA / 256), ipu_chegou();
    CONFERE(rgb == certo, "CSC de 32 bits diferente");
    std::vector<uint16_t> r16(TL * TA), p16(TL * TA);
    novo(mbs), ipu_pegar(r16.data(), (uint32_t)r16.size() * 2), ipu_cmd(7u << 28 | 1u << 27 | TL * TA / 256), ipu_chegou();
    size_t errados = 0;
    for (size_t k = 0; k < r16.size(); k++) errados += r16[k] != ((certo[k] >> 3 & 31) | (certo[k] >> 11 & 31) << 5 | (certo[k] >> 19 & 31) << 10);
    CONFERE(!errados, "CSC de 16 bits: %zu pontos diferentes", errados);
    // ---- PACK: de RGB32 para 16 bits e para 4 bits com a tabela do SETVQ
    std::vector<uint8_t> e((const uint8_t*)certo.data(), (const uint8_t*)(certo.data() + certo.size()));
    novo(e), ipu_pegar(p16.data(), (uint32_t)p16.size() * 2), ipu_cmd(8u << 28 | 1u << 27 | TL * TA / 256), ipu_chegou();
    CONFERE(p16 == r16, "PACK de 16 bits diferente do CSC");
    std::vector<uint8_t> vq(32), ind(128);
    for (int k = 0; k < 16; k++) { const int c = k * 2 | k * 2 << 5 | k * 2 << 10; vq[(size_t)k * 2] = (uint8_t)c, vq[(size_t)k * 2 + 1] = (uint8_t)(c >> 8); }
    for (int k = 0; k < 256; k++) { const uint32_t c = (uint32_t)(k & 15) * 16; for (int s = 0; s < 32; s += 8) vq.push_back((uint8_t)(c)); }
    novo(vq), ipu_cmd(6u << 28), ipu_resp();
    ipu_pegar(ind.data(), 128), ipu_cmd(8u << 28 | 1), ipu_chegou();
    errados = 0;
    for (size_t k = 0; k < 256; k++) errados += (ind[k / 2] >> (k & 1 ? 4 : 0) & 15) != (k & 15);
    CONFERE(!errados, "PACK de 4 bits: %zu pontos diferentes", errados);
    // ---- SETTH: preto transparente e meio transparente
    std::vector<uint8_t> mb(384, 128);
    for (size_t k = 0; k < 256; k++) mb[k] = k < 80 ? 16 : k < 160 ? 40 : 200;
    novo(mb), ipu_cmd(9u << 28 | 8 | 64u << 16), ipu_resp();
    ipu_pegar(rgb.data(), 1024), ipu_cmd(7u << 28 | 1), ipu_chegou();
    CONFERE(rgb[0] == 0 && rgb[100] >> 24 == 0x40 && rgb[200] >> 24 == 0x80, "SETTH: %08X %08X %08X", rgb[0], rgb[100], rgb[200]);
    // ---- lixo na entrada não trava nem estoura nada
    uint32_t x = 1;
    for (int vez = 0; vez < 400; vez++) {
        std::vector<uint8_t> l(4096);
        for (uint8_t& b : l) x = x * 1664525u + 1013904223u, b = (uint8_t)(x >> 24);
        novo(l), ipu.controle((uint32_t)vez << 20 | (uint32_t)(vez & 3) << 16);
        ipu.comando((1u + (uint32_t)vez % 3) << 28 | (x & 0x0FFF003F));
        std::vector<uint8_t> lixo(4096);
        for (int k = 0; k < 2000 && ipu.ocupada(); k++) dar(), ipu.rodar(), ipu.entregar(lixo.data(), 256);
    }
    std::printf("IDEC, CSC, PACK, SETVQ e SETTH: iguais\n");
}
}  // namespace

int main(int argc, char** argv) {
    ipu.interrupcao = [] { interrupcoes++; };
    if (argc > 3) {
        for (const V& v : videos) if (v.nome == std::string(argv[2])) {
            FILE* f = std::fopen(argv[3], "wb");
            for (const Quadro& q : tocar(v)) std::fwrite(&q, 1, sizeof q, f);
            std::fclose(f);
        }
        return falhas != 0;
    }
    for (const V& v : videos) {
        ipu.mais = nullptr, pinga = salva = false;
        const auto a = tocar(v);
        CONFERE(a.size() == (size_t)kN, "%s: %zu quadros", v.nome, a.size());
        CONFERE(!t_erros, "%s: %d macroblocos com erro", v.nome, t_erros);
        double pior = 99;
        for (int f = 0; f < kN && f < (int)a.size(); f++) pior = std::min(pior, sinal(a[(size_t)f], desenho(f)));
        CONFERE(pior > v.minimo, "%s: %.1f dB no pior quadro", v.nome, pior);
        ipu.mais = dar;                       // a entrada chega no meio do comando
        const auto b = tocar(v);
        ipu.mais = nullptr, pinga = salva = true;   // 16 bytes por vez, com estado salvo e carregado no meio
        const auto c = tocar(v);
        const auto igual = [&](const std::vector<Quadro>& x) { return x.size() == a.size() && !std::memcmp(x.data(), a.data(), a.size() * sizeof a[0]); };
        CONFERE(igual(b) && igual(c), "%s: a ordem de chegada mudou o resultado (%d %d)", v.nome, igual(b), igual(c));
        std::printf("%-8s %zu quadros, pior %.1f dB\n", v.nome, a.size(), pior);
    }
    cores();
    CONFERE(interrupcoes > 1000, "só %d interrupções", interrupcoes);
    std::printf(falhas ? "%d falha(s)\n" : "ipu: tudo certo\n", falhas);
    return falhas != 0;
}
