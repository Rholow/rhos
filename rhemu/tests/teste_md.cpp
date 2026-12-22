// RH-Emu — teste dos núcleos de Mega Drive, Master System e Game Gear (S4b, D-82): as CPUs traduzidas (68000 e Z80)
// com o VDP e o PSG derivados do ares e o som FM do ymfm.
//  1. exemplos do SGDK (MIT): planos, sprites, sombra e brilho, rolagem por linha, interrupção
//     de linha, som FM. Cada tela tem um hash fixo, conferido ponto a ponto com o Genesis Plus GX (D-82);
//  2. SMS Test Suite e GG Test Suite (sverx): as telas de cores, grade e sprites;
//  3. a CPU de referência e o modo de comparação dão os mesmos quadros; estado, SRAM e cache em disco funcionam.
// Uso: teste_md <pasta tests/externos> <pasta temporária> [rápido]
#include <cstdio>
#include <filesystem>

#include "consoles.hpp"

using namespace consoles;
using rhemu::BotaoB;
using rhemu::BotaoBaixo;

namespace {

std::string pasta;
bool rapido = false;

struct Tela { int quadro; uint64_t hash; };

// Desce `n` linhas do menu e entra, `n` = ordem do item (nas suítes do sverx).
std::function<uint32_t(int)> menu(int pai, int n) {
    return [=](int q) -> uint32_t {
        if (q < 60) return 0;
        const int k = (q - 60) / 12, d = (q - 60) % 12;
        if (d >= 4) return 0;
        const int toques[] = {pai, 1, n, 1};
        int soma = 0;
        for (int p = 0; p < 4; p++) {
            if (k < soma + toques[p]) return 1u << (p % 2 ? BotaoB : BotaoBaixo);
            soma += toques[p] + 2;  // espera o menu desenhar
            if (k < soma) return 0;
        }
        return 0;
    };
}

void telas(const char* nucleo, const std::string& nome, std::initializer_list<Tela> t, const std::function<uint32_t(int)>& b = {},
           double rms_min = -1) {
    const std::string arq = pasta + "/sega/" + nome;
    if (!tem(arq)) return;
    Jogo j;
    if (!j.abrir(nucleo, arq, {})) return;
    for (const Tela& x : t) {
        if (!j.rodar(x.quadro - (int)j.quadros.size(), b)) return;
        ver(j.c, nome + "." + std::to_string(x.hash & 0xFFFF) + "." + std::to_string(x.quadro));
        CONFERE(j.c.hash() == x.hash, "%s, quadro %d: tela %016llx, o certo é %016llx", nome.c_str(), x.quadro,
                (unsigned long long)j.c.hash(), (unsigned long long)x.hash);
    }
    if (rms_min >= 0) CONFERE(j.c.rms() > rms_min, "%s: som RMS %.0f", nome.c_str(), j.c.rms());
    std::printf("%s: %zu quadros, %ux%u, som RMS %.0f\n", nome.c_str(), j.quadros.size(), j.c.l, j.c.a, j.c.rms());
}

// Tradutor, IR interpretada e referência dão os mesmos quadros; comparação sem diferença; estado.
void motores(const char* nucleo, const std::string& nome, int quadros, const std::function<uint32_t(int)>& b = {}) {
    const std::string arq = pasta + "/sega/" + nome;
    if (!tem(arq)) return;
    Jogo ref, trad, comp;
    if (!ref.abrir(nucleo, arq, {{"cpu", "interpretador"}}) || !trad.abrir(nucleo, arq, {}) ||
        !comp.abrir(nucleo, arq, {{"comparar", "1"}}))
        return;
    // Uma interrupção atendida alguns ciclos depois (o tradutor para no fim do bloco) pode mudar poucos pontos no
    // meio de uma linha: só conta o quadro com mais de 0,1% dos pontos diferentes.
    int fora = 0;
    for (int q = 0; q < quadros; q++) {
        if (!ref.rodar(1, b) || !trad.rodar(1, b)) return;
        size_t n = 0;
        for (size_t k = 0; k < ref.c.tela.size() && k < trad.c.tela.size(); k++) n += ref.c.tela[k] != trad.c.tela[k];
        fora += n * 1000 > ref.c.tela.size() || ref.c.tela.size() != trad.c.tela.size();
    }
    if (!comp.rodar(quadros / 3, b)) return;
    std::printf("%s: %d quadros, %d diferentes da CPU de referência; som RMS %.0f (%.0f)\n", nome.c_str(), quadros, fora,
                trad.c.rms(), ref.c.rms());
    CONFERE(fora * 50 <= quadros, "%s: %d de %d quadros diferentes da CPU de referência", nome.c_str(), fora, quadros);
    CONFERE(std::fabs(trad.c.rms() - ref.c.rms()) <= 0.05 * ref.c.rms() + 1, "%s: som diferente", nome.c_str());
    const double por_quadro = double(trad.c.amostras) / quadros;
    CONFERE(por_quadro > 820 && por_quadro < 895, "%s: amostras por quadro: %.1f", nome.c_str(), por_quadro);
    conferir_estado(trad, 40, b);
}

void gravar(const std::string& arq, const std::vector<uint8_t>& d) {
    if (FILE* f = std::fopen(arq.c_str(), "wb")) {
        std::fwrite(d.data(), 1, d.size(), f);
        std::fclose(f);
    }
}

// Programas nossos, montados à mão: ligam a RAM do cartucho, gravam, leem de volta e gravam o que leram.
void sram(const std::string& tmp) {
    std::filesystem::create_directories(tmp);
    {
        std::vector<uint8_t> r(0x20000, 0);
        const uint8_t vetores[] = {0x00, 0xFF, 0xFE, 0x00, 0x00, 0x00, 0x02, 0x00};
        std::copy(std::begin(vetores), std::end(vetores), r.begin());
        std::memcpy(&r[0x100], "SEGA MEGA DRIVE ", 16);
        const uint8_t ra[] = {'R', 'A', 0xF8, 0x20, 0x00, 0x20, 0x00, 0x01, 0x00, 0x20, 0x3F, 0xFF};
        std::copy(std::begin(ra), std::end(ra), r.begin() + 0x1B0);
        r[0x1F0] = 'U';
        const uint8_t prog[] = {
            0x13, 0xFC, 0x00, 0x01, 0x00, 0xA1, 0x30, 0xF1,  // move.b #1,$A130F1
            0x13, 0xFC, 0x00, 0x5A, 0x00, 0x20, 0x00, 0x01,  // move.b #$5A,$200001
            0x10, 0x39, 0x00, 0x20, 0x00, 0x01,              // move.b $200001,d0
            0x13, 0xC0, 0x00, 0x20, 0x00, 0x03,              // move.b d0,$200003
            0x13, 0xF9, 0x00, 0x20, 0x00, 0x05, 0x00, 0x20, 0x00, 0x07,  // move.b $200005,$200007
            0x60, 0xFE};                                     // bra *
        std::copy(std::begin(prog), std::end(prog), r.begin() + 0x200);
        gravar(tmp + "/sram-md", r);
        Jogo j;
        if (!j.abrir("md", tmp + "/sram-md", {})) return;
        auto s = j.n->memoria_save();
        CONFERE(s.size() == 0x4000, "SRAM do Mega Drive: %zu bytes", s.size());
        if (s.size() < 8) return;
        s[5] = 0x77;  // como o app lendo o .srm
        j.rodar(2);
        CONFERE(s[1] == 0x5A && s[3] == 0x5A && s[7] == 0x77, "SRAM do Mega Drive: %02x %02x %02x", s[1], s[3], s[7]);
    }
    {
        std::vector<uint8_t> r(0x8000, 0);
        const uint8_t prog[] = {0x3E, 0x08, 0x32, 0xFC, 0xFF,  // ld a,8 / ld ($FFFC),a
                                0x3E, 0x5A, 0x32, 0x01, 0x80,  // ld a,$5A / ld ($8001),a
                                0x3A, 0x01, 0x80, 0x32, 0x03, 0x80,  // ld a,($8001) / ld ($8003),a
                                0x3A, 0x05, 0x80, 0x32, 0x07, 0x80,  // ld a,($8005) / ld ($8007),a
                                0x18, 0xFE};                   // jr $
        std::copy(std::begin(prog), std::end(prog), r.begin());
        gravar(tmp + "/sram-sms", r);
        for (const char* n : {"sms", "gg"}) {
            Jogo j;
            if (!j.abrir(n, tmp + "/sram-sms", {})) return;
            auto s = j.n->memoria_save();
            CONFERE(s.size() == 0x8000, "SRAM (%s): %zu bytes", n, s.size());
            if (s.size() < 8) return;
            s[5] = 0x77;
            j.rodar(2);
            CONFERE(s[1] == 0x5A && s[3] == 0x5A && s[7] == 0x77, "SRAM (%s): %02x %02x %02x", n, s[1], s[3], s[7]);
        }
    }
    std::filesystem::remove_all(tmp);
}

void cache(const char* nucleo, const std::string& nome, const std::string& tmp) {
    const std::string arq = pasta + "/sega/" + nome;
    if (!tem(arq)) return;
    std::filesystem::remove_all(tmp);
    std::vector<uint64_t> q[2];
    for (int v = 0; v < 2; v++) {
        Jogo j;
        if (!j.abrir(nucleo, arq, {{"cache", tmp}, {"thread", "1"}}) || !j.rodar(90)) return;
        q[v] = j.quadros;
        const std::string st = j.n->status();
        if (v == 1) CONFERE(st.find(" 0 blocos do cache") == std::string::npos, "nada veio do cache:\n%s", st.c_str());
    }
    CONFERE(q[0] == q[1], "%s: a segunda sessão (com o cache) deu quadros diferentes", nome.c_str());
    std::filesystem::remove_all(tmp);
}

}  // namespace

