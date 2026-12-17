#include "executor.hpp"

#include <algorithm>
#include <cstdio>
#include <deque>

#include "cache_disco.hpp"
#include "fila_traducao.hpp"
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
// Chave de conteúdo (cache e thread): PC + xxh3 do código original.
uint64_t chave_conteudo(uint32_t pc, uint64_t hash) { return hash * 0xC2B2AE3D27D4EB4Full ^ pc; }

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
    if (o_.segundo_plano && o_.otimizar && o_.motor != Motor::Referencia)
        fila_ = std::make_unique<FilaTraducao>(o_.nucleo_thread, o_.fila_pausada);
}

Executor::~Executor() {
    receber();
    exportar_para_cache();
    fila_.reset();  // para e junta a thread (o que estava na fila fica no nível rápido no cache)
    if (ctx_.executor == this) ctx_.executor = nullptr;
}

bool Executor::usar_cache() const { return o_.cache && o_.otimizar && o_.motor != Motor::Referencia; }
bool Executor::gerador() const { return o_.motor == Motor::Gerador && mem_ != nullptr; }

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
    BlocoX* b = do_cache(pc);
    if (!b) b = traduzir(pc);
    if (b) ativar(b);
    return b;
}

Executor::BlocoX* Executor::traduzir(uint32_t pc) {
    auto bx = std::make_unique<BlocoX>();
    if (!t_.traduzir(pc, mapa_, bx->ir)) return nullptr;
    est_.traduzidos++;
    bx->pc = pc;
    bx->trechos = bx->ir.trechos;
    if (usar_cache() || fila_) bx->hash = hash_codigo(bx->trechos, mapa_.ler);
    std::string erro;
    if (fila_ && bx->hash) {
        // S3: roda já pela IR sem otimizar; a thread faz o resto.
        if (!validar(bx->ir, &erro)) {
            if (relatorio_.empty()) relatorio_ = "ERRO interno: bloco inválido em " + std::to_string(pc) + ": " + erro;
            return nullptr;
        }
        bx->nivel = 0;
        BlocoX* b = registrar(std::move(bx));
        enfileirar(b, 1);
        return b;
    }
    if (o_.otimizar) otimizar(bx->ir);
    if (!validar(bx->ir, &erro)) {
        if (relatorio_.empty()) relatorio_ = "ERRO interno: bloco inválido em " + std::to_string(pc) + ": " + erro;
        return nullptr;
    }
    CodigoGerado cg;
    if (gerador()) {
        ConfigGerador cfg;
        cfg.bits_pagina = mapa_.bits_pagina;
        cfg.mascara_end = ctx_.mascara_end;
        cfg.despacho_rapido = o_.despacho_rapido;
        if (gerar_arm64(bx->ir, cfg, cg, &erro)) {
            if (uint8_t* c = codigo_para(bx.get(), cg.codigo, cg.sites)) {
                bx->codigo = c;
                for (const SiteGerado& st : cg.sites) bx->sites.push_back(Site{st.alvo & ctx_.mascara_end, st.deslocamento});
            } else {
                cg.codigo.clear();
            }
        } else {
            cg.codigo.clear();
        }
    }
    bx->nivel = 1;
    BlocoX* b = registrar(std::move(bx));
    if (usar_cache() && b->hash) {
        EntradaCache e;
        e.pc = b->pc;
        e.hash = b->hash;
        e.nivel = 1;
        e.ir = b->ir;
        if (b->codigo) {
            e.codigo = std::move(cg.codigo);
            e.sites = std::move(cg.sites);
        }
        o_.cache->guardar(std::move(e));
    }
    return b;
}

uint8_t* Executor::colocar(const std::vector<uint8_t>& codigo) {
    if (!mem_ || codigo.empty()) return nullptr;
    uint8_t* c = mem_->colocar(codigo.data(), codigo.size());
    if (!c) {  // memória executável cheia: começa de novo
        esquecer_tudo();
        c = mem_->colocar(codigo.data(), codigo.size());
    }
    return c;
}

