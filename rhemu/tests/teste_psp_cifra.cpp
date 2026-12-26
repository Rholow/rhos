// RH-Emu — PSP: executáveis ~PSP e saves cifrados (D-375, D-376). Um programa nosso é criptografado aqui, na hora, no formato
// ~PSP (os cabeçalhos dos discos de cada época), e tem de abrir igual ao aberto. Nenhum jogo comercial.
// Uso: teste_psp_cifra <pasta temporária>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>

#include "../src/core/psp/cripto.hpp"
#include "Core/ELF/PrxDecrypter.cpp"   // o .cpp inteiro: as tabelas de tags são de dentro dele
#include "ext/libkirk/kirk_engine.h"
#include "dados/psp-disco.hpp"
#include "imagens_teste.hpp"
#include "miniz.h"
#include "rhemu/core.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
using namespace rhemu;

namespace {
int falhas = 0;
#define CONFERE(c, ...) \
    do { \
        if (!(c)) falhas++, std::printf("FALHOU (%d): ", __LINE__), std::printf(__VA_ARGS__), std::printf("\n"); \
    } while (0)

uint32_t le32(const uint8_t* d) { uint32_t v; return std::memcpy(&v, d, 4), v; }
void por32(uint8_t* d, uint32_t v) { std::memcpy(d, &v, 4); }
template <size_t N> Bytes bytes(const uint32_t (&w)[N]) { Bytes b(4 * N); return std::memcpy(b.data(), w, b.size()), b; }

Bytes gzip(const Bytes& d) {
    Bytes o = {0x1F, 0x8B, 8, 8, 0, 0, 0, 0, 0, 3, 'r', 'h', 0};
    size_t n = 0;
    void* p = tdefl_compress_mem_to_heap(d.data(), d.size(), &n, TDEFL_DEFAULT_MAX_PROBES);
    o.insert(o.end(), static_cast<uint8_t*>(p), static_cast<uint8_t*>(p) + n);
    mz_free(p);
    o.resize(o.size() + 8);
    por32(&o[o.size() - 8], (uint32_t)mz_crc32(0, d.data(), d.size())), por32(&o[o.size() - 4], (uint32_t)d.size());
    return o;
}

// O cabeçalho ~PSP antes da criptografia.
Bytes cabecalho(const std::string& nome, size_t elf, size_t corpo, bool comprimido) {
    Bytes h(0x150);
    std::memcpy(&h[0], "~PSP", 4), h[6] = comprimido, h[8] = h[9] = 1;
    std::memcpy(&h[10], nome.data(), nome.size());
    h[0x26] = 1, h[0x27] = 1;
    por32(&h[0x28], (uint32_t)elf), por32(&h[0x2C], (uint32_t)(0x150 + ((corpo + 15) & ~size_t(15))));
    por32(&h[0xB0], (uint32_t)corpo);
    return h;
}
Bytes so_cabecalho(const std::string& nome, const Bytes& elf, bool comprimido = false) {
    const Bytes c = comprimido ? gzip(elf) : elf;
    Bytes o = cabecalho(nome, elf.size(), c.size(), comprimido);
    por32(&o[0xD0], 0xDADADAF0);
    o.insert(o.end(), c.begin(), c.end());
    o.resize((o.size() + 15) & ~size_t(15));
    return o;
}

// O bloco do KIRK 1 (chaves, resumos e conteúdo), com o começo do cabeçalho ~PSP guardado antes do conteúdo.
Bytes bloco_kirk(const Bytes& h, const Bytes& corpo) {
    KirkState k{};
    kirk_init(&k);
    const size_t n = (corpo.size() + 15) & ~size_t(15);
    Bytes e(0x90 + 0x80 + n), o(e.size());
    for (int i = 0; i < 32; i++) e[(size_t)i] = (uint8_t)(i * 37 + 11);   // as chaves deste arquivo: qualquer valor serve
    por32(&e[0x60], 1), por32(&e[0x70], (uint32_t)corpo.size()), por32(&e[0x74], 0x80);
    std::memcpy(&e[0x90], h.data(), 0x80), std::copy(corpo.begin(), corpo.end(), e.begin() + 0x110);
    CONFERE(!kirk_CMD0(&k, o.data(), e.data(), (int)e.size(), 0), "KIRK 0");
    return o;
}

// tipo: 0 e 1 (discos de 2004 a 2006, tags curtas e C0CB167C), 2 e 5 (de 2007 em diante, tags D916xxxx e parecidas).
Bytes cifrar(const std::string& nome, const Bytes& elf, uint32_t tag, int tipo, bool comprimido) {
    const Bytes corpo = comprimido ? gzip(elf) : elf;
    Bytes h = cabecalho(nome, elf.size(), corpo.size(), comprimido);
    const TAG_INFO* t1 = GetTagInfo(tag);
    const TAG_INFO2* t2 = GetTagInfo2(tag);
    CONFERE(tipo < 2 ? !!t1 : !!t2, "tag %08X sem chave", tag);
    if (tipo < 2 ? !t1 : !t2) return {};
    const auto* chave = tipo < 2 ? reinterpret_cast<const uint8_t*>(t1->key) : t2->key;
    const int cod = tipo < 2 ? t1->code : t2->code;
    por32(&h[0xD0], tag);
    const Bytes k = bloco_kirk(h, corpo);
    uint8_t x[0x90], b[0x90], sha[20];
    SHA_CTX s;
    SHAInit(&s);
    if (tipo <= 1) {
        // Tipos 0 e 1: o bloco inteiro de 0x90, com a parte de 0x70 misturada; o tipo 1 ainda passa 0xA0 bytes pelo KIRK 4.
        std::memcpy(x, chave, 0x90), std::memcpy(b, k.data(), 0x90);
        for (int i = 0; i < 0x70; i++) b[i] ^= x[i + 0x20];
        kirk4(b, b, 0x70, cod);
        for (int i = 0; i < 0x70; i++) b[i] ^= x[i + 0x14];
        const Bytes zero(0x28);
        SHAUpdate(&s, x, 0x14), SHAUpdate(&s, zero.data(), 0x28), SHAUpdate(&s, b, 0x90), SHAUpdate(&s, h.data(), 0x80);
        SHAFinal(sha, &s);
        uint8_t t[0x14 + 0x28 + 0x90] = {};
        std::memcpy(t, sha, 20), std::memcpy(t + 0x3C, b, 0x90);
        if (tipo == 1) kirk4(t + 0xC, t + 0xC, 0xA0, cod);
        std::memcpy(&h[0xD4], t, 0x3C), std::memcpy(&h[0x110], t + 0x3C, 0x40), std::memcpy(&h[0x80], t + 0x7C, 0x50);
    } else {
        for (int i = 0; i < 0x90; i += 16) std::memcpy(x + i, chave, 16), x[i] = (uint8_t)(i / 16);
        kirk7(x, x, 0x90, cod);
        for (int i = 0; i < 0x40; i++) b[i] = k[(size_t)i] ^ x[0x50 + i];
        kirk4(b, b, 0x40, cod);
        for (int i = 0; i < 0x40; i++) b[i] ^= x[0x10 + i];
        uint8_t t[0x70] = {};   // id, resumo, cabeçalho do KIRK e o começo dos tamanhos
        for (int i = 0; i < 16; i++) t[i] = (uint8_t)(i * 5 + 1);
        std::memcpy(t + 0x24, b, 0x40);
        const Bytes zero(0x58);
        uint8_t meta[16];
        std::memcpy(meta, &k[0x70], 16);
        SHAUpdate(&s, &h[0xD0], 4), SHAUpdate(&s, x, 16), SHAUpdate(&s, zero.data(), 0x58), SHAUpdate(&s, t, 16), SHAUpdate(&s, b, 0x40);
        SHAUpdate(&s, meta, 16), SHAUpdate(&s, h.data(), 0x80);
        SHAFinal(sha, &s);
        std::memcpy(t + 0x10, sha, 20);
        kirk4(t, t, 0x60, cod);   // os últimos 4 bytes do cabeçalho do KIRK ficam de fora
        if (tipo == 5) {          // mais uma volta: o cabeçalho do KIRK e 16 bytes do resumo, com a semente da tag
            const auto semente = [&](uint8_t* d, int n) { for (int i = 0; t2->seed && i < n; i++) d[i] ^= t2->seed[i % 16]; };
            semente(t, 0x60);
            uint8_t v[0x50];
            std::memcpy(v, t + 0x24, 0x40), std::memcpy(v + 0x40, t + 0x10, 16);
            kirk4(v, v, 0x50, cod), semente(v, 0x50);
            std::memcpy(t + 0x24, v, 0x40), std::memcpy(t + 0x10, v + 0x40, 16);
        }
        std::memcpy(&h[0x140], t, 16), std::memcpy(&h[0x12C], t + 0x10, 20);
        std::memcpy(&h[0x80], t + 0x24, 0x30), std::memcpy(&h[0xC0], t + 0x54, 0x10), std::memcpy(&h[0xB0], meta, 16);
    }
    h.insert(h.end(), k.begin() + 0x110, k.end());
    return h;
}
}  // namespace

