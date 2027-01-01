// RH-Emu — RDP do N64 na segunda thread (D-423): quem lê a lista de comandos, carrega a TMEM e monta as formas é a thread da CPU;
// quem pinta (o processador ou a placa) é a thread de vídeo (g3d::FilaVideo, D-401), de uma cópia das formas. A CPU só espera
// quando ela, o RSP ou um DMA toca num pedaço da memória que ainda está sendo pintado: o resultado é o mesmo de pintar na hora.
#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "../g3d/fila_video.hpp"
#include "rdp.hpp"

namespace rhemu::n64 {

class RdpNaFila final : public DesenhistaRdp {
public:
    struct Faixa {
        uint32_t ini = 0, fim = 0;
        bool bate(uint32_t a, uint32_t b) const { return ini < b && a < fim; }
    };
    struct Ligacao {
        void* dono = nullptr;
        void (*trancar)(void*) = nullptr;   // travas() mudou: a CPU do console não pode mais ir direto a essas páginas
    } lig;

    RdpNaFila() = default;
    ~RdpNaFila() override { fila_.ligar(false); }
    // Quem pinta. Só com tudo terminado (o de antes já não é usado depois daqui).
    void pintor(std::unique_ptr<DesenhistaRdp> d) { terminar(), d_ = std::move(d); }
    bool tem() const { return d_ != nullptr; }
    // Sem `trava` (modo de comparação), tudo é pintado na hora e a placa só é esperada no fim da lista.
    void ligar(bool thread, bool trava) { terminar(), fila_.ligar(thread && trava), trava_ = trava, recomecar(); }
    // O que é pintado chega depois: pela outra thread ou, na mesma, pela placa.
    bool adia() const { return fila_.ligada() || (trava_ && pela_placa()); }
    void soltar(bool sim) { terminar(), fila_.soltar(sim); }   // só para medir: nada é pintado
    std::string texto() const { return fila_.texto(); }

    const char* nome() const override { return d_ ? d_->nome() : "-"; }
    bool falhou() const override { return d_ && d_->falhou(); }
    bool pela_placa() const override { return d_ && d_->pela_placa(); }
    void desenhar(const PedidoRdp& p) override;
    void antes(uint32_t ini, uint32_t n, bool escreve) override;
    void enviar() override;
    void acabar() override;
    void terminar() override;

    // As páginas (4 KB) que a CPU não pode ler direto agora. Só encolhe quando ela toca numa que já não tem nada pendente.
    const std::vector<Faixa>& travas() const { return travas_; }
    // A CPU tocou no endereço físico `e`, dentro de uma trava.
    void tocou(uint32_t e);
    void sem_travas() { travas_.clear(); }

    bool sem_espera = false;   // D-480: quem só lê não espera o que ainda está sendo pintado: fica com a imagem de antes

private:
    static constexpr uint32_t kArena = 1u << 20, kPartes = 8, kParte = kArena / kPartes;   // palavras
    static constexpr uint32_t kPorLeva = 32, kPendentes = 16, kPagina = 4096;
    struct Registro {
        PedidoRdp p;
        const Registro* prox;
        int32_t forma[kFormaRdp];
    };
    struct Pendente {
        Faixa f;
        uint32_t base;
        uint32_t senha;    // depois dela está tudo na memória; só vale com `fechado`
        bool fechado;
    };
    int32_t* reservar(uint32_t palavras);
    void publicar();
    void marcar(uint32_t base, Faixa f, Faixa trava);
    void travar(Faixa f);
    void recomecar() { est_ = nullptr, tmem_ = nullptr, pend_.clear(); }

    std::unique_ptr<DesenhistaRdp> d_;
    g3d::FilaVideo fila_;
    bool trava_ = false;
    std::vector<int32_t> arena_;
    uint32_t onde_ = 0, parte_ = 0, senha_parte_[kPartes] = {}, senha_ = 0;
    const int32_t* est_ = nullptr;       // o estado e a TMEM já copiados para a arena
    const uint16_t* tmem_ = nullptr;
    uint32_t versao_est_ = 0, versao_tmem_ = 0;
    Registro *primeiro_ = nullptr, *ultimo_ = nullptr;
    uint32_t na_leva_ = 0;
    std::vector<Pendente> pend_;
    std::vector<Faixa> travas_;
};

}  // namespace rhemu::n64
