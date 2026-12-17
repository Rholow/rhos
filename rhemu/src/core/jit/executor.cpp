#include "executor.hpp"

#include <algorithm>
#include <cstdio>
#include <deque>

#include "gerador_arm64.hpp"
#include "interp.hpp"
#include "memexec.hpp"

namespace rhemu::jit {

const char* nome_motor(Motor m) {
    switch (m) {
        case Motor::Gerador: return "tradutor (ARM64)";
        case Motor::InterpretadorIR: return "tradutor (IR interpretada)";
        default: return "interpretador";
    }
}

Motor motor_padrao() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return Motor::Gerador;
#else
    return Motor::InterpretadorIR;
#endif
}

namespace {
uint32_t ler_lento_c(Contexto* c, uint32_t e, uint32_t l) { return static_cast<Executor*>(c->executor)->ler_lento(e, l); }
void esc_lento_c(Contexto* c, uint32_t e, uint32_t v, uint32_t l) { static_cast<Executor*>(c->executor)->esc_lento(e, v, l); }
using FnEntrar = void (*)(Contexto*, const void*);

uint64_t chave(const uint8_t* p, uint32_t pc) { return (uint64_t)(uintptr_t)p * 0x9E3779B97F4A7C15ull ^ pc; }

class BarramentoReal final : public Barramento {
public:
    BarramentoReal(Executor& e, Mapa& m) : e_(e), m_(m) {}
    uint32_t ler(uint32_t end, uint32_t larg) override { return e_.ler_lento(end, larg); }
    void esc(uint32_t end, uint32_t v, uint32_t larg) override { e_.esc_lento(end, v, larg); }
    uint32_t espiar(uint32_t end) override {
        end &= (m_.paginas() << m_.bits_pagina) - 1;
        const uint8_t* p = m_.ler[end >> m_.bits_pagina];
        return p ? p[end & (m_.tamanho_pagina() - 1)] : 0;
    }

private:
    Executor& e_;
    Mapa& m_;
};
}  // namespace

Executor::Executor(Tradutor& t, Referencia& ref, Contexto& ctx, Mapa& mapa, OpcoesExecutor o)
    : t_(t), ref_(ref), ctx_(ctx), mapa_(mapa), o_(o) {
    ctx_.executor = this;
    ctx_.ler_lento = ler_lento_c;
    ctx_.esc_lento = esc_lento_c;
    ctx_.bits_pagina = mapa_.bits_pagina;
    ctx_.mascara_end = mapa_.bits_endereco >= 32 ? 0xFFFFFFFFu : (1u << mapa_.bits_endereco) - 1;
    ctx_.ler_pag = mapa_.ler.data();
    esc_nula_.assign(mapa_.paginas(), nullptr);
    esc_rapida_.assign(mapa_.paginas(), nullptr);
    for (uint32_t i = 0; i < mapa_.paginas(); i++) recalcular_escrita(i);
    ctx_.esc_pag = esc_rapida_.data();
    ler_conhecido_ = mapa_.ler;
    ativos_na_pagina_.resize(mapa_.paginas());
    const size_t npc = size_t(ctx_.mascara_end) + 1;
    ativo_.assign(npc, nullptr);
    despacho_.assign(npc, nullptr);
    t_.instalar_ajudas(ctx_);
    bus_real_ = std::make_unique<BarramentoReal>(*this, mapa_);

    if (o_.motor == Motor::Gerador) {
#if defined(__aarch64__) || defined(_M_ARM64)
        mem_ = std::make_unique<MemoriaExec>(o_.memoria);
        if (mem_->ok()) {
            std::vector<uint8_t> tr;
            uint32_t off_saida = 0;
            gerar_trampolim_arm64(tr, off_saida);
            trampolim_ = mem_->colocar(tr.data(), tr.size());
            ctx_.saida = trampolim_ + off_saida;
            mem_->fixar_inicio();
            ctx_.despacho = o_.despacho_rapido ? despacho_.data() : nullptr;
        } else {
            mem_.reset();
            o_.motor = Motor::InterpretadorIR;
        }
#else
        o_.motor = Motor::InterpretadorIR;
#endif
    }
}

Executor::~Executor() {
    if (ctx_.executor == this) ctx_.executor = nullptr;
}