uint8_t* Executor::codigo_para(BlocoX* b, const std::vector<uint8_t>& codigo, const std::vector<SiteGerado>& sites) {
    const uint64_t k = chave_conteudo(b->pc, b->hash);
    if (b->hash) {
        auto it = pronto_.find(k);
        if (it != pronto_.end() && (!it->second.dono || it->second.dono->morto) && it->second.nsites == sites.size()) {
            // Os pontos de ligação podem estar remendados para blocos de antes: voltam a "sem ligação".
            if (it->second.dono) {
                const uint32_t sem = 0x14000001u;
                for (const SiteGerado& st : sites) mem_->escrever(it->second.codigo + st.deslocamento, &sem, 4);
            }
            it->second.dono = b;
            est_.codigo_reusado++;
            return it->second.codigo;
        }
    }
    const uint32_t g = geracao_;
    uint8_t* c = colocar(codigo);
    if (c && b->hash && geracao_ == g) pronto_[k] = Pronto{c, (uint32_t)sites.size(), b};
    return c;
}

Executor::BlocoX* Executor::registrar(std::unique_ptr<BlocoX> bx) {
    BlocoX* b = bx.get();
    blocos_.push_back(std::move(bx));
    const uint8_t* p0 = mapa_.ler[b->pc >> mapa_.bits_pagina];
    por_chave_[chave(p0, b->pc)] = b;
    for (const Trecho& t : b->trechos) blocos_da_pagina_[t.real].push_back(b);
    marcar_codigo(b, +1);
    for (uint32_t k = 0; k < b->sites.size(); k++) {
        sites_por_alvo_[b->sites[k].alvo].push_back(RefSite{b, k});
        BlocoX* destino = ativo_[b->sites[k].alvo];
        if (o_.ligar_blocos && destino && destino->codigo) remendar(b, k, destino);
    }
    return b;
}

// Um bloco que rodava pela IR ganha o código gerado (resultado da thread ou do cache).
void Executor::dar_codigo(BlocoX* b, uint8_t* codigo, const std::vector<SiteGerado>& sites) {
    b->codigo = codigo;
    b->sites.clear();
    for (const SiteGerado& st : sites) b->sites.push_back(Site{st.alvo & ctx_.mascara_end, st.deslocamento});
    for (uint32_t k = 0; k < b->sites.size(); k++) {
        sites_por_alvo_[b->sites[k].alvo].push_back(RefSite{b, k});
        BlocoX* destino = ativo_[b->sites[k].alvo];
        if (o_.ligar_blocos && destino && destino->codigo) remendar(b, k, destino);
    }
    if (b->ativo) {
        despacho_[b->pc] = b->codigo;
        if (o_.ligar_blocos) {
            auto it = sites_por_alvo_.find(b->pc);
            if (it != sites_por_alvo_.end())
                for (const RefSite& rs : it->second)
                    if (!rs.origem->morto && rs.origem->codigo) remendar(rs.origem, rs.indice, b);
        }
    }
}

void Executor::enfileirar(BlocoX* b, uint32_t prioridade) {
    const uint64_t k = chave_conteudo(b->pc, b->hash);
    esperando_[k].push_back(b);
    if (pedidos_.count(k)) return;  // já está na fila: o resultado serve para todos os blocos iguais
    Trabalho t;
    t.pc = b->pc;
    t.hash = b->hash;
    t.prioridade = prioridade ? prioridade : 1;
    t.otimizar = b->nivel == 0;
    t.gerar = gerador();
    t.cfg.bits_pagina = mapa_.bits_pagina;
    t.cfg.mascara_end = ctx_.mascara_end;
    t.cfg.despacho_rapido = o_.despacho_rapido;
    t.ir = b->ir;
    pedidos_[k]++;
    est_.pedidos_fila++;
    fila_->pedir(std::move(t));
}

Executor::BlocoX* Executor::do_cache(uint32_t pc) {
    if (!usar_cache()) return nullptr;
    const auto* l = o_.cache->candidatos(pc);
    if (!l) return nullptr;
    for (const EntradaCache& e : *l)
        if (hash_codigo(e.ir.trechos, mapa_.ler) == e.hash) return instalar(e);
    return nullptr;
}