namespace {
struct Nada final : Saida {
    HashQuadros h;
    void video(const Quadro& q) override { h.somar(q); ultimo.assign(static_cast<const uint8_t*>(q.pixels), static_cast<const uint8_t*>(q.pixels) + q.passo * q.altura); }
    void audio(const int16_t*, size_t) override {}
    Bytes ultimo;
};
std::string tmp;
std::string gravar(const std::string& nome, const Bytes& d) {
    std::ofstream(tmp + "/" + nome, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), (std::streamsize)d.size());
    return tmp + "/" + nome;
}
// Roda 20 quadros e devolve o hash; 0 = não abriu (com o motivo em erro). cor = um ponto do último quadro.
uint64_t jogar(const std::string& arq, std::string& erro, uint32_t* cor = nullptr) {
    Pastas p;
    p.dados = tmp + "/dados";
    auto c = abrir_nucleo("psp", p, erro);
    c->definir_opcao("teste", "1"), c->definir_opcao("video3d", "processador");
    if (!c->carregar_jogo(arq, erro)) return 0;
    Nada s;
    for (int i = 0; i < 20; i++) c->rodar_quadro(s);
    if (cor && s.ultimo.size() > 4) *cor = le32(s.ultimo.data()) & 0xFFFFFF;
    return s.h.acumulado();
}
Bytes disco(const Bytes& boot, const Bytes& eboot, const Bytes& modulo) {
    std::vector<ArqIso> v = {{"UMD_DATA.BIN", Bytes(16, 0x41)}, {"PSP_GAME/PARAM.SFO", Bytes(64)}};
    if (!boot.empty()) v.push_back({"PSP_GAME/SYSDIR/BOOT.BIN", boot});
    v.push_back({"PSP_GAME/SYSDIR/EBOOT.BIN", eboot});
    v.push_back({"PSP_GAME/USRDIR/MOD.PRX", modulo});
    return montar_iso(v);
}