Barramento& Executor::barramento() { return *bus_real_; }

// ------------------------------------------------------------------ memória (caminho lento)

uint32_t Executor::ler8(uint32_t end) {
    const uint32_t pm = mapa_.tamanho_pagina() - 1;
    const uint8_t* p = mapa_.ler[end >> mapa_.bits_pagina];
    if (p) return p[end & pm];
    const uint32_t c0 = ctx_.ciclos, ver = versao_mapa_;
    const uint32_t v = mapa_.chip_ler ? mapa_.chip_ler(mapa_.chip, end) & 0xFF : 0xFF;
    if (gravando_) {
        int32_t foto = -1;
        if (versao_mapa_ != ver) {
            fotos_.push_back(mapa_.ler);
            foto = (int32_t)fotos_.size() - 1;
        }
        registro_.push_back(Acesso{false, end, v, nullptr, 0, ctx_.ciclos - c0, foto});
    }
    return v;
}

void Executor::esc8(uint32_t end, uint32_t v) {
    v &= 0xFF;
    const uint32_t pm = mapa_.tamanho_pagina() - 1;
    uint8_t* p = mapa_.esc[end >> mapa_.bits_pagina];
    if (p) {
        uint8_t* alvo = p + (end & pm);
        if (gravando_) registro_.push_back(Acesso{true, end, v, alvo, *alvo, 0, -1});
        *alvo = (uint8_t)v;
        if (!codigo_na_pagina_.empty() && codigo_na_pagina_.count(p)) {
            sujas_real_.push_back(p);
            sujas_.push_back(end & pm);
            pedir_parada();
        }
        return;
    }
    const uint32_t c0 = ctx_.ciclos, ver = versao_mapa_;
    if (mapa_.chip_esc) mapa_.chip_esc(mapa_.chip, end, v);
    if (gravando_) {
        int32_t foto = -1;
        if (versao_mapa_ != ver) {
            fotos_.push_back(mapa_.ler);
            foto = (int32_t)fotos_.size() - 1;
        }
        registro_.push_back(Acesso{true, end, v, nullptr, 0, ctx_.ciclos - c0, foto});
    }
}

uint32_t Executor::ler_lento(uint32_t end, uint32_t larg) {
    end &= ctx_.mascara_end;
    if (larg == 8) return ler8(end);
    uint32_t v = 0;
    for (uint32_t k = 0; k < larg / 8; k++) v |= ler8((end + k) & ctx_.mascara_end) << (8 * k);
    return v;
}

void Executor::esc_lento(uint32_t end, uint32_t valor, uint32_t larg) {
    end &= ctx_.mascara_end;
    for (uint32_t k = 0; k < larg / 8; k++) esc8((end + k) & ctx_.mascara_end, valor >> (8 * k));
}

// ------------------------------------------------------------------ blocos

bool Executor::valido(const BlocoX& b) const {
    for (const Trecho& t : b.trechos)
        if (mapa_.ler[t.pagina] != t.real) return false;
    return true;
}

Executor::BlocoX* Executor::achar(uint32_t pc) {
    if (BlocoX* b = ativo_[pc]) return b;
    const uint8_t* p = mapa_.ler[pc >> mapa_.bits_pagina];
    if (!p) return nullptr;
    auto it = por_chave_.find(chave(p, pc));
    if (it != por_chave_.end()) {
        BlocoX* b = it->second;
        if (b->pc == pc && valido(*b)) {
            ativar(b);
            est_.reativados++;
            return b;
        }
        destruir(b);
    }
    BlocoX* b = traduzir(pc);
    if (b) ativar(b);
    return b;
}

