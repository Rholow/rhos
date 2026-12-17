// RH-Emu — ROM de estresse do NES para os testes do cache (S3) e do Pré-converter (S3b).
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

// ROM de estresse (gerada aqui, livre, nunca vai para o git): UxROM (mapper 2) com 16 bancos de 16 KB.
// Os bancos 0 a 14 são uma corrente de blocos curtos e todos diferentes (0 ou 1 instrução sorteada + JMP
// para o próximo); a cada 32 blocos novos, um JSR para um laço de espera no banco fixo (código já
// traduzido). Assim cada quadro roda ~1.100 blocos nunca vistos e o resto do tempo em código conhecido,
// como um jogo grande entrando numa fase nova. O banco fixo ($C000) passa por todos os bancos em volta.
// São ~60 mil blocos.
inline std::vector<uint8_t> rom_estresse() {
    constexpr int kBancos = 16, kPorTrecho = 32;
    std::vector<uint8_t> rom(16 + kBancos * 0x4000, 0xEA);
    const uint8_t cab[16] = {'N', 'E', 'S', 0x1A, kBancos, 0, 0x20, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    std::memcpy(rom.data(), cab, 16);
    uint32_t sorteio = 12345;
    auto sorte = [&](uint32_t n) {
        sorteio = sorteio * 1103515245u + 12345u;
        return (sorteio >> 16) % n;
    };
    const uint32_t volta = 0xC00E, espera = 0xC020;
    for (int k = 0; k < kBancos - 1; k++) {
        uint8_t* b = rom.data() + 16 + k * 0x4000;
        uint32_t pos = 0;
        int no_trecho = 0;
        while (pos + 2 + 3 + 3 + 3 < 0x4000 - 16) {
            if (++no_trecho == kPorTrecho) {
                no_trecho = 0;
                b[pos++] = 0x20;  // JSR espera
                b[pos++] = (uint8_t)espera;
                b[pos++] = (uint8_t)(espera >> 8);
            }
            if (sorte(2)) {
                static const uint8_t imm[] = {0xA9, 0x69, 0x29, 0x49, 0x09, 0xE0};  // LDA ADC AND EOR ORA CPX #
                static const uint8_t zp[] = {0x85, 0xA5, 0x65, 0xE6, 0x45};         // STA LDA ADC INC EOR zp
                static const uint8_t um[] = {0x8A, 0x0A, 0x4A, 0x2A, 0x18, 0x38, 0x98};  // sem TAY/LDX: Y é o banco
                switch (sorte(3)) {
                    case 0: b[pos++] = imm[sorte(sizeof imm)]; b[pos++] = (uint8_t)sorte(256); break;
                    case 1: b[pos++] = zp[sorte(sizeof zp)]; b[pos++] = (uint8_t)(0x20 + sorte(0xE0)); break;
                    default: b[pos++] = um[sorte(sizeof um)]; break;
                }
            }
            const uint32_t prox = 0x8000 + pos + 3;
            b[pos++] = 0x4C;
            b[pos++] = (uint8_t)prox;
            b[pos++] = (uint8_t)(prox >> 8);
        }
        b[pos++] = 0x4C;  // fim do banco: volta ao banco fixo
        b[pos++] = (uint8_t)volta;
        b[pos++] = (uint8_t)(volta >> 8);
    }
    uint8_t* f = rom.data() + 16 + (kBancos - 1) * 0x4000;  // banco fixo em $C000
    const uint8_t fixo[] = {
        0x78, 0xD8, 0xA2, 0xFF, 0x9A, 0xA0, 0x00,  // $C000 SEI CLD LDX #$FF TXS LDY #0
        0x98, 0x99, 0x00, 0xC1, 0x4C, 0x00, 0x80,  // $C007 laço: TYA STA $C100,Y (troca o banco) JMP $8000
        0xC8, 0xC0, kBancos - 1, 0xD0, 0xF4,       // $C00E volta: INY CPY #15 BNE laço
        0xA0, 0x00, 0x4C, 0x07, 0xC0,              //        LDY #0 JMP laço
    };
    std::memcpy(f, fixo, sizeof fixo);
    const uint8_t atraso[] = {0xA2, 0x91, 0xCA, 0xD0, 0xFD, 0x60};  // $C020 espera: LDX #145; DEX; BNE -3; RTS
    std::memcpy(f + 0x20, atraso, sizeof atraso);
    for (int i = 0; i < kBancos; i++) f[0x100 + i] = (uint8_t)i;  // tabela dos bancos (sem conflito de barramento)
    f[0x200] = 0x40;                                              // RTI
    const uint16_t vet[3] = {0xC200, 0xC000, 0xC200};             // NMI, RESET, IRQ
    for (int i = 0; i < 3; i++) {
        f[0x3FFA + 2 * i] = (uint8_t)vet[i];
        f[0x3FFB + 2 * i] = (uint8_t)(vet[i] >> 8);
    }
    return rom;
}

