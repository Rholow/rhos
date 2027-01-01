// RH-Emu — RDP do N64 na segunda thread. Ver rdp_fila.hpp.
#include "rdp_fila.hpp"

#include <algorithm>

namespace rhemu::n64 {

// A arena é um anel de partes: uma parte só é usada de novo depois que a thread passou das formas que estão nela.
int32_t* RdpNaFila::reservar(uint32_t n) {
    n = (n + 3) & ~3u;
    if (arena_.empty()) arena_.resize(kArena);
    if (onde_ + n > kParte) {
        publicar();
        senha_parte_[parte_] = senha_;
        parte_ = (parte_ + 1) % kPartes, onde_ = 0;
        fila_.esperar(senha_parte_[parte_]);
        est_ = nullptr, tmem_ = nullptr;
    }
    int32_t* p = arena_.data() + parte_ * kParte + onde_;
    onde_ += n;
    return p;
}

void RdpNaFila::publicar() {
    if (!primeiro_) return;
    senha_ = fila_.pedir([d = d_.get(), r = (const Registro*)primeiro_] {
        for (const Registro* k = r; k; k = k->prox) d->desenhar(k->p);
    });
    primeiro_ = ultimo_ = nullptr, na_leva_ = 0;
}

void RdpNaFila::desenhar(const PedidoRdp& p) {
    if (!adia()) {
        if (!fila_.solta()) d_->desenhar(p);
        return;
    }
    // Tudo junto numa parte só: assim o estado e a TMEM de uma forma nunca ficam numa parte que já foi liberada.
    const uint32_t linhas = (uint32_t)(p.y1 - p.y0 + 2) * kLinhaRdp, reg = (sizeof(Registro) + 15) / 16 * 4;
    int32_t* m = reservar(linhas + reg + kEstadoRdp + 1024);
    onde_ -= kEstadoRdp + 1024;   // só são usados se mudaram
    auto* r = new (m) Registro{p, nullptr, {}};
    std::memcpy(r->forma, p.forma, sizeof r->forma);
    std::memcpy(m + reg, p.linhas, linhas * 4);
    if (!est_ || versao_est_ != p.versao_estado) {
        int32_t* e = arena_.data() + parte_ * kParte + onde_;
        std::memcpy(e, p.estado, kEstadoRdp * 4);
        est_ = e, versao_est_ = p.versao_estado, onde_ += kEstadoRdp;
    }
    if (p.usa_tmem && (!tmem_ || versao_tmem_ != p.versao_tmem)) {
        int32_t* t = arena_.data() + parte_ * kParte + onde_;
        std::memcpy(t, p.tmem, 4096);
        tmem_ = reinterpret_cast<const uint16_t*>(t), versao_tmem_ = p.versao_tmem, onde_ += 1024;
    }
    r->p.forma = r->forma, r->p.linhas = m + reg, r->p.estado = est_, r->p.tmem = tmem_;

    // O que ela pinta. A trava já pega um pedaço maior (até o corte), para não crescer a cada forma.
    const uint32_t a = (uint32_t)p.y0 * p.alvo.larg, b = (uint32_t)(p.y1 + 1) * p.alvo.larg;
    const uint32_t ta = (uint32_t)std::max(p.corte0, p.y0 & ~127) * p.alvo.larg, tb = (uint32_t)std::max(std::min(p.corte1, p.y1 | 127) + 1, p.y1 + 1) * p.alvo.larg;
    marcar(p.alvo.cor, {p.alvo.cor + p.alvo.bytes(a), p.alvo.cor + p.alvo.bytes(b)}, {p.alvo.cor + p.alvo.bytes(ta), p.alvo.cor + p.alvo.bytes(tb)});
    if (p.usa_z) marcar(p.alvo.prof, {p.alvo.prof + 2 * a, p.alvo.prof + 2 * b}, {p.alvo.prof + 2 * ta, p.alvo.prof + 2 * tb});

    if (ultimo_) ultimo_->prox = r;
    else primeiro_ = r;
    ultimo_ = r;
    // Com a thread parada, começa já; com ela ocupada, junta uma leva.
    if (++na_leva_ >= kPorLeva || fila_.pronta(senha_)) publicar();
}

void RdpNaFila::marcar(uint32_t base, Faixa f, Faixa trava) {
    f = {std::min(f.ini, kRam), std::min(f.fim, kRam)};
    if (f.ini >= f.fim) return;
    auto k = std::find_if(pend_.begin(), pend_.end(), [&](const Pendente& p) { return p.base == base; });
    if (k != pend_.end()) {
        // Um quadro que já está na memória começa de novo; o que ainda não chegou só cresce.
        if (k->fechado && fila_.pronta(k->senha)) k->f = f;
        else k->f = {std::min(k->f.ini, f.ini), std::max(k->f.fim, f.fim)};
        k->fechado = false;
    } else {
        std::erase_if(pend_, [&](const Pendente& p) { return p.fechado && fila_.pronta(p.senha); });
        // Cheia (não acontece num jogo): a última passa a valer por tudo.
        if (pend_.size() >= kPendentes) pend_.back() = {{0, kRam}, base, 0, false}, trava = {0, kRam};
        else pend_.push_back({f, base, 0, false});
    }
    travar(trava);
}

void RdpNaFila::travar(Faixa f) {
    f = {f.ini & ~(kPagina - 1), std::min((f.fim + kPagina - 1) & ~(kPagina - 1), kRam)};
    for (const Faixa& t : travas_) if (t.ini <= f.ini && f.fim <= t.fim) return;
    // Junta com as que encostam.
    std::erase_if(travas_, [&](const Faixa& t) {
        if (t.ini > f.fim || f.ini > t.fim) return false;
        f = {std::min(t.ini, f.ini), std::max(t.fim, f.fim)};
        return true;
    });
    travas_.push_back(f);
    if (lig.trancar) lig.trancar(lig.dono);
}

void RdpNaFila::antes(uint32_t ini, uint32_t n, bool escreve) {
    if (!adia()) {
        if (d_ && !fila_.solta()) d_->antes(ini, n, escreve);
        return;
    }
    if (sem_espera && !escreve) return;
    for (size_t k = 0; k < pend_.size();) {
        if (!pend_[k].f.bate(ini, ini + n)) { k++; continue; }
        if (!pend_[k].fechado) return terminar();
        fila_.esperar(pend_[k].senha);
        pend_.erase(pend_.begin() + (std::ptrdiff_t)k);
    }
}

void RdpNaFila::tocou(uint32_t e) {
    antes(e & ~3u, 4, !sem_espera);
    const auto vazia = [&](const Faixa& t) {
        return std::none_of(pend_.begin(), pend_.end(), [&](const Pendente& p) { return p.f.bate(t.ini, t.fim) && !(p.fechado && fila_.pronta(p.senha)); });
    };
    if (std::erase_if(travas_, vazia) && lig.trancar) lig.trancar(lig.dono);
}

void RdpNaFila::enviar() {
    if (!adia()) {
        if (d_ && !fila_.solta()) d_->enviar();
        return;
    }
    publicar();
    senha_ = fila_.pedir([d = d_.get()] { d->enviar(); });
}

// Hora da interrupção do fim da lista: a thread de vídeo espera a placa e grava; a CPU segue.
void RdpNaFila::acabar() {
    if (!adia()) {
        if (d_ && !fila_.solta()) d_->terminar();
        return;
    }
    publicar();
    senha_ = fila_.pedir([d = d_.get()] { d->terminar(); });
    for (Pendente& p : pend_) if (!p.fechado) p.fechado = true, p.senha = senha_;
}

void RdpNaFila::terminar() {
    if (!d_) return;
    acabar();
    fila_.esperar();
    pend_.clear();
}

}  // namespace rhemu::n64