int main(int argc, char** argv) {
    pasta = argc > 1 ? argv[1] : "tests/externos";
    const std::string tmp = argc > 2 ? argv[2] : "tmp-md";
    rapido = argc > 3;
    telas("md", "sombra-brilho.md", {{60, 0xfe55a3c6f9a3d2b4}, {200, 0xd018d40c517825db}});
    telas("md", "onda.md", {{60, 0x4da5749382de3659}, {200, 0xfc4e6600e27cf850}});
    telas("md", "escala.md", {{200, 0xf79b2e4b1316f1c3}});
    telas("md", "rolagem-linha.md", {{60, 0xb4ebca65c850e191}, {200, 0xa1f8211fed27d1ef}});
    telas("md", "estrelas.md", {{60, 0x653dcd9825df9ea9}, {200, 0x68dc2d79eb423989}});
    telas("md", "cubo.md", {{200, 0x704303dde0d00e1c}});
    telas("md", "sgdk.md", {{200, 0xf16bdf6a3c868fa1}}, {}, 400);
    // Itens do menu "Video Tests": 0 PLUGE, 1 barras de cor, 3 grade, 5 todas as cores, 6 linearidade
    for (const auto& [n, h] : {std::pair{0, uint64_t(0x1420a199a28b8626)}, {1, 0x43b056a62936ef7e},
                              {3, 0xb79b7e5bfaaf4e24}, {5, 0xb3caf9b3bc17f204}, {6, 0x26ac9f38a0029a75}})
        telas("sms", "SMSTestSuite.sms", {{40, 0x9a14fb5f2eb7a995}, {260, h}}, menu(0, n));
    for (const auto& [n, h] : {std::pair{0, uint64_t(0x5309e89ef582bfbf)}, {1, 0xf677c693f83e1681},
                              {3, 0x13713a8101e43216}, {5, 0xf482a05f718c3ec3}, {6, 0x876eb2f6e887398b}})
        telas("gg", "GGTestSuite.gg", {{40, 0x0adbf8f06cfcee2c}, {260, h}}, menu(0, n));
    motores("md", "onda.md", rapido ? 60 : 300);
    motores("md", "sgdk.md", rapido ? 60 : 300);
    motores("sms", "SMSTestSuite.sms", rapido ? 90 : 400, menu(0, 5));
    motores("gg", "GGTestSuite.gg", rapido ? 90 : 400, menu(0, 5));
    cache("md", "sgdk.md", tmp);
    cache("sms", "SMSTestSuite.sms", tmp);
    sram(tmp);
    return fim("teste_md");
}
