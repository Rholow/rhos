// RH-Emu — PSP: sceAac e sceVideocodec (D-390), que nenhum programa livre exercita: as funções são chamadas direto, com os
// arquivos de teste do pspautotests (AAC e os MP4 em que cada imagem mostra o próprio número em barras).
// Uso: teste_psp_midia <pasta tests do pspautotests>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>

#include "../src/core/psp/video.hpp"

using namespace rhemu;
using namespace rhemu::psp;
using Bytes = std::vector<uint8_t>;

namespace {
int falhas = 0;
#define CONFERE(c, ...) \
    do { \
        if (!(c)) falhas++, std::printf("FALHOU (%d): ", __LINE__), std::printf(__VA_ARGS__), std::printf("\n"); \
    } while (0)

Bytes arquivo(const std::string& c) {
    std::ifstream f(c, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

uint32_t chamar(Psp& p, const char* nome, std::initializer_list<uint32_t> args) {
    int k = 4;
    for (uint32_t a : args) p.c.ctx.regs[k++] = a;
    for (const FuncaoLigada& f : p.funcoes)
        if (f.f && !std::strcmp(f.f->nome, nome)) return f.f->f(p), p.c.ctx.regs[2];
    falhas++, std::printf("FALHOU: %s não existe\n", nome);
    return ~0u;
}
void salvar_e_carregar(Psp& p) {
    Bytes b;
    Arq s;
    s.s = &b;
    p.midia->arq(p, s);
    p.midia = std::make_unique<Midia>();
    Arq l;
    l.lendo = true, l.p = b.data(), l.fim = b.data() + b.size();
    p.midia->arq(p, l);
    CONFERE(l.ok, "o estado não voltou");
}

constexpr uint32_t kCtx = 0x08900000, kBuf = 0x08910000, kPcm = 0x08940000, kVars = 0x08950000, kTela = 0x08A00000, kDados = 0x08B00000;

// O arquivo entra pelo anel do sceAac como um jogo faz, e o som tem de ser o mesmo do decodificador direto.
void aac(const Bytes& d, int voltas, bool com_estado) {
    std::vector<int16_t> certo, veio;
    DecAac dec;
    dec.abrir(44100, 2);
    for (int v = 0; v < voltas; v++)
        for (size_t o = 0; o + 7 < d.size();) {
            int n = 0;
            int16_t s[2048];
            const int c = cab_adts(&d[o], d.size() - o, n);
            if (!c || o + (size_t)n > d.size()) break;
            CONFERE(dec.quadro(&d[o + (size_t)c], (size_t)(n - c), s) > 0, "quadro em %zu", o);
            certo.insert(certo.end(), s, s + 2048), o += (size_t)n;
        }
    Psp p;
    registrar_midia(p);
    CONFERE(!chamar(p, "sceAacInitResource", {2}), "InitResource");
    const uint32_t v[10] = {0, 0, (uint32_t)d.size(), 0, kBuf, 16384, kPcm, 8192, 44100, 0};
    for (uint32_t i = 0; i < 10; i++) p.w32(kCtx + i * 4, v[i]);
    const uint32_t id = chamar(p, "sceAacInit", {kCtx});
    CONFERE(id == 0, "Init %08x", id);
    chamar(p, "sceAacSetLoopNum", {id, (uint32_t)(voltas - 1)});
    for (int q = 0; q < 4000; q++) {
        while (chamar(p, "sceAacCheckStreamDataNeeded", {id}) == 1) {
            chamar(p, "sceAacGetInfoToAddStreamData", {id, kVars, kVars + 4, kVars + 8});
            const uint32_t onde = p.r32(kVars), n = p.r32(kVars + 4), pos = p.r32(kVars + 8);
            if (!n || pos + n > d.size() || onde < kBuf || onde + n > kBuf + 16384) { CONFERE(false, "pediu %u em %u", n, pos); return; }
            std::memcpy(p.ptr(onde, n), &d[pos], n), chamar(p, "sceAacNotifyAddStreamData", {id, n});
        }
        if (com_estado && q % 7 == 3) salvar_e_carregar(p);
        const uint32_t n = chamar(p, "sceAacDecode", {id, kVars});
        if (!n) break;
        if (n != 4096) { CONFERE(false, "Decode %08x no quadro %d", n, q); return; }
        const int16_t* s = reinterpret_cast<const int16_t*>(p.ptr(p.r32(kVars), n));
        veio.insert(veio.end(), s, s + 2048);
    }
    CONFERE(veio.size() == certo.size() && !veio.empty(), "%zu amostras, esperava %zu", veio.size(), certo.size());
    CONFERE(veio == certo, "o som do sceAac é outro");
    int64_t forca = 0;
    for (int16_t x : veio) forca += std::abs(x);
    CONFERE(forca / (int64_t)std::max<size_t>(veio.size(), 1) > 50, "som mudo");
    CONFERE(chamar(p, "sceAacGetSumDecodedSample", {id}) == veio.size() / 2, "soma das amostras");
    CONFERE(chamar(p, "sceAacDecode", {5, kVars}) == 0x80691001, "número errado");
}

struct Unidades { AvcC c; std::vector<Bytes> u; };
Unidades separar_mp4(const Bytes& d) {
    Unidades r;
    ArqMp4 a;
    indice_mp4(a, d.data(), d.size());
    r.c = a.avcc;
    for (size_t i = 0; i < a.video.tam.size(); i++)
        if (a.video.onde[i] + a.video.tam[i] <= d.size())
            r.u.emplace_back(d.begin() + (ptrdiff_t)a.video.onde[i], d.begin() + (ptrdiff_t)(a.video.onde[i] + a.video.tam[i]));
    return r;
}
// O número da imagem: cada oitavo da largura é um bit, branco = 1.
template <class F> int numero(int l, F&& claro) {
    int n = 0;
    for (int b = 0; b < 8; b++) n |= claro(l / 16 + l / 8 * b) << b;
    return n;
}
void codec(const Bytes& mp4, uint32_t tipo, int segura, bool com_estado) {
    const Unidades m = separar_mp4(mp4);
    if (m.u.empty()) { CONFERE(false, "MP4 sem unidades"); return; }
    Psp p;
    p.part_usuario.preparar(0x09000000, 0x09800000);
    registrar_midia(p);
    const uint32_t sai = kCtx + 0x100, lista = kCtx + 0x200, tijolos = kCtx + 0x300;
    CONFERE(!chamar(p, "sceVideocodecOpen", {kCtx, tipo}) && p.r32(kCtx) == 0x05100601, "Open");
    CONFERE(!chamar(p, "sceVideocodecGetEDRAM", {kCtx, tipo}) && chamar(p, "sceVideocodecGetEDRAM", {kCtx, tipo}) == 0x806201FE, "GetEDRAM");
    chamar(p, "sceVideocodecInit", {kCtx, tipo});
    chamar(p, "sceVideocodecGetVersion", {kCtx, tipo});
    CONFERE(p.r32(kCtx + 4) == 0x78, "GetVersion");
    p.w32(kCtx + 16, sai), p.w32(kCtx + 44, lista);
    chamar(p, "sceMpegBaseCscSetPixelMode", {3});
    int proxima = 0;
    const auto uma = [&](uint32_t k) {      // tipo 0: a imagem k da lista, pela conversão do sceMpegbase
        const int l = (int)p.r32(sai + 8), a = (int)p.r32(sai + 12);
        CONFERE(l == 480 && a == 272, "tamanho %dx%d", l, a);
        const uint32_t v[4] = {(uint32_t)a / 16, (uint32_t)l / 16, 0, 0};
        for (uint32_t i = 0; i < 4; i++) p.w32(tijolos + i * 4, v[i]);
        for (uint32_t i = 0; i < 8; i++) p.w32(tijolos + 16 + i * 4, p.r32(lista + k * 0x2C + i * 4));
        CONFERE(!chamar(p, "sceMpegBaseCscAvc", {kTela, 0, 512, tijolos}), "CscAvc");
        const int n = numero(l, [&](int x) { return p.r8(kTela + (uint32_t)(a / 2 * 512 + x) * 4 + 1) >= 128; });
        CONFERE(n == proxima, "saiu a imagem %d, esperava %d", n, proxima);
        proxima++;
    };
    for (size_t i = 0; i < m.u.size(); i++) {
        const Bytes u = em_codigos(m.u[i].data(), m.u[i].size(), m.c, !i);
        std::memcpy(p.ptr(kDados, (uint32_t)u.size()), u.data(), u.size());
        p.w32(kCtx + 36, kDados), p.w32(kCtx + 40, (uint32_t)u.size());
        if (com_estado && i % 9 == 5) salvar_e_carregar(p);
        const uint32_t r = chamar(p, "sceVideocodecDecode", {kCtx, tipo});
        CONFERE(!r, "Decode %08x na unidade %zu", r, i);
        const bool espera = (int)i >= segura;
        if (!tipo) {
            CONFERE(p.r32(sai + 32) == (uint32_t)espera && p.r32(sai + 36) == (uint32_t)!espera, "unidade %zu: %u imagens", i, p.r32(sai + 32));
            if (p.r32(sai + 32)) uma(0);
        } else {
            CONFERE(p.r32(sai + 60) == (espera ? 2u : 1u), "unidade %zu: situação %u", i, p.r32(sai + 60));
            if (p.r32(sai + 60) != 2) continue;
            const uint32_t l = p.r32(sai + 48), a = p.r32(sai + 52), y = p.r32(sai + 84);
            const int n = numero((int)l, [&](int x) { return p.r8(y + a / 2 * p.r32(sai + 96) + (uint32_t)x) >= 128; });
            CONFERE(n == proxima, "saiu a imagem %d, esperava %d", n, proxima);
            proxima++;
        }
    }
    if (!tipo) {
        p.w32(kCtx + 40, 0);
        CONFERE(chamar(p, "sceVideocodecDecode", {kCtx, 0}) == 0x80628002, "unidade vazia");
        chamar(p, "sceVideocodecStop", {kCtx, 0});
        CONFERE(p.r32(sai + 32) == (uint32_t)segura, "o Stop soltou %u imagens", p.r32(sai + 32));
        for (uint32_t k = 0; k < p.r32(sai + 32); k++) uma(k);
        CONFERE(proxima == (int)m.u.size(), "%d imagens de %zu", proxima, m.u.size());
    }
    chamar(p, "sceVideocodecDelete", {kCtx, tipo});
    CONFERE(!chamar(p, "sceVideocodecReleaseEDRAM", {kCtx}) && !p.r32(kCtx + 92), "ReleaseEDRAM");
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("uso: teste_psp_midia <pasta tests do pspautotests>\n"), 2;
    const std::string t = argv[1];
    for (const char* n : {"aac_64k", "aac_128k", "aac_192k"}) {
        const Bytes d = arquivo(t + "/audio/audiocodec/" + n + ".aac");
        if (d.empty()) return std::printf("FALTA %s\n", n), 1;
        aac(d, 1, false), aac(d, 2, true);
    }
    const Bytes tres = arquivo(t + "/video/mp4/hold/ref1.mp4"), nenhuma = arquivo(t + "/video/mp4/hold/ref1hrd.mp4"), b = arquivo(t + "/video/mp4/hold/ref3b1hrd.mp4");
    if (tres.empty() || nenhuma.empty() || b.empty()) return std::printf("FALTAM os MP4\n"), 1;
    for (uint32_t tipo : {0u, 1u}) codec(tres, tipo, 3, false), codec(nenhuma, tipo, 0, false), codec(b, tipo, 1, true);
    std::printf(falhas ? "FALHOU: %d\n" : "PASSOU\n", falhas);
    return falhas != 0;
}
