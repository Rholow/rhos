// RH-Emu — monta a imagem de CD do teste do PS1 (S4b, D-84): .cue + .bin de 2.352 bytes por setor, com ISO 9660,
// SYSTEM.CNF, um programa, uma trilha de dados conhecida (LBA 60), som XA (LBA 200) e uma faixa de áudio. Tudo é
// nosso; nenhum jogo nem texto de licença entra aqui.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ps1_disco {

constexpr int kDados = 60, kXa = 200, kSetoresXa = 400, kPrograma = 24, kFaixa2 = 750, kPausa = 150, kSetoresAudio = 300;
// Tons: CD 441 Hz à esquerda e 882 Hz à direita; XA 450 Hz e 900 Hz.

struct Imagem {
    std::vector<uint8_t> d;
    uint8_t* setor(int lba) { return d.data() + (size_t)lba * 2352; }
    static uint8_t bcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }
    void cabecalho(int lba, int forma, int arquivo = 0, int canal = 0, int sub = 8, int cod = 0) {
        uint8_t* s = setor(lba);
        std::memset(s + 1, 0xFF, 10);
        const int a = lba + 150;
        s[12] = bcd(a / 4500), s[13] = bcd(a / 75 % 60), s[14] = bcd(a % 75), s[15] = 2;
        for (int k = 16; k < 24; k += 4)
            s[k] = (uint8_t)arquivo, s[k + 1] = (uint8_t)canal, s[k + 2] = (uint8_t)(sub | (forma == 2 ? 0x20 : 0)), s[k + 3] = (uint8_t)cod;
    }
    void gravar(int lba, const std::vector<uint8_t>& v) {
        for (size_t o = 0; o < v.size(); o += 2048) std::memcpy(setor(lba + (int)(o / 2048)) + 24, &v[o], std::min<size_t>(2048, v.size() - o));
    }
};

inline void le_be(uint8_t* p, uint32_t v) {
    for (int k = 0; k < 4; k++) p[k] = (uint8_t)(v >> (8 * k)), p[7 - k] = p[k];
}
inline std::vector<uint8_t> entrada(const std::string& nome, uint32_t lba, uint32_t tam, bool pasta) {
    std::vector<uint8_t> r((33 + nome.size() + 1) & ~size_t(1));
    r[0] = (uint8_t)r.size();
    le_be(&r[2], lba), le_be(&r[10], tam);
    r[18] = 126, r[19] = 1, r[20] = 1;
    r[25] = pasta ? 2 : 0;
    r[28] = r[31] = 1;
    r[32] = (uint8_t)nome.size();
    std::memcpy(&r[33], nome.data(), nome.size());
    return r;
}

// A soma que o programa calcula nos 8 setores de dados.
inline uint32_t palavra_de_dados(uint32_t k) { return k * 0x9E3779B1u ^ k >> 3; }
inline uint32_t soma_certa() {
    uint32_t s = 0;
    for (uint32_t k = 0; k < 8 * 512; k++) s = s * 3 + palavra_de_dados(k);
    return s;
}