Executor::BlocoX* Executor::traduzir(uint32_t pc) {
    auto bx = std::make_unique<BlocoX>();
    if (!t_.traduzir(pc, mapa_, bx->ir)) return nullptr;
    if (o_.otimizar) otimizar(bx->ir);
    std::string erro;
    if (!validar(bx->ir, &erro)) {
        if (relatorio_.empty()) relatorio_ = "ERRO interno: bloco inválido em " + std::to_string(pc) + ": " + erro;
        return nullptr;
    }
    bx->pc = pc;
    bx->trechos = bx->ir.trechos;
    if (o_.motor == Motor::Gerador && mem_) {
        ConfigGerador cfg;
        cfg.bits_pagina = mapa_.bits_pagina;
        cfg.mascara_end = ctx_.mascara_end;
        cfg.despacho_rapido = o_.despacho_rapido;
        CodigoGerado cg;
        if (gerar_arm64(bx->ir, cfg, cg, &erro)) {
            uint8_t* c = mem_->colocar(cg.codigo.data(), cg.codigo.size());
            if (!c) {  // memória executável cheia: começa de novo
                esquecer_tudo();
                c = mem_->colocar(cg.codigo.data(), cg.codigo.size());
            }
            if (c) {
                bx->codigo = c;
                for (const SiteGerado& s : cg.sites) bx->sites.push_back(Site{s.alvo & ctx_.mascara_end, s.deslocamento});
                est_.bytes_codigo += cg.codigo.size();
            }
        }
    }
    BlocoX* b = bx.get();
    blocos_.push_back(std::move(bx));
    const uint8_t* p0 = mapa_.ler[pc >> mapa_.bits_pagina];
    por_chave_[chave(p0, pc)] = b;
    for (const Trecho& t : b->trechos) blocos_da_pagina_[t.real].push_back(b);
    marcar_codigo(b, +1);
    for (uint32_t k = 0; k < b->sites.size(); k++) {
        sites_por_alvo_[b->sites[k].alvo].push_back(RefSite{b, k});
        BlocoX* destino = ativo_[b->sites[k].alvo];
        if (o_.ligar_blocos && destino && destino->codigo) remendar(b, k, destino);
    }
    est_.traduzidos++;
    return b;
}

void Executor::remendar(BlocoX* origem, uint32_t indice, BlocoX* destino) {
    uint8_t* site = origem->codigo + origem->sites[indice].deslocamento;
    const uint32_t ins = destino ? instrucao_b((uintptr_t)site, (uintptr_t)destino->codigo) : 0x14000001u;
    mem_->escrever(site, &ins, 4);
    if (destino) est_.ligacoes++;
}

void Executor::ativar(BlocoX* b) {
    b->ativo = true;
    ativo_[b->pc] = b;
    if (b->codigo) despacho_[b->pc] = b->codigo;
    for (const Trecho& t : b->trechos) ativos_na_pagina_[t.pagina].push_back(b);
    if (b->codigo && o_.ligar_blocos) {
        auto it = sites_por_alvo_.find(b->pc);
        if (it != sites_por_alvo_.end())
            for (const RefSite& rs : it->second)
                if (!rs.origem->morto && rs.origem->codigo) remendar(rs.origem, rs.indice, b);
    }
}

void Executor::desativar(BlocoX* b) {
    if (!b->ativo) return;
    b->ativo = false;
    ativo_[b->pc] = nullptr;
    despacho_[b->pc] = nullptr;
    for (const Trecho& t : b->trechos) {
        auto& l = ativos_na_pagina_[t.pagina];
        l.erase(std::remove(l.begin(), l.end(), b), l.end());
    }
    if (b->codigo && o_.ligar_blocos) {
        auto it = sites_por_alvo_.find(b->pc);
        if (it != sites_por_alvo_.end())
            for (const RefSite& rs : it->second)
                if (!rs.origem->morto && rs.origem->codigo) remendar(rs.origem, rs.indice, nullptr);
    }
}

void Executor::destruir(BlocoX* b) {
    if (b->morto) return;
    desativar(b);
    b->morto = true;
    if (!b->trechos.empty()) {
        auto it = por_chave_.find(chave(b->trechos[0].real, b->pc));
        if (it != por_chave_.end() && it->second == b) por_chave_.erase(it);
    }
    for (const Trecho& t : b->trechos) {
        auto it = blocos_da_pagina_.find(t.real);
        if (it == blocos_da_pagina_.end()) continue;
        auto& l = it->second;
        l.erase(std::remove(l.begin(), l.end(), b), l.end());
        if (l.empty()) blocos_da_pagina_.erase(it);
    }
    marcar_codigo(b, -1);
    for (const Site& s : b->sites) {
        auto it = sites_por_alvo_.find(s.alvo);
        if (it == sites_por_alvo_.end()) continue;
        auto& l = it->second;
        l.erase(std::remove_if(l.begin(), l.end(), [&](const RefSite& r) { return r.origem == b; }), l.end());
    }
    b->ir.insts.clear();
    b->ir.insts.shrink_to_fit();
    est_.invalidados++;
}

