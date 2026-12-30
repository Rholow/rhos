// RH-Emu — para os testes da rede de segurança da imagem do PS2 (D-438).
#pragma once
#include <memory>

#include "../src/core/ps2/gs_gpu.hpp"

// Uma placa que não desenha nada: a memória do GS funciona, as primitivas somem.
struct PlacaCega final : rhemu::ps2::Desenhista {
    std::unique_ptr<rhemu::ps2::Desenhista> d = rhemu::ps2::desenhista_software();
    const char* nome() const override { return "placa cega"; }
    void primitiva(const rhemu::ps2::EstadoGs&, const rhemu::ps2::VerticeGs*, int) override {}
    uint32_t paleta(const uint32_t* c) override { return d->paleta(c); }
    uint8_t* para_cpu(bool e, uint32_t i, uint32_t n) override { return d->para_cpu(e, i, n); }
    bool pela_placa() const override { return true; }
};
