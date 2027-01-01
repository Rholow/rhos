// RH-Emu — o barramento dos controles do Dreamcast (maple) e o cartão de memória, a VMU (D-132). As respostas seguem o MAME
// (sega/mapledev.cpp e dc-ctrl.cpp, BSD-3) e a documentação pública.
#pragma once
#include <cstdint>
#include <vector>

namespace rhemu::dc {

struct Maple {
    static constexpr int kPortas = 2;
    static constexpr uint32_t kVmu = 128 * 1024, kBloco = 512;
    struct Controle { uint16_t botoes = 0xFFFF; uint8_t rt = 0, lt = 0, x = 128, y = 128, x2 = 128, y2 = 128; } c[kPortas];
    struct Estado { uint32_t tela[48]; uint8_t parte; } e{};   // a telinha da VMU
    std::vector<uint8_t> vmu = std::vector<uint8_t>(kVmu);
    bool com_vmu = true;
    // Prompt 4 (D-504): o Puru Puru (o motor) no segundo encaixe de cada controle, só quando o dono quer vibração. Fora do estado
    // salvo. forca: 0 a 1; ms: quanto falta para parar sozinho (0 = até o jogo mandar parar); ast: o tempo que o jogo escolheu.
    bool com_puru = false;
    struct Puru { float forca = 0; uint32_t ms = 0; uint32_t ast_ms = 250; } puru[kPortas];
    void andar_puru(uint32_t ms) {
        for (Puru& u : puru)
            if (u.ms) u.ms = u.ms > ms ? u.ms - ms : 0, u.forca = u.ms ? u.forca : 0;
    }

    void formatar();
    bool formatada() const { return vmu[255 * kBloco] == 0x55 && vmu[255 * kBloco + 15] == 0x55; }
    // Um pedido (cabeçalho e dados, em palavras) e a resposta em `r`; devolve quantas palavras. 0 = ninguém naquele lugar.
    uint32_t atender(const uint32_t* p, uint32_t n, uint32_t* r);
};

}  // namespace rhemu::dc
