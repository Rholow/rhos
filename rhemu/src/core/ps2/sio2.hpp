// RH-Emu — SIO2 do PlayStation 2 (D-436): o chip que liga o IOP aos controles, ao multitap e aos cartões. O sio2man e o padman
// comuns são do HLE; este chip existe para os módulos que falam direto com ele e não têm substituto aqui (sio2d, dbcman, ds2u...).
// Comandos do controle, do multitap e os valores dos registradores de volta: conferidos no PCSX2 (GPL 3.0) e no Play! (BSD).
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "../arq.hpp"

namespace rhemu::ps2 {
class Sio2 {
public:
    struct Lido { bool ligado = false; uint8_t d[18] = {}; };        // botões (2), analógicos (4) e pressão (12), como o controle manda
    std::function<Lido(int porta)> controle;

    void reiniciar();
    uint32_t ler(uint32_t r);                       // r = deslocamento a partir de 0x1F808200
    bool escrever(uint32_t r, uint32_t v);          // verdadeiro: a transferência acabou e o chip pede interrupção
    void receber(const uint8_t* p, uint32_t bloco, uint32_t n);      // DMA 11
    bool entregar(uint8_t* p, uint32_t n);          // DMA 12; falso = ainda não há resposta
    bool pronto() const { return feito_; }
    uint8_t motor[2][2] = {};   // Prompt 4 (D-504): [porta][0 = o pequeno, 1 = o grande], fora do estado salvo
    void estado(Arq& a);

private:
    void transferir();
    std::vector<uint8_t> dispositivo(int porta, const uint8_t* e, uint32_t n);
    uint8_t pad(int porta, uint32_t k, uint8_t c, const Lido& l);
    uint32_t ctrl_ = 0, fila_[16] = {}, porta_[8] = {}, volta_[3] = {}, livre_[2] = {}, pede_ = 0;
    std::vector<uint8_t> entra_, sai_;
    uint32_t bloco_ = 0, le_ = 0;
    bool feito_ = false;
    struct Pad { uint8_t cmd = 0, modo = 0x41, motor[2] = {0xFF, 0xFF}, etapa = 0; bool config = false, luz = false; uint8_t vago = 0; uint32_t resposta = 0; } pad_[2];
};
}  // namespace rhemu::ps2
