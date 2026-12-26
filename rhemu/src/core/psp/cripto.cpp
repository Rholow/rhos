// RH-Emu — PSP: executáveis ~PSP e dados salvos cifrados (D-375, D-376).
//
// O motor KIRK e o PrxDecrypter são do PPSSPP (third_party/ppsspp-crypto). A cifra dos dados salvos foi escrita aqui em
// cima dele; as constantes e a ordem das contas (a biblioteca sceChnnlsv do PSP) vêm de Core/HLE/sceChnnlsv.cpp do mesmo
// projeto (GPL 2.0 ou mais nova): um AES-CMAC e um AES em modo contador, com um XOR antes e depois conforme o modo.
#include "cripto.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "Core/ELF/PrxDecrypter.h"
#include "ext/libkirk/kirk_engine.h"
#include "miniz.h"

namespace rhemu::psp {

namespace {

uint32_t le32(const uint8_t* d) { return (uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24; }

// ~SCE é um envelope na frente do ~PSP; o segundo número diz o tamanho dele.
std::span<const uint8_t> sem_envelope(std::span<const uint8_t> d) {
    if (d.size() >= 8 && !std::memcmp(d.data(), "~SCE", 4)) {
        const uint32_t n = le32(&d[4]);
        return n >= 8 && n < d.size() ? d.subspan(n) : std::span<const uint8_t>{};
    }
    return d;
}

bool abrir_gzip(std::vector<uint8_t>& d, size_t max) {
    if (d.size() < 18 || d[2] != 8) return false;
    size_t i = 10;
    const uint8_t m = d[3];
    if (m & 4) i += 2u + d[10] + ((size_t)d[11] << 8);
    for (int k = 0; k < 2; k++)  // nome e comentário, terminados em zero
        if (m & (k ? 16 : 8)) {
            while (i < d.size() && d[i]) i++;
            i++;
        }
    if (m & 2) i += 2;
    if (i >= d.size()) return false;
    std::vector<uint8_t> o(max);
    const size_t n = tinfl_decompress_mem_to_mem(o.data(), o.size(), &d[i], d.size() - i, 0);
    if (n == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) return false;
    o.resize(n);
    d = std::move(o);
    return true;
}

}  // namespace

bool e_psp(std::span<const uint8_t> d) {
    d = sem_envelope(d);
    return d.size() >= 0x150 && !std::memcmp(d.data(), "~PSP", 4);
}
std::string nome_psp(std::span<const uint8_t> d) {
    d = sem_envelope(d);
    if (d.size() < 0x150) return {};
    const auto* p = reinterpret_cast<const char*>(&d[10]);
    return {p, std::find(p, p + 28, '\0')};
}
bool do_nucleo_psp(std::span<const uint8_t> d) {
    d = sem_envelope(d);
    return d.size() >= 0x150 && (d[5] & 0x10);
}

std::vector<uint8_t> abrir_psp(std::span<const uint8_t> d, std::string& erro) {
    if (!e_psp(d)) return erro = "o executável ~PSP está cortado", std::vector<uint8_t>{};
    d = sem_envelope(d);
    const uint32_t elf = le32(&d[0x28]), psp = le32(&d[0x2C]);
    const bool comprimido = d[6] & 1;
    constexpr uint32_t kMax = 64u << 20;
    if (psp < 0x150 || psp > d.size() || psp > kMax || elf > kMax)
        return erro = "o executável ~PSP está cortado (o arquivo tem menos bytes do que o cabeçalho diz)", std::vector<uint8_t>{};
    std::vector<uint8_t> o(psp);
    const int n = pspDecryptPRX(d.data(), o.data(), psp);
    const uint8_t* q = psp > 0x154 ? &d[0x150] : nullptr;
    if (n > 0) {
        o.resize(std::min((uint32_t)n, psp));
    } else if (q && (!std::memcmp(q, "\x7f" "ELF", 4) || (comprimido && q[0] == 0x1F && q[1] == 0x8B))) {
        o.assign(q, d.data() + psp);  // só o cabeçalho ~PSP, com o programa aberto depois dele
    } else {
        char b[160];
        if (pspLooksSignChecked(d.data()))
            std::snprintf(b, sizeof b, "o executável ~PSP foi amarrado a um PSP só (cópia da memória interna) e não abre em outro aparelho");
        else
            std::snprintf(b, sizeof b, "não consegui descriptografar o executável ~PSP (tag %08X, erro %d): cópia com defeito ou formato que falta",
                          (unsigned)le32(&d[0xD0]), n);
        erro = b;
        return {};
    }
    if (o.size() > 4 && !std::memcmp(o.data(), "KL", 2) && o[3] == 'E')
        return erro = "o executável ~PSP usa a compressão KL4E, que o RH-Emu ainda não abre", std::vector<uint8_t>{};
    if (o.size() > 2 && o[0] == 0x1F && o[1] == 0x8B && !abrir_gzip(o, std::max(elf, psp)))
        return erro = "o executável ~PSP abriu, mas a parte comprimida está com defeito", std::vector<uint8_t>{};
    if (o.size() < 52 || std::memcmp(o.data(), "\x7f" "ELF", 4))
        return erro = "o executável ~PSP abriu, mas não tem um programa dentro", std::vector<uint8_t>{};
    return o;
}

bool elf_presta(std::span<const uint8_t> d, std::string& erro) {
    if (d.size() < 52 || std::memcmp(d.data(), "\x7f" "ELF", 4)) return erro = "não é um programa de PSP", false;
    const uint32_t po = le32(&d[28]), np = le32(&d[44]) & 0xFFFF;
    bool tem = false;
    for (uint32_t i = 0; i < np; i++) {
        const uint64_t q = (uint64_t)po + 32 * i;
        if (q + 32 > d.size()) return erro = "o programa está cortado", false;
        if (le32(&d[q]) != 1) continue;
        if ((uint64_t)le32(&d[q + 4]) + le32(&d[q + 16]) > d.size()) return erro = "o programa está cortado", false;
        tem |= le32(&d[q + 20]) != 0;
    }
    if (!tem) erro = "o programa está vazio";
    return tem;
}

// ------------------------------------------------------------------ dados salvos
namespace {

constexpr uint8_t kResumo3[16] = {0xFA, 0xAA, 0x50, 0xEC, 0x2F, 0xDE, 0x54, 0x93, 0xAD, 0x14, 0xB2, 0xCE, 0xA5, 0x30, 0x05, 0xDF};
constexpr uint8_t kResumo5[16] = {0xCB, 0x15, 0xF4, 0x07, 0xF9, 0x6A, 0x52, 0x3C, 0x04, 0xB9, 0xB2, 0xEE, 0x5C, 0x53, 0xFA, 0x86};
constexpr uint8_t kFora3[16] = {0x36, 0xA5, 0x3E, 0xAC, 0xC5, 0x26, 0x9E, 0xA3, 0x83, 0xD9, 0xEC, 0x25, 0x6C, 0x48, 0x48, 0x72};
constexpr uint8_t kDentro3[16] = {0xD8, 0xC0, 0xB0, 0xF3, 0x3E, 0x6B, 0x76, 0x85, 0xFD, 0xFB, 0x4D, 0x7D, 0x45, 0x1E, 0x92, 0x03};
constexpr uint8_t kFora5[16] = {0x70, 0x44, 0xA3, 0xAE, 0xEF, 0x5D, 0xA5, 0xF2, 0x85, 0x7F, 0xF2, 0xD6, 0x94, 0xF5, 0x36, 0x3B};
constexpr uint8_t kDentro5[16] = {0xEC, 0x6D, 0x29, 0x59, 0x26, 0x35, 0xA5, 0x7F, 0x97, 0x2A, 0x0D, 0xBC, 0xA3, 0x26, 0x33, 0x00};

void mistura(uint8_t* a, const uint8_t* b) {
    for (int i = 0; b && i < 16; i++) a[i] ^= b[i];
}
// Os modos pares passam pela chave de cada PSP; os ímpares, por uma chave igual em todos.
int chave_resumo(int modo) {
    constexpr int k[7] = {16, 3, 5, 12, 13, 16, 17};
    return k[modo];
}
struct Fluxo {
    const uint8_t *fora, *dentro;
    int k1, k2;
    explicit Fluxo(int modo)
        : fora(modo == 3 ? kFora3 : modo == 5 ? kFora5 : nullptr), dentro(modo == 3 ? kDentro3 : modo == 5 ? kDentro5 : nullptr),
          k1(modo == 1 ? 4 : modo == 3 ? 14 : 18), k2(modo == 1 ? 83 : modo == 3 ? 87 : 100) {}
    // A mesma conta cifra e decifra: um contador passado pelo AES e misturado com os dados. n é múltiplo de 16.
    void passar(uint8_t* d, size_t n, const uint8_t* inicio, const uint8_t* chave) const {
        uint8_t b[16], ant[16] = {};
        std::memcpy(b, inicio, 16);
        mistura(b, chave), mistura(b, dentro);
        kirk7(b, b, 16, k1);
        mistura(b, fora);
        AES_ctx a;
        AES_set_key(&a, kirk_4_7_get_key(k2), 128);
        for (size_t i = 0; i < n; i += 16) {
            const uint32_t c = (uint32_t)(i / 16) + 1;
            uint8_t x[16];
            std::memcpy(b + 12, &c, 4);
            AES_decrypt(&a, b, x);
            mistura(x, ant), mistura(d + i, x);
            std::memcpy(ant, b, 16);
        }
    }
};

}  // namespace

Bloco16 resumo_save(int modo, std::span<const uint8_t> d, const uint8_t* chave) {
    const int k = chave_resumo(modo);
    AES_ctx a;
    AES_set_key(&a, kirk_4_7_get_key(k), 128);
    Bloco16 r{};
    AES_CMAC(&a, d.data(), (int)d.size(), r.data());
    mistura(r.data(), modo == 3 || modo == 4 ? kResumo3 : modo == 5 || modo == 6 ? kResumo5 : nullptr);
    if (modo && !(modo & 1)) {
        KirkState s{};
        kirk_init(&s);
        uint8_t b[sizeof(KIRK_AES128CBC_HEADER) + 16] = {};
        const KIRK_AES128CBC_HEADER h{KIRK_MODE_ENCRYPT_CBC, 0, 0, 0x100, 16};
        std::memcpy(b, &h, sizeof h), std::memcpy(b + sizeof h, r.data(), 16);
        kirk_sceUtilsBufferCopyWithRange(&s, b, sizeof b, b, sizeof b, KIRK_CMD_ENCRYPT_IV_FUSE);
        AES_encrypt(&a, b + sizeof h, r.data());
    }
    if (chave) mistura(r.data(), chave), AES_encrypt(&a, r.data(), r.data());
    return r;
}

std::vector<uint8_t> cifrar_save(int modo, std::span<const uint8_t> d, const uint8_t* chave, uint64_t semente, Bloco16& resumo) {
    std::vector<uint8_t> o(16 + ((d.size() + 15) & ~(size_t)15));
    if (!d.empty()) std::memcpy(&o[16], d.data(), d.size());
    // O começo: 12 bytes que mudam a cada gravação e 4 zeros, cifrados.
    SHA_CTX s;
    uint8_t h[20];
    SHAInit(&s);
    SHAUpdate(&s, reinterpret_cast<const uint8_t*>(&semente), 8), SHAUpdate(&s, d.data(), (int)d.size());
    SHAFinal(h, &s);
    std::memcpy(o.data(), h, 12);
    const Fluxo f(modo);
    mistura(o.data(), f.fora);
    kirk4(o.data(), o.data(), 16, f.k1);
    mistura(o.data(), f.dentro);
    f.passar(o.data() + 16, o.size() - 16, o.data(), chave);
    std::fill(o.begin() + 16 + (long)d.size(), o.end(), (uint8_t)0);
    resumo = resumo_save(modo, o, chave);
    o.resize(16 + d.size());
    return o;
}

bool decifrar_save(int modo, std::span<const uint8_t> d, const uint8_t* chave, const uint8_t* resumo, std::vector<uint8_t>& fora) {
    fora.clear();
    if (d.size() <= 16 || d.size() > (size_t)1 << 28) return false;  // nenhum save do PSP chega perto de 256 MB
    std::vector<uint8_t> o((d.size() + 15) & ~(size_t)15);
    std::memcpy(o.data(), d.data(), d.size());
    const bool certo = !resumo || !std::memcmp(resumo_save(modo, o, chave).data(), resumo, 16);
    Fluxo(modo).passar(o.data() + 16, o.size() - 16, o.data(), chave);
    fora.assign(o.begin() + 16, o.begin() + (long)d.size());
    return certo;
}

void assinar_sfo(std::vector<uint8_t>& sfo, size_t onde, int modo) {
    if (onde + 128 > sfo.size()) return;
    const size_t n = sfo.size();
    sfo.resize((n + 15) & ~(size_t)15);
    std::fill_n(sfo.begin() + (long)onde, 128, (uint8_t)0);
    const auto por = [&](size_t o, int m) {
        const Bloco16 r = resumo_save(m, sfo, nullptr);
        std::copy(r.begin(), r.end(), sfo.begin() + (long)(onde + o));
    };
    por(0x20, modo & 4 ? 6 : modo & 2 ? 4 : 2);
    sfo[onde] = (uint8_t)(1 | (modo & 6) << 4);
    if (modo & 6) por(0x70, modo & 4 ? 5 : 3);
    por(0x10, 1);
    sfo.resize(n);
}

}  // namespace rhemu::psp
