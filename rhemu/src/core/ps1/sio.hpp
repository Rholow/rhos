// RH-Emu — porta dos controles do PlayStation (S4b, D-84): transmissão, DualShock nas duas entradas e cartão de
// memória na primeira. As regras vêm do ares (ISC, third_party/ares/ORIGEM.md); aqui ela anda por eventos.
#pragma once
#include <cstdint>

#include "irq.hpp"

namespace rhemu::ps1 {

struct Controle {
    uint16_t botoes;     // na ordem do PlayStation, 1 = apertado
    uint8_t eixo[4];     // direito x, y; esquerdo x, y
};

class Sio {
public:
    static constexpr uint32_t kCartao = 128 * 1024;
    struct Pad {
        bool ativo, analogico, config, preso;
        uint8_t estado;          // 0x5A
        uint8_t passo, cmd;      // byte que está passando
        uint8_t resp[8], n;      // o que falta responder depois do cabeçalho
        uint8_t vibra[6];
    };
    struct Cartao {
        bool ativo;
        uint8_t cmd, marca;      // marca: bit 3 = nunca gravado, bit 2 = erro
        uint16_t passo, setor;
        uint8_t soma, resposta;
    };
    struct Estado {
        uint64_t t, fim, ack_em, ack_fim;  // 0 = nada marcado
        uint16_t modo, ctl, baud;
        uint8_t rx[8], rx_n;
        uint8_t tx, chegando;
        bool tx_espera, tx_livre, ack, irq;
        uint32_t ack_atraso;
        uint16_t sio1[4];
        Pad pad[2];
        Cartao cartao;
    } e{};
    Controle controle[2]{};
    bool com_analogico = false;  // liga já no modo analógico
    bool digital = false;        // controle sem analógicos (o primeiro modelo)
    uint8_t mem[kCartao];
    // Prompt 4 (D-504): os dois motores do DualShock de cada controle, pelo último comando 0x42 (fora do estado salvo: o
    // jogo manda de novo a cada quadro). [0] = o pequeno (liga e desliga), [1] = o grande (0 a 255).
    uint8_t motor[2][2] = {};

    explicit Sio(Irq& i) : irq_(i) { formatar(); }
    void reiniciar();
    void formatar();
    void andar(uint64_t t);
    uint64_t proximo() const;
    uint32_t ler(uint32_t reg, uint64_t t);          // reg = endereço & 0x1F, 16 bits
    void escrever(uint32_t reg, uint16_t v, uint64_t t);

private:
    void comecar(uint64_t t);
    void conferir_irq();
    void soltar();
    uint8_t pad(int n, uint8_t v, uint32_t& ack);
    uint8_t cartao(uint8_t v, uint32_t& ack);
    uint8_t byte1_[2] = {};
    Irq& irq_;
};

}  // namespace rhemu::ps1
