#include "descoberta.hpp"

#include <chrono>
#include <cstdio>

namespace rhemu::jit {

namespace {
using Relogio = std::chrono::steady_clock;
double ms_desde(Relogio::time_point t0) {
    return std::chrono::duration<double, std::milli>(Relogio::now() - t0).count();
}
uint64_t chave_estado(uint32_t pc, uint32_t estado) { return (uint64_t)estado << 32 | pc; }
uint64_t chave_bloco(uint32_t pc, uint64_t hash) { return hash * 0xC2B2AE3D27D4EB4Full ^ pc; }

// Endereço-base constante de uma escrita: Const, ou (Const + x) e (x + Const), com ou sem a máscara de
// 16 bits em volta (os modos indexados do 6502). UINT32_MAX = não dá para saber.
uint32_t base_constante(const Bloco& b, uint32_t v, int fundo = 0) {
    if (v >= b.insts.size() || fundo > 4) return UINT32_MAX;
    const Inst& in = b.insts[v];
    switch (in.op) {
        case Op::Const: return in.a;
        case Op::E: {
            const Inst& x = b.insts[in.a];
            const Inst& y = in.b < b.insts.size() ? b.insts[in.b] : x;
            if (y.op == Op::Const && y.a >= 0xFFFF) return base_constante(b, in.a, fundo + 1);
            if (x.op == Op::Const && x.a >= 0xFFFF) return base_constante(b, in.b, fundo + 1);
            return UINT32_MAX;
        }
        case Op::Soma: {
            if (in.a < b.insts.size() && b.insts[in.a].op == Op::Const) return b.insts[in.a].a;
            if (in.b < b.insts.size() && b.insts[in.b].op == Op::Const) return b.insts[in.b].a;
            return UINT32_MAX;
        }
        default: return UINT32_MAX;
    }
}
}  // namespace

Descoberta::Descoberta(Tradutor& t, const Mapa& base, OpcoesDescoberta o) : t_(t), o_(std::move(o)) {
    mascara_ = base.bits_endereco >= 32 ? 0xFFFFFFFFu : (1u << base.bits_endereco) - 1;
    mapas_.push_back(base);
    por_pagina_.assign(base.paginas(), {});
    for (const auto& trocas : o_.variantes) {
        Mapa m = base;
        for (const TrocaPagina& tp : trocas)
            if (tp.pagina < m.paginas()) m.ler[tp.pagina] = tp.ponteiro;
        const uint16_t v = (uint16_t)mapas_.size();
        for (const TrocaPagina& tp : trocas)
            if (tp.pagina < m.paginas() && tp.ponteiro != base.ler[tp.pagina]) por_pagina_[tp.pagina].push_back(v);
        mapas_.push_back(std::move(m));
    }
    desconhecido_ = (uint32_t)mapas_.size();
}

void Descoberta::semear(uint32_t pc, int variante) {
    pc &= mascara_;
    if (variante < 0) {
        for (uint32_t v = 0; v < mapas_.size(); v++) semear(pc, (int)v);
        return;
    }
    if ((size_t)variante >= mapas_.size()) return;
    if (vistos_.insert(chave_estado(pc, (uint32_t)variante)).second) fila_.push_back({pc, (uint32_t)variante});
}

bool Descoberta::escreve_banco(const Bloco& b) const {
    if (o_.banco_fim <= o_.banco_ini) return false;
    for (const Inst& in : b.insts) {
        if (in.op != Op::Esc) continue;
        const uint32_t e = base_constante(b, in.a);
        if (e != UINT32_MAX && (e & mascara_) >= o_.banco_ini && (e & mascara_) < o_.banco_fim) return true;
    }
    return false;
}

bool Descoberta::percorrer(double max_ms) {
    const auto t0 = Relogio::now();
    uint32_t conta = 0;
    while (!fila_.empty()) {
        if (max_ms > 0 && (++conta & 63) == 0 && ms_desde(t0) >= max_ms) break;
        if (lista_.size() >= o_.max_blocos || est_.visitas >= o_.max_visitas) {
            est_.limite = true;
            fila_.clear();
            break;
        }
        const auto [pc, estado] = fila_.back();
        fila_.pop_back();
        est_.visitas++;
        const uint32_t pag = pc >> mapas_[0].bits_pagina;
        if (estado == desconhecido_ && !por_pagina_[pag].empty()) {
            // Banco desconhecido e o alvo está numa janela trocável: tenta em cada banco possível.
            semear(pc, 0);
            for (uint16_t v : por_pagina_[pag]) semear(pc, v);
            continue;
        }
        const uint32_t var = estado == desconhecido_ ? 0 : estado;
        const Mapa& m = mapas_[var];
        if (!m.ler[pag] || (o_.so_rom && m.esc[pag])) {
            est_.fora++;
            continue;
        }
        Bloco b;
        if (!t_.traduzir(pc, m, b)) {
            est_.fora++;
            continue;
        }
        bool so_rom = true;
        for (const Trecho& t : b.trechos)
            if (o_.so_rom && m.esc[t.pagina]) so_rom = false;
        const uint64_t h = so_rom ? hash_codigo(b.trechos, m.ler) : 0;
        if (!h) {
            est_.fora++;
            continue;
        }
        if (blocos_.insert(chave_bloco(pc, h)).second) lista_.push_back(Item{pc, h, (uint16_t)var});
        uint32_t depois = estado;
        if (mapas_.size() > 1 && escreve_banco(b)) {
            est_.trocas_banco++;
            depois = desconhecido_;
        }
        auto seguir = [&](uint32_t alvo) {
            alvo &= mascara_;
            if (vistos_.insert(chave_estado(alvo, depois)).second) fila_.push_back({alvo, depois});
        };
        for (const Inst& in : b.insts) {
            if (in.op == Op::SaiK) seguir(in.a);
            else if (in.op == Op::SaiSeK) seguir(in.b);
        }
        if (b.retorno != Bloco::kSemRetorno) seguir(b.retorno);
    }
    est_.ms_percorrer += ms_desde(t0);
    return fila_.empty();
}

bool Descoberta::traduzir(CacheDisco& cache, const ConfigGerador* cfg, double max_ms) {
    const auto t0 = Relogio::now();
    while (cursor_ < lista_.size()) {
        if (max_ms > 0 && ms_desde(t0) >= max_ms) break;
        const Item it = lista_[cursor_++];
        if (const EntradaCache* e = cache.procurar(it.pc, it.hash);
            e && e->nivel >= 1 && (!cfg || !e->codigo.empty())) {
            est_.ja_prontos++;
            continue;
        }
        const Mapa& m = mapas_[it.variante];
        EntradaCache e;
        if (!t_.traduzir(it.pc, m, e.ir) || hash_codigo(e.ir.trechos, m.ler) != it.hash) {
            est_.erros++;
            continue;
        }
        otimizar(e.ir);
        std::string erro;
        if (!validar(e.ir, &erro)) {
            est_.erros++;
            continue;
        }
        if (cfg) {
            CodigoGerado cg;
            if (gerar_arm64(e.ir, *cfg, cg, &erro)) {
                e.codigo = std::move(cg.codigo);
                e.sites = std::move(cg.sites);
            }
        }
        e.pc = it.pc;
        e.hash = it.hash;
        e.nivel = 1;
        e.sessao = 1;
        cache.guardar(std::move(e));
        est_.traduzidos++;
    }
    est_.ms_traduzir += ms_desde(t0);
    return cursor_ >= lista_.size();
}

std::vector<uint32_t> Descoberta::pcs() const {
    std::vector<uint32_t> r;
    r.reserve(lista_.size());
    for (const Item& i : lista_) r.push_back(i.pc);
    return r;
}

std::string Descoberta::descrever() const {
    char t[400];
    std::snprintf(t, sizeof t,
                  "Descoberta: %zu blocos alcançados em %zu visitas (%zu variantes do mapa, %zu blocos trocam de "
                  "banco, %zu alvos fora da ROM)%s; %zu otimizados agora, %zu já prontos no cache, %zu erros; "
                  "percorrer %.1f ms, traduzir %.1f ms",
                  lista_.size(), est_.visitas, mapas_.size(), est_.trocas_banco, est_.fora,
                  est_.limite ? " PAROU NO LIMITE" : "", est_.traduzidos, est_.ja_prontos, est_.erros,
                  est_.ms_percorrer, est_.ms_traduzir);
    return t;
}

}  // namespace rhemu::jit