void executaveis() {
    const Bytes jogo = bytes(kPspDisco), mod = bytes(kPspModulo);
    std::string erro;
    struct { uint32_t tag; int tipo; } const k[] = {{0x08000000, 0}, {0xC0CB167C, 1}, {0xD91612F0, 2}, {0xD91609F0, 2}, {0x2FD311F0, 5}};
    for (const auto& c : k)
        for (bool z : {false, true}) {
            const Bytes e = cifrar("RhemuPsp", jogo, c.tag, c.tipo, z);
            CONFERE(psp::e_psp(e) && psp::nome_psp(e) == "RhemuPsp", "tag %08X: cabeçalho", c.tag);
            CONFERE(std::search(e.begin() + 0x150, e.end(), jogo.begin(), jogo.begin() + 64) == e.end(), "tag %08X: o programa ficou aberto no arquivo", c.tag);
            const Bytes a = psp::abrir_psp(e, erro);
            CONFERE(a.size() >= jogo.size() && std::equal(jogo.begin(), jogo.end(), a.begin()), "tag %08X, tipo %d%s: %s", c.tag, c.tipo, z ? ", gzip" : "", erro.c_str());
            // Um byte trocado no conteúdo ou no cabeçalho: erro com motivo, nunca um programa quebrado.
            for (size_t o : {size_t(0x90), size_t(0x160)}) {
                Bytes r = e;
                r[o] ^= 1, erro.clear();
                CONFERE(psp::abrir_psp(r, erro).empty() && !erro.empty(), "tag %08X: arquivo com defeito em %zx passou", c.tag, o);
            }
        }
    for (bool z : {false, true}) CONFERE(psp::abrir_psp(so_cabecalho("RhemuPsp", jogo, z), erro).size() >= jogo.size(), "só o cabeçalho: %s", erro.c_str());
    Bytes cortado = cifrar("RhemuPsp", jogo, 0xC0CB167C, 1, false);
    cortado.resize(cortado.size() - 32);
    CONFERE(psp::abrir_psp(cortado, erro).empty() && erro.find("cortado") != erro.npos, "cortado: %s", erro.c_str());

    // O jogo inteiro: aberto, criptografado, com o BOOT.BIN zerado, e com o EBOOT.BIN do dono ao lado.
    const Bytes ce = cifrar("RhemuPsp", jogo, 0xC0CB167C, 1, true), cm = cifrar("RhemuModulo", mod, 0xD91612F0, 2, false), zero(4096);
    uint32_t cor = 0, cor2 = 0;
    const uint64_t certo = jogar(gravar("aberto.iso", disco({}, jogo, mod)), erro, &cor);
    CONFERE(certo && cor != 0xFF0000 && cor != 0x7F0000 && cor, "o programa aberto não desenhou (cor %06X): %s", cor, erro.c_str());
    CONFERE(jogar(gravar("cifrado.iso", disco({}, ce, cm)), erro, &cor2) == certo, "o criptografado saiu diferente (cor %06X, era %06X): %s", cor2, cor, erro.c_str());
    CONFERE(jogar(gravar("zerado.iso", disco(zero, ce, cm)), erro) == certo, "com o BOOT.BIN zerado: %s", erro.c_str());
    CONFERE(jogar(gravar("boot.iso", disco(jogo, zero, cm)), erro) == certo, "pelo BOOT.BIN: %s", erro.c_str());
    Bytes ruim = ce;
    ruim[0x200] ^= 0x55;
    CONFERE(!jogar(gravar("ruim.iso", disco(zero, ruim, cm)), erro) && erro.find("~PSP") != erro.npos, "o EBOOT com defeito não disse o motivo: %s", erro.c_str());
    gravar("ruim.EBOOT.BIN", jogo);
    CONFERE(jogar(tmp + "/ruim.iso", erro) == certo, "com o EBOOT.BIN ao lado: %s", erro.c_str());
    // Um módulo que não abre não derruba o jogo: ele segue sem o módulo, na outra cor.
    Bytes mr = cm;
    mr[0x200] ^= 0x55;
    CONFERE(jogar(gravar("semmod.iso", disco({}, ce, mr)), erro, &cor2) && (cor2 == 0xFF0000 || cor2 == 0x7F0000), "sem o módulo: cor %06X, %s", cor2, erro.c_str());
}

