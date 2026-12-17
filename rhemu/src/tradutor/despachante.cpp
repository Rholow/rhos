#include "despachante.h"

#include "hash.h"
#include "interp.h"

namespace rh::tr {

Despachante::Despachante(TradutorEntrada& t, Contexto& ctx, OpcoesDespachante o) : t_(t), ctx_(ctx), o_(o) {
    const uint32_t bits = t_.bits_endereco();
    mascara_ = bits >= 32 ? 0xFFFFFFFFu : ((1u << bits) - 1);
    bits_pagina_ = bits <= 16 ? 8 : 12;
    pagina_tem_codigo_.assign((size_t)((uint64_t)mascara_ + 1) >> bits_pagina_, 0);
    otim_.regs_vistos_pela_memoria = t_.regs_vistos_pela_memoria();
    otim_.nivel = Nivel::Rapido;
    t_.instalar_ajudas(ctx_);
    if (o_.execucao == Execucao::Gerador) {
        mem_ = std::make_unique<MemoriaExec>(o_.memoria_exec);
        if (!mem_->ok()) o_.execucao = Execucao::Interpretador;
    }
}

uint64_t Despachante::hash_codigo(uint32_t pc, uint32_t bytes) {
    bytes_.resize(bytes);
    t_.ler_codigo(pc, bytes, bytes_.data());
    return xxh3(bytes_.data(), bytes);
}

void Despachante::registrar_paginas(const Bloco& b) {
    const uint32_t fim = b.pc + (b.bytes ? b.bytes - 1 : 0);
    for (uint32_t p = (b.pc & mascara_) >> bits_pagina_;; p++) {
        if (p >= pagina_tem_codigo_.size()) break;
        pagina_tem_codigo_[p] = 1;
        pcs_da_pagina_[p].push_back(b.pc);
        if (p == ((fim & mascara_) >> bits_pagina_)) break;
    }
}

bool Despachante::preparar(Entrada& e) {
    e.fn = nullptr;
    if (o_.execucao != Execucao::Gerador) return true;
    if (!gerar(kAlvoNativo, e.ir, codigo_)) {
        est_.no_interpretador++;
        return true;
    }
    void* p = mem_->colocar(codigo_);
    if (!p) return false;  // memória executável cheia
    e.fn = (FnBloco)p;
    return true;
}

void Despachante::esquecer_tudo() {
    mapa_.clear();
    pcs_da_pagina_.clear();
    std::fill(pagina_tem_codigo_.begin(), pagina_tem_codigo_.end(), 0);
    sujas_.clear();
    if (mem_) mem_->limpar();
    est_.limpezas++;
}

void Despachante::processar_sujas() {
    // Só cai o bloco cujo código contém o byte escrito; dados na mesma página não custam nada.
    for (uint32_t end : sujas_) {
        const uint32_t p = end >> bits_pagina_;
        if (!pagina_tem_codigo_[p]) continue;
        auto it = pcs_da_pagina_.find(p);
        if (it == pcs_da_pagina_.end()) { pagina_tem_codigo_[p] = 0; continue; }
        auto& lista = it->second;
        for (size_t k = 0; k < lista.size();) {
            const uint32_t pc = lista[k];
            auto m = mapa_.find(pc);
            const bool vivo = m != mapa_.end();
            const bool atinge = vivo && ((end - pc) & mascara_) < m->second.ir.bytes;
            if (atinge) { mapa_.erase(m); est_.invalidados++; }
            if (!vivo || atinge) { lista[k] = lista.back(); lista.pop_back(); }
            else k++;
        }
        if (lista.empty()) { pcs_da_pagina_.erase(it); pagina_tem_codigo_[p] = 0; }
    }
    sujas_.clear();
}

void Despachante::trocar_reotimizados() {
    if (!o_.reotimizador) return;
    Bloco b;
    while (o_.reotimizador->pegar_pronto(b)) {
        auto it = mapa_.find(b.pc);
        if (it == mapa_.end() || it->second.ir.hash != b.hash || it->second.ir.bytes != b.bytes) continue;
        Entrada novo;
        novo.ir = std::move(b);
        if (!preparar(novo)) return;
        it->second = std::move(novo);
        est_.reotimizados_trocados++;
    }
}

Despachante::Entrada* Despachante::achar(uint32_t pc) {
    auto it = mapa_.find(pc);
    if (it != mapa_.end()) return &it->second;

    Entrada e;
    bool do_cache = false;
    if (o_.cache) do_cache = o_.cache->procurar(pc, [&](uint32_t n) { return hash_codigo(pc, n); }, e.ir);
    if (!do_cache) {
        e.ir = Bloco{};
        if (!t_.traduzir(pc, e.ir)) return nullptr;
        e.ir.hash = hash_codigo(pc, e.ir.bytes);
        otimizar(e.ir, otim_);
        if (o_.cache) o_.cache->gravar(e.ir);
        if (o_.reotimizador) o_.reotimizador->enfileirar(e.ir);
        est_.traduzidos++;
    } else {
        est_.do_cache++;
        if (e.ir.nivel == Nivel::Rapido && o_.reotimizador) o_.reotimizador->enfileirar(e.ir);
    }
    if (!preparar(e)) {
        esquecer_tudo();
        if (!preparar(e)) return nullptr;
    }
    registrar_paginas(e.ir);
    return &mapa_.emplace(pc, std::move(e)).first->second;
}

uint32_t Despachante::executar(uint32_t pc) {
    if (!sujas_.empty()) processar_sujas();
    trocar_reotimizados();
    Entrada* e = achar(pc & mascara_);
    if (!e) return pc;
    est_.blocos_executados++;
    if (e->fn) return e->fn(&ctx_);
    return interpretar(e->ir, ctx_, rascunho_);
}

}  // namespace rh::tr