// `exe` = arquivo PS-X EXE inteiro.
inline Imagem montar(const std::vector<uint8_t>& exe) {
    Imagem m;
    m.d.assign((size_t)(kFaixa2 + kPausa + kSetoresAudio) * 2352, 0);
    for (int k = 0; k < kFaixa2; k++) m.cabecalho(k, 1);
    // ISO 9660
    std::vector<uint8_t> v(2048);
    v[0] = 1, std::memcpy(&v[1], "CD001", 5), v[6] = 1;
    std::memset(&v[8], ' ', 64);
    std::memcpy(&v[8], "PLAYSTATION", 11);
    std::memcpy(&v[40], "RHEMU", 5);
    le_be(&v[80], kFaixa2);
    v[120] = v[123] = v[124] = v[127] = 1;
    v[128] = 0, v[129] = 8, v[130] = 8, v[131] = 0;
    le_be(&v[132], 10);
    v[140] = 18, v[151] = 19;
    const auto raiz = entrada(std::string(1, '\0'), 22, 2048, true);
    std::copy(raiz.begin(), raiz.end(), v.begin() + 156);
    m.gravar(16, v);
    v.assign(2048, 0);
    v[0] = 255, std::memcpy(&v[1], "CD001", 5), v[6] = 1;
    m.gravar(17, v);
    v.assign(2048, 0);
    v[0] = 1, v[2] = 22, v[6] = 1;
    m.gravar(18, v);
    v.assign(2048, 0);
    v[0] = 1, v[5] = 22, v[7] = 1;
    m.gravar(19, v);
    const std::string cnf = "BOOT = cdrom:\\TESTE.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n";
    v.clear();
    for (const auto& e : {raiz, entrada(std::string(1, '\1'), 22, 2048, true), entrada("DADOS.BIN;1", kDados, 8 * 2048, false),
                          entrada("SYSTEM.CNF;1", 23, (uint32_t)cnf.size(), false), entrada("TESTE.EXE;1", kPrograma, (uint32_t)exe.size(), false)})
        v.insert(v.end(), e.begin(), e.end());
    m.gravar(22, v);
    m.gravar(23, std::vector<uint8_t>(cnf.begin(), cnf.end()));
    m.gravar(kPrograma, exe);
    v.resize(8 * 2048);
    for (uint32_t k = 0; k < 8 * 512; k++) {
        const uint32_t w = palavra_de_dados(k);
        for (int b = 0; b < 4; b++) v[k * 4 + (uint32_t)b] = (uint8_t)(w >> (8 * b));
    }
    m.gravar(kDados, v);
    // XA: estéreo, 4 bits, 37,8 kHz, um setor a cada quatro; os outros são de outro canal, com ruído alto.
    const double pi = 3.14159265358979;
    uint32_t am = 0;
    for (int k = 0; k < kSetoresXa; k++) {
        const bool meu = k % 4 == 0;
        m.cabecalho(kXa + k, 2, 1, meu ? 2 : 3, 0x44, 1);
        uint8_t* s = m.setor(kXa + k) + 24;
        for (int g = 0; g < 18; g++, s += 128) {
            std::memset(s, meu ? 1 : 0, 16);  // filtro 0, deslocamento 1
            for (int u = 0; u < 8; u++)
                for (int w = 0; w < 28; w++) {
                    const uint32_t n = am + (uint32_t)(u >> 1) * 28 + (uint32_t)w;
                    int q = (int)std::lround(6.5 * std::sin(2 * pi * n / (u & 1 ? 42 : 84)));
                    if (!meu) q = (w * 7 + u) % 15 - 7;
                    s[16 + w * 4 + (u >> 1)] |= (uint8_t)((q & 15) << (u & 1 ? 4 : 0));
                }
            if (meu) am += 112;
        }
    }
    // Faixa 2
    for (int n = 0; n < kSetoresAudio * 588; n++) {
        uint8_t* p = m.d.data() + (size_t)(kFaixa2 + kPausa) * 2352 + (size_t)n * 4;
        const int l = (int)std::lround(12000 * std::sin(2 * pi * n / 100)), r = (int)std::lround(12000 * std::sin(2 * pi * n / 50));
        p[0] = (uint8_t)l, p[1] = (uint8_t)(l >> 8), p[2] = (uint8_t)r, p[3] = (uint8_t)(r >> 8);
    }
    return m;
}

// Grava <pasta>/teste.cue e teste.bin (com `dois`, uma faixa em cada .bin). Devolve o caminho do .cue.
inline std::string gravar(const std::string& pasta, const std::vector<uint8_t>& exe, bool dois = false) {
    const Imagem m = montar(exe);
    const size_t corte = (size_t)kFaixa2 * 2352;
    auto arq = [&](const std::string& n, const uint8_t* p, size_t t) {
        if (FILE* f = std::fopen((pasta + "/" + n).c_str(), "wb")) {
            std::fwrite(p, 1, t, f);
            std::fclose(f);
        }
    };
    std::string cue;
    if (dois) {
        arq("dados.bin", m.d.data(), corte);
        arq("som.bin", m.d.data() + corte, m.d.size() - corte);
        cue = "FILE \"dados.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
              "FILE \"som.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n";
    } else {
        arq("teste.bin", m.d.data(), m.d.size());
        cue = "FILE \"teste.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
              "  TRACK 02 AUDIO\n    INDEX 00 00:10:00\n    INDEX 01 00:12:00\n";
    }
    const std::string nome = dois ? "dois.cue" : "teste.cue";
    arq(nome, reinterpret_cast<const uint8_t*>(cue.data()), cue.size());
    return pasta + "/" + nome;
}

// Embrulha um programa cru num PS-X EXE.
inline std::vector<uint8_t> exe_de(const uint32_t* w, size_t n, uint32_t end) {
    std::vector<uint8_t> e(2048 + ((n * 4 + 2047) & ~size_t(2047)));
    std::memcpy(e.data(), "PS-X EXE", 8);
    const uint32_t cab[][2] = {{0x10, end}, {0x18, end}, {0x1C, (uint32_t)e.size() - 2048}, {0x30, 0x801FFF00}};
    for (const auto& [o, v] : cab) std::memcpy(&e[o], &v, 4);
    std::memcpy(&e[2048], w, n * 4);
    return e;
}

}  // namespace ps1_disco