Executor::BlocoX* Executor::instalar(const EntradaCache& e) {
    auto bx = std::make_unique<BlocoX>();
    bx->pc = e.pc;
    bx->hash = e.hash;
    bx->nivel = e.nivel;
    bx->ir = e.ir;
    for (Trecho& t : bx->ir.trechos) t.real = mapa_.ler[t.pagina];
    bx->trechos = bx->ir.trechos;
    bool falta = e.nivel == 0;
    if (gerador()) {
        if (e.nivel >= 1 && !e.codigo.empty()) {
            const uint32_t g = geracao_;
            uint8_t* c = codigo_para(bx.get(), e.codigo, e.sites);
            if (geracao_ != g) return nullptr;  // a memória executável encheu e tudo foi esquecido
            if (c) {
                bx->codigo = c;
                for (const SiteGerado& st : e.sites) bx->sites.push_back(Site{st.alvo & ctx_.mascara_end, st.deslocamento});
            }
        }
        if (!bx->codigo) falta = true;
    }
    est_.do_cache++;
    const uint32_t prioridade = e.usos + e.usos_sessao;
    BlocoX* b = registrar(std::move(bx));
    if (!falta) return b;
    if (fila_) {
        enfileirar(b, prioridade);
        return b;
    }
    // Sem thread: termina aqui mesmo (otimiza e gera) e melhora o cache.
    if (b->nivel == 0) {
        otimizar(b->ir);
        b->nivel = 1;
    }
    EntradaCache melhor;
    melhor.pc = b->pc;
    melhor.hash = b->hash;
    melhor.nivel = 1;
    melhor.ir = b->ir;
    if (gerador()) {
        ConfigGerador cfg;
        cfg.bits_pagina = mapa_.bits_pagina;
        cfg.mascara_end = ctx_.mascara_end;
        cfg.despacho_rapido = o_.despacho_rapido;
        CodigoGerado cg;
        if (gerar_arm64(b->ir, cfg, cg)) {
            const uint32_t g = geracao_;
            uint8_t* c = codigo_para(b, cg.codigo, cg.sites);
            if (geracao_ != g) return nullptr;
            if (c) dar_codigo(b, c, cg.sites);
            melhor.codigo = std::move(cg.codigo);
            melhor.sites = std::move(cg.sites);
        }
    }
    o_.cache->guardar(std::move(melhor));
    return b;
}

void Executor::receber() {
    if (!fila_ || !fila_->tem_resultado()) return;
    std::vector<Resultado> rs;
    fila_->pegar(rs);
    for (Resultado& r : rs) {
        const uint64_t k = chave_conteudo(r.pc, r.hash);
        if (auto it = pedidos_.find(k); it != pedidos_.end() && --it->second == 0) pedidos_.erase(it);
        est_.prontos_fila++;
        est_.us_fila += r.us;
        if (est_.ordem_fila.size() < 256) est_.ordem_fila.push_back(r.pc);
        if (!r.ok) {  // o bloco fica no nível rápido (a IR interpretada continua certa)
            est_.erros_fila++;
            esperando_.erase(k);
            continue;
        }
        if (usar_cache()) {
            EntradaCache e;
            e.pc = r.pc;
            e.hash = r.hash;
            e.nivel = 1;
            e.ir = r.ir;
            if (r.tem_codigo) {
                e.codigo = r.cg.codigo;
                e.sites = r.cg.sites;
            }
            o_.cache->guardar(std::move(e));
        }
        auto it = esperando_.find(k);
        if (it == esperando_.end()) continue;
        std::vector<BlocoX*> lista = std::move(it->second);
        esperando_.erase(it);
        for (BlocoX* b : lista) {
            if (b->morto || b->pc != r.pc || b->hash != r.hash) continue;
            b->ir = r.ir;
            b->nivel = 1;
            est_.trocados++;
            if (r.tem_codigo && gerador() && !b->codigo) {
                const uint32_t g = geracao_;
                uint8_t* c = codigo_para(b, r.cg.codigo, r.cg.sites);
                if (geracao_ != g) break;  // tudo foi esquecido: a lista não vale mais
                if (c) dar_codigo(b, c, r.cg.sites);
            }
        }
    }
}

bool Executor::esperar_fila(double segundos) {
    if (!fila_) return true;
    const bool ok = fila_->esperar(segundos);
    receber();
    return ok;
}

void Executor::liberar_fila() {
    if (fila_) fila_->liberar();
}

size_t Executor::pendentes_fila() const { return fila_ ? fila_->pendentes() : 0; }

