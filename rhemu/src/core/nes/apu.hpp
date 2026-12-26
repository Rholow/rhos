// RH-Emu — APU do NES (2A03): 2 pulsos, triângulo, ruído, DMC, contador de quadro e o mixer não linear.
// Anda ciclo a ciclo da CPU e reduz para 48 kHz pela média de cada período de amostra.
#pragma once
#include <cstdint>
#include <vector>

namespace rhemu::nes {

class Serial;
class SomExtra;

class Apu {
public:
    Apu();
    void reiniciar();
    // Avança até o ciclo `ciclo` da CPU (contagem da CPU, com volta).
    void avancar_ate(uint32_t ciclo);
    void esc_reg(uint32_t reg, uint8_t v);  // $4000–$4017 (exceto $4014/$4016)
    uint8_t ler_status();                   // $4015
    bool irq() const { return irq_quadro_ || irq_dmc_; }
    // O DMC lê a memória da CPU por aqui (sem custo de ciclos por enquanto).
    uint8_t (*ler_memoria)(void* u, uint32_t end) = nullptr;
    void* usuario = nullptr;
    SomExtra* extra = nullptr;  // o chip de som do cartucho, quando ele tem um
    // Amostras estéreo 16 bits prontas (o console esvazia a cada quadro).
    std::vector<int16_t> amostras;
    void sincronizar(uint32_t ciclo) { ciclo_ = ciclo; }
    void estado(Serial& s);

private:
    struct Envelope {
        bool inicio = false, laco = false, constante = false;
        uint8_t volume = 0, divisor = 0, decaimento = 0;
        void clock();
        uint8_t saida() const { return constante ? volume : decaimento; }
    };
    struct Pulso {
        bool ligado = false;
        uint8_t ciclo_dever = 0, passo = 0, comprimento = 0;
        uint16_t periodo = 0, timer = 0;
        Envelope env;
        bool sweep_ligado = false, sweep_neg = false, sweep_recarga = false;
        uint8_t sweep_periodo = 0, sweep_shift = 0, sweep_div = 0;
        uint16_t alvo(bool primeiro) const;
        uint8_t saida(bool primeiro) const;
    };
    struct Triangulo {
        bool ligado = false, controle = false, recarga = false;
        uint8_t comprimento = 0, linear = 0, linear_carga = 0, passo = 0;
        uint16_t periodo = 0, timer = 0;
    };
    struct Ruido {
        bool ligado = false, modo = false;
        uint8_t comprimento = 0;
        uint16_t periodo = 0, timer = 0, lfsr = 1;
        Envelope env;
    };
    struct Dmc {
        bool ligado = false, irq_ligado = false, laco = false, vazio = true, silencio = true;
        uint8_t saida = 0, buffer = 0, shift = 0, bits = 0;
        uint16_t periodo = 0, timer = 0, end_ini = 0, end_atual = 0, comp_ini = 0, restante = 0;
    };

    void passo_cpu();
    void quarto_quadro();
    void meio_quadro();
    void reiniciar_dmc();

    Pulso p_[2];
    Triangulo tri_;
    Ruido ruido_;
    Dmc dmc_;
    uint32_t ciclo_ = 0;
    uint32_t qciclo_ = 0;         // ciclo dentro do contador de quadro
    bool cinco_passos_ = false, inibe_irq_ = false, irq_quadro_ = false, irq_dmc_ = false;
    bool par_ = false;
    // mixer e redução
    float tab_pulso_[31], tab_tnd_[203];
    double acumulado_ = 0;
    uint32_t n_acum_ = 0;
    double frac_ = 0;
    float passa_alta_ent_ = 0, passa_alta_sai_ = 0;
};

}  // namespace rhemu::nes
