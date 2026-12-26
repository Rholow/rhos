// RH-Emu — som dos cartuchos do NES (D-386): VRC6, VRC7, MMC5, Namco 163 e Sunsoft 5B. Um ciclo da CPU por vez, somado
// ao mixer da APU. As proporções entre os chips são as medidas em cartuchos e publicadas pela comunidade do nesdev.
#pragma once
#include <cstdint>
#include <memory>

namespace rhemu::nes {

class Serial;

class SomExtra {
public:
    enum class Chip : uint8_t { Nenhum, Vrc6, Vrc7, Mmc5, N163, S5b };
    SomExtra();
    ~SomExtra();
    void ligar(Chip c);         // também zera
    Chip chip() const { return chip_; }
    void escrever(uint32_t end, uint8_t v);
    uint8_t ler(uint32_t end);  // MMC5 $5015 e N163 $4800
    void mudo(bool m) { p_.mudo = m; }
    float passo();
    uint8_t* ram_n163 = nullptr;   // 128 bytes, do cartucho (alguns jogos gravam o save ali)
    void estado(Serial& s);

private:
    struct Onda {   // pulso do VRC6 e do MMC5, serra do VRC6
        uint8_t vol = 0, dever = 0, passo = 0, comp = 0, ac = 0;
        bool ligado = false, fixo = false, constante = false, laco = false, inicio = false;
        uint8_t env = 0, env_div = 0;
        uint16_t periodo = 0;
        int32_t timer = 0;
    };
    struct Estado {
        Onda o[3];
        bool mudo = false, para = false, par = false, incrementa = false, le_pcm = false;
        uint8_t desvio = 0, pcm = 0, reg = 0, pos = 0, conta15 = 0, canal = 7;
        int16_t saida_n[8] = {};
        uint8_t r5b[16] = {};
        int16_t t5b[3] = {};
        uint8_t p5b[3] = {};
        uint32_t quadro = 0;
        float valor = 0;
    };
    float vrc6();
    float mmc5();
    float n163();
    float s5b();
    float vrc7();
    Chip chip_ = Chip::Nenhum;
    Estado p_;
    struct Opll;
    std::unique_ptr<Opll> opll_;
};

}  // namespace rhemu::nes
