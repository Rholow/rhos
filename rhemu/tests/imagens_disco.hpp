// RH-Emu — embala imagens de disco nos testes (D-120): .cso e .chd sem compressão (formato 5), montados na hora. Os .chd
// comprimidos dos testes foram feitos pelo chdman do MAME a partir das imagens daqui (dados/imagens.sh).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "miniz.h"

namespace imagens_disco {
using Bytes = std::vector<uint8_t>;
inline void p32(Bytes& v, uint32_t x) { for (int k = 0; k < 4; k++) v.push_back((uint8_t)(x >> 8 * k)); }
inline void b32(Bytes& v, uint32_t x) { for (int k = 3; k >= 0; k--) v.push_back((uint8_t)(x >> 8 * k)); }
inline void b64(Bytes& v, uint64_t x) { b32(v, (uint32_t)(x >> 32)), b32(v, (uint32_t)x); }

// Bloco que não diminui vai sem compressão, como fazem os programas de .cso.
inline Bytes cso(const Bytes& iso, uint32_t bloco = 2048, int alinha = 0) {
    Bytes v = {'C', 'I', 'S', 'O'};
    p32(v, 24), p32(v, (uint32_t)iso.size()), p32(v, 0), p32(v, bloco);
    v.push_back(1), v.push_back((uint8_t)alinha), v.push_back(0), v.push_back(0);
    const size_t n = (iso.size() + bloco - 1) / bloco;
    std::vector<uint32_t> indice;
    Bytes d;
    const size_t ini = 24 + (n + 1) * 4;
    const auto alinhar = [&] { while ((ini + d.size()) & ((1u << alinha) - 1)) d.push_back(0); };
    for (size_t b = 0; b < n; b++) {
        alinhar();
        const uint8_t* p = &iso[b * bloco];
        const size_t t = std::min<size_t>(bloco, iso.size() - b * bloco);
        size_t c = 0;
        void* z = tdefl_compress_mem_to_heap(p, t, &c, 256);
        const bool cru = !z || c >= t;
        indice.push_back((uint32_t)((ini + d.size()) >> alinha) | (cru ? 0x80000000u : 0));
        if (cru) d.insert(d.end(), p, p + t);
        else d.insert(d.end(), (uint8_t*)z, (uint8_t*)z + c);
        mz_free(z);
    }
    alinhar();
    indice.push_back((uint32_t)((ini + d.size()) >> alinha));
    for (uint32_t x : indice) p32(v, x);
    v.insert(v.end(), d.begin(), d.end());
    return v;
}

// `faixas`: os textos CHT2 (CD) ou nada (DVD).
inline Bytes chd(Bytes dados, uint32_t bloco, uint32_t unidade, const std::vector<std::string>& faixas) {
    const uint64_t total = dados.size();
    while (dados.size() % bloco) dados.push_back(0);
    const size_t n = dados.size() / bloco;
    Bytes meta;
    const size_t mapa = 124 + 0, ini_meta = mapa + n * 4;
    const std::vector<std::string> itens = faixas.empty() ? std::vector<std::string>{""} : faixas;
    for (size_t k = 0; k < itens.size(); k++) {
        const uint32_t t = (uint32_t)itens[k].size() + 1;
        const uint64_t prox = ini_meta + meta.size() + 16 + t;
        for (char c : std::string(faixas.empty() ? "DVD " : "CHT2")) meta.push_back((uint8_t)c);
        b32(meta, 0x01000000u | t), b64(meta, k + 1 < itens.size() ? prox : 0);
        meta.insert(meta.end(), itens[k].begin(), itens[k].end()), meta.push_back(0);
    }
    size_t ini = ini_meta + meta.size();
    ini = (ini + bloco - 1) / bloco * bloco;
    Bytes v;
    for (char c : std::string("MComprHD")) v.push_back((uint8_t)c);
    b32(v, 124), b32(v, 5);
    for (int k = 0; k < 4; k++) b32(v, 0);
    b64(v, total), b64(v, mapa), b64(v, ini_meta), b32(v, bloco), b32(v, unidade);
    v.resize(124);
    for (size_t k = 0; k < n; k++) b32(v, (uint32_t)(ini / bloco + k));
    v.insert(v.end(), meta.begin(), meta.end());
    v.resize(ini);
    v.insert(v.end(), dados.begin(), dados.end());
    return v;
}

// Um CD de setores de 2.352 bytes: cada faixa enche até um múltiplo de 4 setores, e o áudio tem os bytes trocados.
struct FaixaCd { size_t setores; bool audio; int pausa; };
inline Bytes chd_de_cd(const Bytes& bin, const std::vector<FaixaCd>& fs) {
    Bytes d;
    std::vector<std::string> t;
    size_t o = 0;
    for (size_t k = 0; k < fs.size(); k++) {
        for (size_t s = 0; s < (fs[k].setores + 3) / 4 * 4; s++) {
            const size_t i = d.size();
            d.resize(i + 2448);
            if (s >= fs[k].setores) continue;
            std::memcpy(&d[i], &bin[o], 2352), o += 2352;
            if (fs[k].audio) for (size_t b = 0; b < 2352; b += 2) std::swap(d[i + b], d[i + b + 1]);
        }
        const std::string tipo = fs[k].audio ? "AUDIO" : "MODE2_RAW";
        t.push_back("TRACK:" + std::to_string(k + 1) + " TYPE:" + tipo + " SUBTYPE:NONE FRAMES:" + std::to_string(fs[k].setores) + " PREGAP:" + std::to_string(fs[k].pausa) +
                    " PGTYPE:" + (fs[k].pausa ? "V" : "") + tipo + " PGSUB:NONE POSTGAP:0");
    }
    return chd(std::move(d), 2448 * 8, 2448, t);
}

// As duas imagens pequenas que o chdman embalou. Conteúdo misto: repetido, aleatório e senoides, para usar todos os métodos.
inline Bytes conteudo(size_t n, uint32_t semente) {
    Bytes d(n);
    uint32_t x = semente;
    for (size_t k = 0; k < n; k++) {
        const size_t p = k / 4096 % 4;
        x = x * 1664525 + 1013904223;
        d[k] = p == 0 ? (uint8_t)(k >> 5) : p == 1 ? (uint8_t)(x >> 24) : p == 2 ? (uint8_t)"RH-Emu "[k % 7] : 0;
    }
    return d;
}
inline Bytes dvd_pequeno() { return conteudo(24 * 2048, 7); }
constexpr int kCdDados = 26, kCdPausa2 = 3, kCdSom2 = 9, kCdPausa3 = 5, kCdSom3 = 6;   // a pausa da faixa 3 não está no .bin
inline Bytes cd_pequeno() {
    Bytes d;
    for (int s = 0; s < kCdDados; s++) {
        Bytes q(2352);
        std::memset(&q[1], 0xFF, 10);
        q[12] = 0, q[13] = 2, q[14] = (uint8_t)(s / 10 << 4 | s % 10), q[15] = 2, q[18] = q[22] = 8;
        const Bytes c = conteudo(2048, (uint32_t)s + 100);
        std::memcpy(&q[24], c.data(), 2048);
        for (size_t k = 0; k < 280; k++) q[2072 + k] = (uint8_t)(k * 3 + (size_t)s);   // não é o ECC certo: tem de voltar igual assim mesmo
        d.insert(d.end(), q.begin(), q.end());
    }
    int fase = 0;
    for (int s = 0; s < kCdPausa2 + kCdSom2 + kCdSom3; s++)
        for (int k = 0; k < 588; k++) {
            const int a = s < kCdPausa2 ? 0 : (fase = (fase + 331) % 20000) - 10000, b = -a / 2;   // dente de serra: conta inteira
            for (int v : {a, b}) d.push_back((uint8_t)v), d.push_back((uint8_t)(v >> 8));
        }
    return d;
}
inline std::string cue_pequeno(const std::string& bin) {
    return "FILE \"" + bin + "\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 00 00:00:26\n    INDEX 01 00:00:29\n"
           "  TRACK 03 AUDIO\n    PREGAP 00:00:05\n    INDEX 01 00:00:38\n";
}
}  // namespace imagens_disco