void saves() {
    uint8_t chave[16];
    for (int i = 0; i < 16; i++) chave[i] = (uint8_t)(i * 13 + 5);
    for (int modo : {1, 3, 5})
        for (size_t n : {size_t(1), size_t(16), size_t(1000), size_t(2048), size_t(70001)}) {
            Bytes d(n), f;
            for (size_t i = 0; i < n; i++) d[i] = (uint8_t)(i * 7 + (i >> 8));
            const uint8_t* k = modo > 1 ? chave : nullptr;
            psp::Bloco16 r, r2;
            const Bytes c = psp::cifrar_save(modo, d, k, 1, r), c2 = psp::cifrar_save(modo, d, k, 2, r2);
            CONFERE(c.size() == n + 16 && c != c2, "modo %d, %zu bytes: tamanho ou começo", modo, n);
            CONFERE(psp::decifrar_save(modo, c, k, r.data(), f) && f == d, "modo %d, %zu bytes: não voltou igual", modo, n);
            CONFERE(!psp::decifrar_save(modo, c, k, r2.data(), f), "modo %d: resumo errado passou", modo);
        }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    tmp = argv[1];
    fs::remove_all(tmp), fs::create_directories(tmp);
    executaveis(), saves();
    fs::remove_all(tmp);
    std::printf(falhas ? "%d falha(s)\n" : "teste_psp_cifra: tudo certo\n", falhas);
    return falhas ? 1 : 0;
}
