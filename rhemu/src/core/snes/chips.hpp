// RH-Emu — chips especiais dos cartuchos de SNES (D-393): SuperFX, SA-1, S-DD1, SPC7110 (com o relógio da Epson), OBC1,
// S-RTC, DSP-1, DSP-2, DSP-4 e ST-0010. O LakeSnes só conhece os mapas comuns e o CX4.
//
// Como se encaixam: o cartucho do LakeSnes pergunta ao chip antes do mapa dele (cart.c, rhLer/rhEsc). O chip anda "por
// demanda": alcança o relógio do console a cada acesso ao chip e no fim de cada fatia da CPU (~1/10 de linha).
#pragma once
#include <cstdint>
#include <memory>
#include <string>

extern "C" {
#include "cart.h"
#include "snes.h"
}

namespace rhemu { struct OpcoesCpu; }

namespace rhemu::snes_chips {

class Chip {
public:
    explicit Chip(Snes* s) : snes_(s) {}
    virtual ~Chip() = default;
    Chip(const Chip&) = delete;
    Chip& operator=(const Chip&) = delete;

    virtual const char* nome() const = 0;
    virtual void ligar() = 0;                         // liga o console ou aperta reset (o relógio do console volta a 0)
    virtual int ler(uint32_t e) = 0;                  // -1: não é do chip, vale o mapa normal do cartucho
    virtual bool esc(uint32_t e, uint8_t v) = 0;      // false: idem
    // Página de 4 KB lida direto pela CPU. false: vale o mapa normal; true com p nulo: sempre pelo chip.
    virtual bool pagina(uint32_t e, const uint8_t*& p) const { return (void)e, (void)p, false; }
    virtual void andar(uint64_t ate) { (void)ate; }   // relógio mestre do console
    virtual bool irq() const { return false; }
    virtual void reg_dma(uint32_t a, uint8_t v) { (void)a, (void)v; }  // escrita em $43xx
    virtual void estado(StateHandler* sh) = 0;        // guarda ou repõe (sh->saving)

    // SA-1 (D-419): a CPU do chip é traduzida como a do console, com as mesmas opções. `pasta`: a do jogo no cache.
    virtual void configurar(const OpcoesCpu& o, const std::string& pasta) { (void)o, (void)pasta; }
    virtual std::string status() const { return {}; }
    virtual std::string parada() const { return {}; }   // a diferença do modo de comparação

    bool mapa_mudou = false;  // o núcleo refaz o mapa da CPU e zera

protected:
    const uint8_t* rom() const { return snes_->cart->rom; }
    uint32_t mascara_rom() const { return snes_->cart->romSize - 1; }  // o LakeSnes completa até a potência de 2
    uint8_t aberto() const { return snes_->openBus; }
    Snes* snes_;
};

// O chip do cartucho já aberto no LakeSnes (nulo se o cartucho não tem). Acerta o tamanho da RAM e a bateria do Cart.
// `falta` recebe o nome do chip que o jogo pede e o RH-Emu não tem.
std::unique_ptr<Chip> criar(Snes* s, uint32_t tamanho_arquivo, std::string& falta);

std::unique_ptr<Chip> criar_superfx(Snes* s);
std::unique_ptr<Chip> criar_sa1(Snes* s);

// Chips do bsnes (GPL 3, bsnes_ponte.cpp): só a porta de dados e a de estado.
enum class Nec { Dsp1, Dsp2, Dsp4, St010 };
void nec_ligar(Nec q);
uint8_t nec_ler(Nec q, uint32_t a);
void nec_esc(Nec q, uint32_t a, uint8_t v);
void nec_estado(Nec q, StateHandler* sh);

}  // namespace rhemu::snes_chips