void Executor::marcar_codigo(const BlocoX* b, int delta) {
    for (const Trecho& t : b->trechos) {
        uint32_t& c = codigo_na_pagina_[t.real];
        const bool antes = c > 0;
        c = (uint32_t)((int)c + delta);
        const bool depois = c > 0;
        if (!depois) codigo_na_pagina_.erase(t.real);
        if (antes != depois)
            for (uint32_t i = 0; i < mapa_.paginas(); i++)
                if (mapa_.esc[i] == t.real) recalcular_escrita(i);
    }
}

void Executor::recalcular_escrita(uint32_t i) {
    uint8_t* p = mapa_.esc[i];
    esc_rapida_[i] = (p && !codigo_na_pagina_.count(p)) ? p : nullptr;
}

void Executor::mapa_mudou(uint32_t pagina, uint32_t n) {
    bool mudou = false;
    for (uint32_t i = pagina; i < pagina + n && i < mapa_.paginas(); i++) {
        recalcular_escrita(i);
        if (mapa_.ler[i] != ler_conhecido_[i]) {
            ler_conhecido_[i] = mapa_.ler[i];
            paginas_mudadas_.push_back(i);
            mudou = true;
        }
    }
    if (mudou) {
        versao_mapa_++;
        pedir_parada();
    }
}

void Executor::pedir_parada() {
    ctx_.limite = ctx_.ciclos;
    parar_pedido_ = true;
}

void Executor::processar_pendencias() {
    for (size_t k = 0; k < sujas_real_.size(); k++) {
        const uint8_t* p = sujas_real_[k];
        const uint32_t off = sujas_[k];
        auto it = blocos_da_pagina_.find(p);
        if (it == blocos_da_pagina_.end()) continue;
        std::vector<BlocoX*> lista = it->second;
        for (BlocoX* b : lista)
            for (const Trecho& t : b->trechos)
                if (t.real == p && off >= t.ini && off < t.fim) {
                    destruir(b);
                    break;
                }
    }
    sujas_real_.clear();
    sujas_.clear();
    for (uint32_t pg : paginas_mudadas_) {
        std::vector<BlocoX*> lista = ativos_na_pagina_[pg];
        for (BlocoX* b : lista)
            if (!valido(*b)) {
                desativar(b);
                est_.desativados++;
            }
    }
    paginas_mudadas_.clear();
    parar_pedido_ = false;
}

void Executor::esquecer_tudo() {
    blocos_.clear();
    por_chave_.clear();
    std::fill(ativo_.begin(), ativo_.end(), nullptr);
    std::fill(despacho_.begin(), despacho_.end(), nullptr);
    for (auto& l : ativos_na_pagina_) l.clear();
    sites_por_alvo_.clear();
    codigo_na_pagina_.clear();
    blocos_da_pagina_.clear();
    sujas_.clear();
    sujas_real_.clear();
    for (uint32_t i = 0; i < mapa_.paginas(); i++) recalcular_escrita(i);
    if (mem_) mem_->limpar();
    est_.limpezas++;
}

// ------------------------------------------------------------------ execução

void Executor::entrar(BlocoX* b) { reinterpret_cast<FnEntrar>(trampolim_)(&ctx_, b->codigo); }

void Executor::rodar_normal(uint32_t ate) {
    do {
        if (parar_pedido_ || !sujas_.empty() || !paginas_mudadas_.empty()) processar_pendencias();
        ctx_.limite = ate;
        ctx_.pc &= ctx_.mascara_end;
        BlocoX* b = o_.motor == Motor::Referencia ? nullptr : achar(ctx_.pc);
        if (!b) {
            ref_.passo(ctx_, *bus_real_);
            est_.passos_referencia++;
            continue;
        }
        est_.entradas++;
        if (b->codigo) entrar(b);
        else ctx_.pc = interpretar(b->ir, ctx_, rascunho_valores_);
    } while (!passou(ctx_.ciclos, ate) && relatorio_.empty());
    if (parar_pedido_ || !sujas_.empty() || !paginas_mudadas_.empty()) processar_pendencias();
}