void Executor::contabilizar(BlocoX* b) {
    if (!usar_cache() || !b->hash) return;
    if (!o_.cache->procurar(b->pc, b->hash)) {
        // Ainda esperando a thread: vai para o cache no nível rápido, e a próxima sessão otimiza.
        EntradaCache e;
        e.pc = b->pc;
        e.hash = b->hash;
        e.nivel = b->nivel;
        e.ir = b->ir;
        o_.cache->guardar(std::move(e));
    }
    o_.cache->usar(b->pc, b->hash, b->usos);
    b->usos = 0;
}

void Executor::exportar_para_cache() {
    if (!usar_cache()) return;
    for (auto& bx : blocos_)
        if (!bx->morto) contabilizar(bx.get());
}

void Executor::precarregar() {
    if (!usar_cache()) return;
    const auto lista = o_.cache->por_uso();
    const uint32_t g0 = geracao_;
    for (const EntradaCache* e : lista) {
        if (geracao_ != g0) return;  // a memória executável encheu: os ponteiros da lista podem não valer mais
        const uint32_t pc = e->pc & ctx_.mascara_end;
        const bool cabe = !mem_ || mem_->usado() < mem_->tamanho() / 2;
        const bool vale = cabe && !ativo_[pc] && hash_codigo(e->ir.trechos, mapa_.ler) == e->hash;
        if (vale) {
            if (BlocoX* b = instalar(*e)) {
                ativar(b);
                est_.precarregados++;
            }
            continue;
        }
        // Fora da memória de agora (outro banco, RAM ainda vazia). Otimizado com código: o código já vai
        // para a memória executável, e o bloco só é montado quando o banco aparecer.
        if (cabe && gerador() && e->nivel >= 1 && !e->codigo.empty()) {
            const uint64_t k = chave_conteudo(e->pc, e->hash);
            if (!pronto_.count(k)) {
                const uint32_t g = geracao_;
                uint8_t* c = colocar(e->codigo);
                if (geracao_ != g) return;
                if (c) {
                    pronto_[k] = Pronto{c, (uint32_t)e->sites.size(), nullptr};
                    est_.codigo_antecipado++;
                }
            }
            continue;
        }
        // No nível rápido: a thread já otimiza no próprio cache, na ordem de uso.
        if (fila_ && e->nivel == 0) {
            const uint64_t k = chave_conteudo(e->pc, e->hash);
            if (pedidos_.count(k)) continue;
            Trabalho t;
            t.pc = e->pc;
            t.hash = e->hash;
            t.prioridade = std::max<uint32_t>(1, e->usos + e->usos_sessao);
            t.otimizar = true;
            t.gerar = gerador();
            t.cfg.bits_pagina = mapa_.bits_pagina;
            t.cfg.mascara_end = ctx_.mascara_end;
            t.cfg.despacho_rapido = o_.despacho_rapido;
            t.ir = e->ir;
            pedidos_[k]++;
            est_.pedidos_fila++;
            fila_->pedir(std::move(t));
        }
    }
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
    contabilizar(b);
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
    exportar_para_cache();
    esperando_.clear();  // os trabalhos na fila continuam: o resultado vai para o cache
    pronto_.clear();
    geracao_++;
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
        b->usos++;
        if (b->codigo) entrar(b);
        else ctx_.pc = interpretar(b->ir, ctx_, rascunho_valores_);
    } while (!passou(ctx_.ciclos, ate) && relatorio_.empty());
    if (parar_pedido_ || !sujas_.empty() || !paginas_mudadas_.empty()) processar_pendencias();
}

void Executor::rodar(uint32_t ate) {
    if (!relatorio_.empty()) return;
    receber();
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
    std::string s = t;
    if (o_.cache || fila_) {
        std::snprintf(t, sizeof t,
                      "Cache e thread (S3): %u blocos do cache (%u antes da 1ª tela); thread: %s; %u pedidos, %u "
                      "prontos (%.1f ms de trabalho), %u trocados para o otimizado, %u erros, %zu na fila; código "
                      "reusado %u, antecipado %u\n",
                      est_.do_cache, est_.precarregados, fila_ ? fila_->descrever().c_str() : "desligada",
                      est_.pedidos_fila, est_.prontos_fila, est_.us_fila / 1000.0, est_.trocados, est_.erros_fila,
                      pendentes_fila(), est_.codigo_reusado, est_.codigo_antecipado);
        s += t;
    }
    if (o_.cache) s += o_.cache->descrever() + "\n";
    return s;
}

}  // namespace rhemu::jit
