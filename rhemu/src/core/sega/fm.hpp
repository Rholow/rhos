// RH-Emu — YM2612 (Mega Drive) e YM2413 (Master System do Japão) pelo ymfm (BSD-3-Clause, third_party/ymfm;
// S4b, D-82). A ponte guarda os temporizadores e o "ocupado" no relógio do chip.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace rhemu::sega {

// Uma amostra a cada 144 ciclos do relógio do chip (o do 68000).
class Ym2612 {
public:
    static constexpr uint32_t kCiclosAmostra = 144;
    Ym2612();
    ~Ym2612();
    void reiniciar();
    void escrever(uint32_t porta, uint8_t v, uint64_t ciclo);  // porta 0..3; `ciclo` do relógio do chip
    uint8_t status(uint64_t ciclo);
    void amostra(uint64_t ciclo, int32_t& e, int32_t& d);      // `ciclo` = fim da amostra
    void salvar(std::vector<uint8_t>& v);
    bool carregar(const std::vector<uint8_t>& v);

private:
    struct Chip;
    std::unique_ptr<Chip> c_;
};

// Uma amostra a cada 72 ciclos do Z80.
class Ym2413 {
public:
    static constexpr uint32_t kCiclosAmostra = 72;
    Ym2413();
    ~Ym2413();
    void reiniciar();
    void escrever(uint32_t porta, uint8_t v);
    int32_t amostra();
    void salvar(std::vector<uint8_t>& v);
    bool carregar(const std::vector<uint8_t>& v);

private:
    struct Chip;
    std::unique_ptr<Chip> c_;
};

}  // namespace rhemu::sega