void Executor::rodar(uint32_t ate) {
    if (!relatorio_.empty()) return;
    if (comparar_ && o_.motor != Motor::Referencia) rodar_comparando(ate);
    else rodar_normal(ate);
}

void Executor::comparar(bool ligado) { comparar_ = ligado; }

void Executor::rodar_comparando(uint32_t ate) {
    const Contexto antes = ctx_;
    registro_.clear();
    fotos_.clear();
    fotos_.push_back(mapa_.ler);
    gravando_ = true;
    ctx_.esc_pag = esc_nula_.data();
    rodar_normal(ate);
    gravando_ = false;
    ctx_.esc_pag = esc_rapida_.data();
    if (!relatorio_.empty()) return;
    const Contexto depois = ctx_;

    // Desfaz as escritas na RAM: o interpretador refaz a fatia a partir do mesmo estado.
    for (auto it = registro_.rbegin(); it != registro_.rend(); ++it)
        if (it->escrita && it->ram) *it->ram = it->antigo;

    Contexto r = antes;
    std::string motivo;

    class Repeticao final : public Barramento {
    public:
        Repeticao(Executor& e, Contexto& r, std::string& motivo) : e_(e), r_(r), motivo_(motivo) {}
        size_t idx = 0;
        size_t foto = 0;
        uint32_t ler(uint32_t end, uint32_t larg) override {
            uint32_t v = 0;
            for (uint32_t k = 0; k < larg / 8; k++) v |= ler8((end + k) & r_.mascara_end) << (8 * k);
            return v;
        }
        void esc(uint32_t end, uint32_t v, uint32_t larg) override {
            for (uint32_t k = 0; k < larg / 8; k++) esc8((end + k) & r_.mascara_end, (v >> (8 * k)) & 0xFF);
        }
        uint32_t espiar(uint32_t end) override {
            const uint8_t* p = e_.fotos_[foto][(end & r_.mascara_end) >> e_.mapa_.bits_pagina];
            return p ? p[end & (e_.mapa_.tamanho_pagina() - 1)] : 0;
        }

    private:
        uint32_t ler8(uint32_t end) {
            const uint8_t* p = e_.fotos_[foto][end >> e_.mapa_.bits_pagina];
            if (p) return p[end & (e_.mapa_.tamanho_pagina() - 1)];
            if (!motivo_.empty()) return 0xFF;
            char t[200];
            if (idx >= e_.registro_.size()) {
                std::snprintf(t, sizeof t, "o interpretador leu o chip em $%04X e o tradutor não leu (acesso nº %zu)", end, idx + 1);
                motivo_ = t;
                return 0xFF;
            }
            const Acesso& a = e_.registro_[idx];
            if (a.escrita || a.endereco != end) {
                std::snprintf(t, sizeof t, "acesso nº %zu: o interpretador leu $%04X; o tradutor %s $%04X (valor $%02X)",
                              idx + 1, end, a.escrita ? "escreveu em" : "leu", a.endereco, a.valor);
                motivo_ = t;
                return 0xFF;
            }
            idx++;
            r_.ciclos += a.ciclos_extra;
            if (a.foto >= 0) foto = (size_t)a.foto;
            return a.valor;
        }
        void esc8(uint32_t end, uint32_t v) {
            if (!motivo_.empty()) return;
            char t[200];
            if (idx >= e_.registro_.size()) {
                std::snprintf(t, sizeof t, "o interpretador escreveu $%02X em $%04X e o tradutor não escreveu (acesso nº %zu)", v, end, idx + 1);
                motivo_ = t;
                return;
            }
            const Acesso& a = e_.registro_[idx];
            if (!a.escrita || a.endereco != end || a.valor != v) {
                std::snprintf(t, sizeof t, "acesso nº %zu: o interpretador escreveu $%02X em $%04X; o tradutor %s $%04X (valor $%02X)",
                              idx + 1, v, end, a.escrita ? "escreveu em" : "leu", a.endereco, a.valor);
                motivo_ = t;
                return;
            }
            idx++;
            if (a.ram) *a.ram = (uint8_t)v;
            r_.ciclos += a.ciclos_extra;
            if (a.foto >= 0) foto = (size_t)a.foto;
        }
        Executor& e_;
        Contexto& r_;
        std::string& motivo_;
    };

    Repeticao bus(*this, r, motivo);
    std::deque<std::string> rastro;
    uint64_t instr = 0;
    while (!passou(r.ciclos, depois.ciclos)) {
        if (rastro.size() >= 24) rastro.pop_front();
        rastro.push_back(ref_.desmontar(r.pc, bus) + "   " + ref_.registradores(r));
        ref_.passo(r, bus);
        instr++;
        if (!motivo.empty()) break;
        if (instr > 2000000) {
            motivo = "o interpretador não chegou aos ciclos do tradutor";
            break;
        }
    }
    if (motivo.empty() && bus.idx != registro_.size()) {
        char t[200];
        const Acesso& a = registro_[bus.idx];
        std::snprintf(t, sizeof t, "o tradutor fez %zu acesso(s) a mais; o primeiro: %s $%04X (valor $%02X)",
                      registro_.size() - bus.idx, a.escrita ? "escreveu em" : "leu", a.endereco, a.valor);
        motivo = t;
    }
    if (motivo.empty() && (!ref_.iguais(r, depois) || r.ciclos != depois.ciclos))
        motivo = r.ciclos != depois.ciclos && ref_.iguais(r, depois) ? "ciclos diferentes" : "registradores diferentes";
    est_.janelas++;
    est_.instrucoes_comparadas += instr;
    if (!motivo.empty()) {
        std::vector<std::string> v(rastro.begin(), rastro.end());
        montar_relatorio(motivo, antes, depois, r, v);
    }
}

