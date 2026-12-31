// RH-Emu — PSP: o GE monta os triângulos na thread da CPU e quem pinta (o processador ou a placa) fica na segunda thread de vídeo
// (D-401, D-403). Cada desenho vai com a cópia dos vértices e do estado; a textura fica onde está, e o GE espera antes de trocá-la.
#pragma once
#include <vector>

#include "../g3d/fila_video.hpp"
#include "../g3d/g3d.hpp"

namespace rhemu::psp {

class DesenhoNaFila {
public:
    g3d::FilaVideo fila;

    void usar(std::unique_ptr<g3d::Desenhista> novo) { fila.esperar(), d_ = std::move(novo); }
    const char* nome() { return fila.esperar(), d_->nome(); }
    // Enquanto há desenho pendente, a memória de vídeo do console só está certa depois de terminar().
    bool adia() const { return !fila.solta() && (fila.ligada() || d_->adia()); }

    void alvo(const g3d::Alvo& a) { fila.pedir([d = d_.get(), a] { d->alvo(a); }); }
    void desenhar(const g3d::Estado& e, const g3d::Textura& t, g3d::Prim p, const g3d::Vertice* v, uint32_t n) {
        if (!fila.ligada() || fila.solta() || n > kMetade) {
            fila.esperar();
            fila.pedir([this, e = &e, t = &t, p, v, n] { pintar(*e, *t, p, v, n); });
            return fila.esperar();
        }
        if (usados_ + n > kMetade) {
            fim_[metade_] = ultima_;
            metade_ ^= 1, usados_ = 0;
            fila.esperar(fim_[metade_]);
        }
        g3d::Vertice* const c = &verts_[metade_ * kMetade + usados_];
        std::copy(v, v + n, c);
        usados_ += n;
        Pedido& q = pedidos_[prox_++ % kPedidos];   // mais pedidos do que vagas na fila: este já foi pintado
        q.e = e, q.t = t;
        ultima_ = fila.pedir([this, &q, p, c, n] { pintar(q.e, q.t, p, c, n); });
    }
    void fechar() { fila.pedir([d = d_.get()] { d->fechar(); }); }
    void terminar() {
        fila.pedir([d = d_.get()] { d->terminar(); });
        fila.esperar();
    }
    void memoria_mudou() { fila.pedir([d = d_.get()] { d->memoria_mudou(); }); }
    // Quantos pixels ÷ 3 foram pintados, somando desenho por desenho: entra no tempo do GE. Só com a fila parada.
    uint64_t tercos() const { return tercos_; }
    void marcar_tercos(uint64_t* onde) { fila.pedir([this, onde] { *onde = tercos_; }); }

private:
    static constexpr uint32_t kMetade = 32768, kPedidos = 1024;
    struct Pedido { g3d::Estado e; g3d::Textura t; };
    void pintar(const g3d::Estado& e, const g3d::Textura& t, g3d::Prim p, const g3d::Vertice* v, uint32_t n) {
        const uint64_t antes = d_->pixels;
        d_->desenhar(e, t, p, v, n);
        tercos_ += (d_->pixels - antes) / 3;
    }
    std::unique_ptr<g3d::Desenhista> d_ = g3d::criar_software();
    std::vector<g3d::Vertice> verts_ = std::vector<g3d::Vertice>(2 * kMetade);
    std::vector<Pedido> pedidos_ = std::vector<Pedido>(kPedidos);
    uint32_t metade_ = 0, usados_ = 0, prox_ = 0, ultima_ = 0, fim_[2] = {};
    uint64_t tercos_ = 0;

public:
    ~DesenhoNaFila() { fila.ligar(false); }
};

}  // namespace rhemu::psp