void Executor::montar_relatorio(const std::string& motivo, const Contexto& antes, const Contexto& depois,
                                const Contexto& ref, const std::vector<std::string>& rastro) {
    std::string s;
    s += "=== RH-Emu: primeira diferença entre o tradutor e o interpretador ===\n";
    s += "Motivo: " + motivo + "\n";
    s += "Fatia começou em:     " + ref_.registradores(antes) + "\n";
    s += "Tradutor terminou em: " + ref_.registradores(depois) + "\n";
    s += "Interpretador em:     " + ref_.registradores(ref) + "\n";
    s += "Últimas instruções do interpretador (estado antes de cada uma):\n";
    for (const auto& l : rastro) s += "  " + l + "\n";
    char t[160];
    std::snprintf(t, sizeof t, "Acessos gravados pelo tradutor na fatia: %zu\n", registro_.size());
    s += t;
    for (size_t k = 0; k < registro_.size() && k < 64; k++) {
        const Acesso& a = registro_[k];
        std::snprintf(t, sizeof t, "  %3zu %s $%04X = $%02X%s\n", k + 1, a.escrita ? "esc" : "ler", a.endereco, a.valor,
                      a.ram ? " (RAM)" : " (chip)");
        s += t;
    }
    // IR dos blocos que o tradutor usou a partir do começo da fatia (o primeiro, se ainda existir).
    if (BlocoX* b = ativo_[antes.pc & ctx_.mascara_end]) {
        s += "IR do bloco do começo da fatia:\n";
        s += listar(b->ir);
    }
    s += descrever();
    relatorio_ = s;
}

std::string Executor::descrever() const {
    char t[512];
    std::snprintf(t, sizeof t,
                  "Motor: %s; memória executável: %s; blocos: %u traduzidos, %u reativados (banco), %u invalidados, "
                  "%u desativados; ligações: %u; limpezas: %u; entradas: %llu; passos do interpretador: %llu; "
                  "fatias comparadas: %llu (%llu instruções)\n",
                  nome_motor(o_.motor), mem_ ? mem_->tipo() : "nenhuma", est_.traduzidos, est_.reativados,
                  est_.invalidados, est_.desativados, est_.ligacoes, est_.limpezas,
                  (unsigned long long)est_.entradas, (unsigned long long)est_.passos_referencia,
                  (unsigned long long)est_.janelas, (unsigned long long)est_.instrucoes_comparadas);
    return t;
}

}  // namespace rhemu::jit
