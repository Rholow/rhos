#include "executor.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <cstring>
#include <deque>

#include "cache_disco.hpp"
#include "fila_traducao.hpp"
#include "fp_host.hpp"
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
void vler_lento_c(Contexto* c, uint32_t e, uint32_t l) { static_cast<Executor*>(c->executor)->vler_lento(e, l); }
void vesc_lento_c(Contexto* c, uint32_t e, uint32_t l) { static_cast<Executor*>(c->executor)->vesc_lento(e, l); }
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
    ctx_.vler_lento = vler_lento_c;
    ctx_.vesc_lento = vesc_lento_c;
    ctx_.pular = pular_espera;
    ligar_espera();
    ctx_.ram = mapa_.ram;
    ctx_.local_masc = mapa_.local ? mapa_.mascara_ram : 0, ctx_.local_livre = mapa_.local;
    ctx_.bits_pagina = mapa_.bits_pagina;
    ctx_.mascara_end = mapa_.mascara_end();
    ctx_.grande_endian = mapa_.grande_endian ? 1 : 0;
    mascara_pc_ = mapa_.mascara_pc();
    ctx_.ler_pag = mapa_.ler.data();
    esc_nula_.assign(mapa_.paginas(), nullptr);
    esc_rapida_.assign(mapa_.paginas(), nullptr);
    for (uint32_t i = 0; i < mapa_.paginas(); i++) recalcular_escrita(i);
    ctx_.esc_pag = esc_rapida_.data();
    ler_conhecido_ = mapa_.ler;
    esc_conhecido_.assign(mapa_.paginas(), nullptr);
    for (uint32_t i = 0; i < mapa_.paginas(); i++) indexar_escrita(i);
    ativos_na_pagina_.resize(mapa_.paginas());
    ativo_.preparar(mascara_pc_, t_.desloc_pc());
    despacho_.preparar(mascara_pc_, t_.desloc_pc());
    t_.instalar_ajudas(ctx_);
    bus_real_ = std::make_unique<BarramentoReal>(*this, mapa_);

    if (o_.motor == Motor::Gerador) {
#if defined(__aarch64__) || defined(_M_ARM64)
        mem_ = std::make_unique<MemoriaExec>(o_.memoria);
        if (mem_->ok()) {
            std::vector<uint8_t> tr;
            uint32_t off_saida = 0;
            gerar_trampolim_arm64(tr, off_saida, t_.usa_fp());
            trampolim_ = mem_->colocar(tr.data(), tr.size());
            ctx_.saida = trampolim_ + off_saida;
            mem_->fixar_inicio();
            ctx_.despacho = o_.despacho_rapido ? despacho_.topo() : nullptr;
#if defined(__linux__)
            // Para o tools/partes.py separar o código gerado de cada processador.
            if (const char* v = std::getenv("RHEMU_ARENAS"); v && *v == '1')
                std::fprintf(stderr, "arena %s %llx %llx\n", t_.nome(), (unsigned long long)(uintptr_t)trampolim_, (unsigned long long)(uintptr_t)trampolim_ + o_.memoria);
#endif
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

void Executor::juntar(Executor& outro) {
    par_ = &outro, outro.par_ = this;
    for (uint32_t i = 0; i < mapa_.paginas(); i++) recalcular_escrita(i);
    for (uint32_t i = 0; i < outro.mapa_.paginas(); i++) outro.recalcular_escrita(i);
}

Executor::~Executor() {
    if (par_) par_->par_ = nullptr;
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
    if (!tranca_so_escrita_ && trancada(end >> mapa_.bits_pagina)) tranca_end_ = end, tranca_escrevendo_ = false, tranca_abrir_(tranca_dono_);
    const uint8_t* p = mapa_.ler[end >> mapa_.bits_pagina];
    if (p) return p[end & pm];
    const uint32_t c0 = ctx_.ciclos, ver = versao_mapa_;
    const uint32_t v = mapa_.chip_ler ? mapa_.chip_ler(mapa_.chip, end) & 0xFF : 0xFF;
    if (ctx_.espera_viva) leitura_na_espera(end, 8);
    if (gravando_) {
        int32_t foto = -1;
        if (versao_mapa_ != ver) foto = (int32_t)mudancas_.size();
        registro_.push_back(Acesso{false, 8, end, v, nullptr, 0, ctx_.ciclos - c0, foto});
        registro_.back().marca = ctx_.regs[kRegCodigoEscrito] & ~1u;
    }
    return v;
}

void Executor::esc8(uint32_t end, uint32_t v) {
    v &= 0xFF;
    const uint32_t pm = mapa_.tamanho_pagina() - 1;
    if (trancada(end >> mapa_.bits_pagina)) tranca_end_ = end, tranca_escrevendo_ = true, tranca_abrir_(tranca_dono_);
    uint8_t* p = mapa_.esc[end >> mapa_.bits_pagina];
    if (p) {
        uint8_t* alvo = p + (end & pm);
        if (gravando_) registro_.push_back(Acesso{true, 8, end, v, alvo, *alvo, 0, -1});
        *alvo = (uint8_t)v;
        if (!codigo_na_pagina_.empty() && codigo_na_pagina_.count(p)) {
            sujas_real_.push_back(p);
            sujas_.push_back(end & pm);
            ctx_.regs[kRegCodigoEscrito] = 1;
            pedir_parada();
        }
        if (par_ && par_->codigo_na_pagina_.count(p)) par_->sujas_real_.push_back(p), par_->sujas_.push_back(end & pm);
        return;
    }
    const uint32_t c0 = ctx_.ciclos, ver = versao_mapa_;
    uint8_t* lida = gravando_ ? palavra_lida(end) : nullptr;
    uint8_t antes[4] = {};
    if (lida) std::memcpy(antes, lida, 4);
    if (mapa_.chip_esc) mapa_.chip_esc(mapa_.chip, end, v);
    if (gravando_) {
        int32_t foto = -1;
        if (versao_mapa_ != ver) foto = (int32_t)mudancas_.size();
        registro_.push_back(Acesso{true, 8, end, v, nullptr, 0, ctx_.ciclos - c0, foto});
        registro_.back().marca = ctx_.regs[kRegCodigoEscrito] & ~1u;
        anotar_lida(lida, antes);
    }
}

// Uma leitura de chip no meio de um laço de espera (D-246): o salto só vale se o console disse que ela não tem efeito.
void Executor::leitura_na_espera(uint32_t end, uint32_t larg) {
    if (end == com_efeito_[0] && larg == com_efeito_[1]) { ctx_.espera_viva = 0; return; }   // a mesma da volta passada
    for (const LeituraFixa& f : mapa_.fixas) {
        const uint32_t e = end & f.mascara;
        if (e < f.ini || e >= f.fim || f.fim - e < larg / 8) continue;
        const uint32_t n = !f.pergunta ? kValeAteOFim : mapa_.vale ? mapa_.vale(mapa_.chip, end) : 0;
        if (n == kValeAteOFim) return;
        if (n == 0 || (int32_t)n < 0) {   // agora não; daqui a pouco pode valer
            ctx_.espera_viva = 0;
            return;
        }
        const uint32_t ate = ctx_.ciclos + n;
        if (ctx_.espera_viva == 1 || !passou(ate, ctx_.espera_ate)) ctx_.espera_ate = ate;
        ctx_.espera_viva = 2;
        return;
    }
    ctx_.espera_viva = 0;
    com_efeito_[0] = end, com_efeito_[1] = larg;
}

uint32_t Executor::ler_chip_larg(uint32_t end, uint32_t larg) {
    const uint32_t c0 = ctx_.ciclos, ver = versao_mapa_;
    const uint32_t v = mapa_.chip_ler_larg(mapa_.chip, end, larg);
    if (ctx_.espera_viva) leitura_na_espera(end, larg);
    if (gravando_) {
        int32_t foto = -1;
        if (versao_mapa_ != ver) foto = (int32_t)mudancas_.size();
        registro_.push_back(Acesso{false, (uint8_t)larg, end, v, nullptr, 0, ctx_.ciclos - c0, foto});
        registro_.back().marca = ctx_.regs[kRegCodigoEscrito] & ~1u;
    }
    return v;
}

void Executor::esc_chip_larg(uint32_t end, uint32_t v, uint32_t larg) {
    const uint32_t c0 = ctx_.ciclos, ver = versao_mapa_;
    uint8_t* lida = gravando_ ? palavra_lida(end) : nullptr;
    uint8_t antes[4] = {};
    if (lida) std::memcpy(antes, lida, 4);
    mapa_.chip_esc_larg(mapa_.chip, end, v, larg);
    if (gravando_) {
        int32_t foto = -1;
        if (versao_mapa_ != ver) foto = (int32_t)mudancas_.size();
        registro_.push_back(Acesso{true, (uint8_t)larg, end, v, nullptr, 0, ctx_.ciclos - c0, foto});
        registro_.back().marca = ctx_.regs[kRegCodigoEscrito] & ~1u;
        anotar_lida(lida, antes);
    }
}

uint32_t Executor::ler_lento(uint32_t end, uint32_t larg) {
    end &= ctx_.mascara_end;
    if (larg == 8) return ler8(end);
    if (larg & kLargLocal) {   // D-416: um byte por vez, dando a volta no fim da memória local
        uint32_t v = 0;
        for (uint32_t k = 0, nb = (larg & 0xFF) / 8; k < nb; k++) {
            const uint32_t b = ler8((end + k) & ctx_.local_masc);
            v = ctx_.grande_endian ? v << 8 | b : v | b << (8 * k);
        }
        return v;
    }
    const uint32_t nb = larg / 8;
    if ((end & (nb - 1)) == 0 && mapa_.chip_ler_larg && !mapa_.ler[end >> mapa_.bits_pagina])
        return ler_chip_larg(end, larg);
    uint32_t v = 0;
    for (uint32_t k = 0; k < nb; k++) {
        const uint32_t b = ler8((end + k) & ctx_.mascara_end);
        if (ctx_.grande_endian) v = (v << 8) | b;
        else v |= b << (8 * k);
    }
    return v;
}

void Executor::esc_lento(uint32_t end, uint32_t valor, uint32_t larg) {
    end &= ctx_.mascara_end;
    if (larg & kLargLocal) {
        for (uint32_t k = 0, nb = (larg & 0xFF) / 8; k < nb; k++) esc8((end + k) & ctx_.local_masc, valor >> (8 * (ctx_.grande_endian ? nb - 1 - k : k)) & 0xFF);
        return;
    }
    const uint32_t nb = larg / 8;
    if (nb > 1 && (end & (nb - 1)) == 0 && mapa_.chip_esc_larg && !mapa_.esc[end >> mapa_.bits_pagina]) {
        esc_chip_larg(end, larg == 32 ? valor : valor & ((1u << larg) - 1), larg);
        return;
    }
    for (uint32_t k = 0; k < nb; k++)
        esc8((end + k) & ctx_.mascara_end, valor >> (8 * (ctx_.grande_endian ? nb - 1 - k : k)));
}

// Em pedaços de 32 bits, do endereço menor para o maior: é o que o interpretador de referência também faz.
void Executor::vler_lento(uint32_t end, uint32_t larg) {
    if (larg & kLargLocal) {
        for (uint32_t k = 0; k < (larg & 0xFF) / 8; k++) reinterpret_cast<uint8_t*>(ctx_.vet)[k] = (uint8_t)ler8((end + k) & ctx_.local_masc);
        return;
    }
    for (uint32_t k = 0; k < larg / 32; k++) ctx_.vet[k] = ler_lento(end + 4 * k, 32);
}
void Executor::vesc_lento(uint32_t end, uint32_t larg) {
    const uint32_t v[4] = {ctx_.vet[0], ctx_.vet[1], ctx_.vet[2], ctx_.vet[3]};
    if (larg & kLargLocal) {
        for (uint32_t k = 0; k < (larg & 0xFF) / 8; k++) esc8((end + k) & ctx_.local_masc, reinterpret_cast<const uint8_t*>(v)[k]);
        return;
    }
    for (uint32_t k = 0; k < larg / 32; k++) esc_lento(end + 4 * k, v[k], 32);
}

ConfigGerador config_do_gerador(const Tradutor& t, const Mapa& m, bool despacho_rapido) {
    ConfigGerador cfg;
    cfg.bits_pagina = m.bits_pagina;
    cfg.mascara_end = m.mascara_end();
    cfg.despacho_rapido = despacho_rapido;
    cfg.mascara_pc = m.mascara_pc();
    cfg.desloc_pc = t.desloc_pc();
    cfg.grande_endian = m.grande_endian;
    cfg.fp = t.usa_fp();
    // A máscara vira uma instrução só: se os bits não forem contíguos, fica a tabela de páginas.
    if (uint32_t c; m.ram && imediato_logico32(m.fora_da_ram, c)) cfg.fora_da_ram = m.fora_da_ram, cfg.mascara_ram = m.mascara_ram;
    cfg.local = cfg.local_livre = m.local;
    if (m.local) cfg.mascara_ram = m.mascara_ram;
    return cfg;
}
ConfigGerador Executor::config_gerador() const {
    ConfigGerador c = config_do_gerador(t_, mapa_, o_.despacho_rapido);
    c.local_livre = ctx_.local_livre != 0;
    return c;
}

// ------------------------------------------------------------------ blocos

bool Executor::valido(const BlocoX& b) const {
    for (const Trecho& t : b.trechos)
        if (mapa_.de_codigo()[t.pagina] != t.real) return false;
    return true;
}

Executor::BlocoX* Executor::achar(uint32_t pc) {
    if (BlocoX* b = ativo_.get(pc)) return b;
    const uint8_t* p = mapa_.de_codigo()[(pc & ctx_.mascara_end) >> mapa_.bits_pagina];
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
    // Um jogo que se perde e sai executando dados criaria blocos sem fim.
    constexpr size_t kMaxBlocos = 100000;
    if (blocos_.size() >= kMaxBlocos) esquecer_tudo();
    auto bx = std::make_unique<BlocoX>();
    if (!traduzir_bloco(t_, pc, mapa_, bx->ir)) return nullptr;
    est_.traduzidos++;
    bx->pc = pc;
    bx->trechos = bx->ir.trechos;
    if (usar_cache() || fila_) bx->hash = hash_codigo(bx->trechos, mapa_.de_codigo());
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
        const ConfigGerador cfg = config_gerador();
        if (gerar_arm64(bx->ir, cfg, cg, &erro)) {
            if (uint8_t* c = codigo_para(bx.get(), cg.codigo, cg.sites)) {
                bx->codigo = c;
                for (const SiteGerado& st : cg.sites) bx->sites.push_back(Site{st.alvo & mascara_pc_, st.deslocamento});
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
    const uint8_t* p0 = mapa_.de_codigo()[(b->pc & ctx_.mascara_end) >> mapa_.bits_pagina];
    por_chave_[chave(p0, b->pc)] = b;
    for (const Trecho& t : b->trechos) blocos_da_pagina_[t.real].push_back(b);
    if (eh_laco(b->ir) && lacos_.insert(b->pc).second) est_.lacos_espera++;
    marcar_codigo(b, +1);
    for (uint32_t k = 0; k < b->sites.size(); k++) {
        sites_por_alvo_[b->sites[k].alvo].push_back(RefSite{b, k});
        BlocoX* destino = ativo_.get(b->sites[k].alvo);
        if (o_.ligar_blocos && destino && destino->codigo) remendar(b, k, destino);
    }
    return b;
}

// Um bloco que rodava pela IR ganha o código gerado (resultado da thread ou do cache).
void Executor::dar_codigo(BlocoX* b, uint8_t* codigo, const std::vector<SiteGerado>& sites) {
    b->codigo = codigo;
    b->sites.clear();
    for (const SiteGerado& st : sites) b->sites.push_back(Site{st.alvo & mascara_pc_, st.deslocamento});
    for (uint32_t k = 0; k < b->sites.size(); k++) {
        sites_por_alvo_[b->sites[k].alvo].push_back(RefSite{b, k});
        BlocoX* destino = ativo_.get(b->sites[k].alvo);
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
    t.cfg = config_gerador();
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
        if (hash_codigo(e.ir.trechos, mapa_.de_codigo()) == e.hash) return instalar(e);
    return nullptr;
}

Executor::BlocoX* Executor::instalar(const EntradaCache& e) {
    auto bx = std::make_unique<BlocoX>();
    bx->pc = e.pc;
    bx->hash = e.hash;
    bx->nivel = e.nivel;
    bx->ir = e.ir;
    for (Trecho& t : bx->ir.trechos) t.real = mapa_.de_codigo()[t.pagina];
    bx->trechos = bx->ir.trechos;
    bool falta = e.nivel == 0;
    if (gerador()) {
        if (e.nivel >= 1 && !e.codigo.empty()) {
            const uint32_t g = geracao_;
            uint8_t* c = codigo_para(bx.get(), e.codigo, e.sites);
            if (geracao_ != g) return nullptr;  // a memória executável encheu e tudo foi esquecido
            if (c) {
                bx->codigo = c;
                for (const SiteGerado& st : e.sites) bx->sites.push_back(Site{st.alvo & mascara_pc_, st.deslocamento});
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
        const ConfigGerador cfg = config_gerador();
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
        const uint32_t pc = e->pc & mascara_pc_;
        const bool cabe = !mem_ || mem_->usado() < mem_->tamanho() / 2;
        const bool vale = cabe && !ativo_.get(pc) && hash_codigo(e->ir.trechos, mapa_.de_codigo()) == e->hash;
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
            t.cfg = config_gerador();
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
    if (b->codigo) despacho_[b->pc] = nullptr;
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
        if (antes != depois) {
            recalcular_real(t.real);
            if (par_) par_->recalcular_real(t.real);
        }
    }
}

void Executor::recalcular_real(const uint8_t* real) {
    if (indice_sujo_) {
        // Prompt 9B (D-176): mapa pequeno, índice refeito só quando alguém precisa dele.
        esc_por_real_.clear();
        for (uint32_t i = 0; i < mapa_.paginas(); i++)
            if (esc_conhecido_[i]) esc_por_real_[esc_conhecido_[i]].push_back(i);
        indice_sujo_ = false;
    }
    auto it = esc_por_real_.find(real);
    if (it != esc_por_real_.end())
        for (uint32_t i : it->second) recalcular_escrita(i);
}

void Executor::indexar_escrita(uint32_t i) {
    uint8_t* novo = mapa_.esc[i];
    uint8_t* velho = esc_conhecido_[i];
    if (novo == velho) return;
    if (mapa_.paginas() <= kPaginasIndiceTardio) {
        // Mapa pequeno (GB, NES, SMS...): a troca de banco da WRAM muda dezenas de páginas várias vezes por quadro;
        // em vez de mexer no índice a cada uma, ele é refeito inteiro na próxima consulta.
        esc_conhecido_[i] = novo;
        indice_sujo_ = true;
        return;
    }
    if (velho) {
        auto it = esc_por_real_.find(velho);
        if (it != esc_por_real_.end()) {
            auto& l = it->second;
            l.erase(std::remove(l.begin(), l.end(), i), l.end());
            if (l.empty()) esc_por_real_.erase(it);
        }
    }
    if (novo) esc_por_real_[novo].push_back(i);
    esc_conhecido_[i] = novo;
}

void Executor::recalcular_escrita(uint32_t i) {
    uint8_t* p = trancada(i) ? nullptr : mapa_.esc[i];
    esc_rapida_[i] = (p && !codigo_na_pagina_.count(p) && !(par_ && par_->codigo_na_pagina_.count(p))) ? p : nullptr;
}

void Executor::mapa_mudou(uint32_t pagina, uint32_t n) {
    bool mudou = false;
    for (uint32_t i = pagina; i < pagina + n && i < mapa_.paginas(); i++) {
        indexar_escrita(i);
        recalcular_escrita(i);
        if (mapa_.ler[i] != ler_conhecido_[i]) {
            if (gravando_) mudancas_.push_back(MudancaMapa{i, ler_conhecido_[i], mapa_.ler[i]});
            ler_conhecido_[i] = mapa_.ler[i];
            if (!ler_rapida_.empty()) ler_rapida_[i] = !tranca_so_escrita_ && trancada(i) ? nullptr : mapa_.ler[i];
            paginas_mudadas_.push_back(i);
            mudou = true;
        }
    }
    if (mudou) {
        versao_mapa_++;
        pedir_parada();
    }
}

void Executor::trancar(std::span<const Paginas> quais, void (*abrir)(void*), void* dono) {
    destrancar();
    if (ler_rapida_.empty()) ler_rapida_ = mapa_.ler, ctx_.ler_pag = ler_rapida_.data();
    tranca_.assign(quais.begin(), quais.end()), tranca_abrir_ = abrir, tranca_dono_ = dono;
    for (const Paginas& t : tranca_) std::fill_n(ler_rapida_.begin() + t.ini, t.n, nullptr), std::fill_n(esc_rapida_.begin() + t.ini, t.n, nullptr);
}
void Executor::destrancar() {
    std::vector<Paginas> antes;
    antes.swap(tranca_);
    tranca_so_escrita_ = false;
    for (const Paginas& t : antes)
        for (uint32_t i = t.ini; i < t.ini + t.n; i++) ler_rapida_[i] = mapa_.ler[i], recalcular_escrita(i);
    antes.clear();
    tranca_.swap(antes);   // a mesma memória para a próxima
}

void Executor::soltar_leitura() {
    tranca_so_escrita_ = true;
    for (const Paginas& t : tranca_)
        for (uint32_t i = t.ini; i < t.ini + t.n; i++) ler_rapida_[i] = mapa_.ler[i];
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
                if (t.real == p && (off == kPaginaToda || (off >= t.ini && off < t.fim))) {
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
    for (auto& bx : blocos_)  // só as páginas que têm bloco (o mapa do PS1/GBA tem dezenas de milhares)
        for (const Trecho& t : bx->trechos) ativos_na_pagina_[t.pagina].clear();
    blocos_.clear();
    por_chave_.clear();
    ativo_.limpar();
    despacho_.limpar();
    sites_por_alvo_.clear();
    std::vector<const uint8_t*> com_codigo;
    for (const auto& kv : codigo_na_pagina_) com_codigo.push_back(kv.first);
    codigo_na_pagina_.clear();
    blocos_da_pagina_.clear();
    sujas_.clear();
    sujas_real_.clear();
    for (const uint8_t* real : com_codigo) {
        recalcular_real(real);
        if (par_) par_->recalcular_real(real);
    }
    if (mem_) mem_->limpar();
    est_.limpezas++;
}

// ------------------------------------------------------------------ execução

void Executor::entrar(BlocoX* b) { reinterpret_cast<FnEntrar>(trampolim_)(&ctx_, b->codigo); }

void Executor::rodar_normal(uint32_t ate) {
    const FpDoConsole fp(t_.usa_fp(), ctx_.fp_modo);
    sair_pedido_ = false;
    const uint32_t ini = ctx_.ciclos;
    do {
        if (parar_pedido_ || !sujas_.empty() || !paginas_mudadas_.empty()) processar_pendencias();
        ctx_.limite = ate;
        ctx_.regs[kRegCodigoEscrito] = 0;
        ctx_.pc &= mascara_pc_;
        BlocoX* b = o_.motor == Motor::Referencia || ref_.ocupado(ctx_) ? nullptr : achar(ctx_.pc);
        if (!b) {
            ref_.passo(ctx_, *bus_real_);
            est_.passos_referencia++;
            continue;
        }
        est_.entradas++;
        b->usos++;
        if (b->codigo) entrar(b);
        else ctx_.pc = interpretar(b->ir, ctx_, rascunho_valores_);
        // D-489: o bloco parou antes da primeira instrução e a deixou para o interpretador. Com o limite já alcançado, sair aqui seria não
        // andar nada, e a chamada seguinte faria o mesmo para sempre.
    } while ((!passou(ctx_.ciclos, ate) || (ctx_.ciclos == ini && ref_.ocupado(ctx_))) && relatorio_.empty() && !sair_pedido_);
    ref_.arrumar(ctx_);
    if (parar_pedido_ || !sujas_.empty() || !paginas_mudadas_.empty()) processar_pendencias();
}

void Executor::rodar(uint32_t ate) {
    if (!relatorio_.empty()) return;
    receber();
    if (comparar_ && o_.motor != Motor::Referencia) rodar_comparando(ate), repetindo_ = false;
    else rodar_normal(ate);
}

// D-247: comparando, o salto fica desligado (o tradutor e o interpretador rodam todas as voltas, e o interpretador recebe todas
// as leituras de chip); os laços juntados pela tradução continuam sendo comparados.
void Executor::comparar(bool ligado) {
    if (mapa_.local && comparar_ != ligado) esquecer_tudo(), ctx_.local_livre = !ligado;   // a escrita na memória local passa a ser anotada
    comparar_ = ligado, ligar_espera();
}

void Executor::rodar_comparando(uint32_t ate) {
    const Contexto antes = ctx_;
    std::vector<uint8_t> extra_antes, extra_depois;
    if (ctx_.extra) extra_antes.assign(ctx_.extra, ctx_.extra + ctx_.extra_bytes);
    registro_.clear();
    mudancas_.clear();
    externas_.clear();
    gravando_ = true;
    ctx_.esc_pag = esc_nula_.data();
    rodar_normal(ate);
    gravando_ = false;
    ctx_.esc_pag = esc_rapida_.data();
    if (!relatorio_.empty()) return;
    repetindo_ = true;
    const Contexto depois = ctx_;
    if (ctx_.extra) {  // o interpretador refaz a fatia a partir do estado extra de antes
        extra_depois.assign(ctx_.extra, ctx_.extra + ctx_.extra_bytes);
        std::copy(extra_antes.begin(), extra_antes.end(), ctx_.extra);
    }

    // Desfaz as escritas na RAM: o interpretador refaz a fatia a partir do mesmo estado.
    auto fora = externas_.rbegin();
    for (auto it = registro_.rbegin(); it != registro_.rend(); ++it) {
        for (const size_t k = (size_t)(registro_.rend() - it) - 1; fora != externas_.rend() && fora->acesso >= k; ++fora) std::memcpy(fora->onde, fora->antes.data(), fora->antes.size());
        if (it->escrita && it->ram) *it->ram = it->antigo;
        if (it->lida) std::memcpy(it->lida, it->antes, 4);
    }

    Contexto r = antes;
    std::string motivo;

    class Repeticao final : public Barramento {
    public:
        Repeticao(Executor& e, Contexto& r, std::string& motivo) : e_(e), r_(r), motivo_(motivo) {
            // O mapa de leitura no começo da fatia: o de agora, com as páginas que mudaram de volta ao valor antigo.
            for (auto it = e_.mudancas_.rbegin(); it != e_.mudancas_.rend(); ++it) vista_[it->pagina] = it->antigo;
        }
        size_t idx = 0;
        uint32_t ler(uint32_t end, uint32_t larg) override {
            end &= r_.mascara_end;
            const uint32_t nb = larg / 8;
            if (nb > 1 && (end & (nb - 1)) == 0 && e_.mapa_.chip_ler_larg && !pagina(end >> e_.mapa_.bits_pagina))
                return chip_larg(false, end, 0, larg);
            uint32_t v = 0;
            for (uint32_t k = 0; k < nb; k++) {
                const uint32_t b = ler8((end + k) & r_.mascara_end);
                if (r_.grande_endian) v = (v << 8) | b;
                else v |= b << (8 * k);
            }
            return v;
        }
        void esc(uint32_t end, uint32_t v, uint32_t larg) override {
            end &= r_.mascara_end;
            const uint32_t nb = larg / 8;
            // Largo ou em bytes, como o tradutor fez: o mapa de escrita pode ter mudado depois, na mesma fatia (a TLB do SH-4).
            const bool largo = idx < e_.registro_.size() ? e_.registro_[idx].larg == larg : !e_.mapa_.esc[end >> e_.mapa_.bits_pagina];
            if (nb > 1 && (end & (nb - 1)) == 0 && e_.mapa_.chip_esc_larg && largo) {
                chip_larg(true, end, larg == 32 ? v : v & ((1u << larg) - 1), larg);
                return;
            }
            for (uint32_t k = 0; k < nb; k++)
                esc8((end + k) & r_.mascara_end, (v >> (8 * (r_.grande_endian ? nb - 1 - k : k))) & 0xFF);
        }
        uint32_t espiar(uint32_t end) override {
            const uint8_t* p = pagina((end & r_.mascara_end) >> e_.mapa_.bits_pagina);
            return p ? p[end & (e_.mapa_.tamanho_pagina() - 1)] : 0;
        }

    private:
        const uint8_t* pagina(uint32_t i) const {
            if (!vista_.empty()) {
                auto it = vista_.find(i);
                if (it != vista_.end()) return it->second;
            }
            return e_.mapa_.ler[i];
        }
        void avancar(size_t ate) {
            for (; aplicadas_ < ate && aplicadas_ < e_.mudancas_.size(); aplicadas_++)
                vista_[e_.mudancas_[aplicadas_].pagina] = e_.mudancas_[aplicadas_].novo;
        }
        void externas() {   // o que o acesso que acabou de passar gravou na memória por fora
            for (; feitas_ < e_.externas_.size() && e_.externas_[feitas_].acesso < idx; feitas_++) {
                const Externa& x = e_.externas_[feitas_];
                std::memcpy(x.onde, x.depois.data(), x.depois.size());
            }
        }
        std::unordered_map<uint32_t, uint8_t*> vista_;
        size_t aplicadas_ = 0, feitas_ = 0;
        uint32_t chip_larg(bool escrita, uint32_t end, uint32_t v, uint32_t larg) {
            if (!motivo_.empty()) return 0;
            char t[200];
            if (idx >= e_.registro_.size()) {
                std::snprintf(t, sizeof t, "o interpretador %s $%X (%u bits) e o tradutor não (acesso nº %zu)",
                              escrita ? "escreveu em" : "leu", end, larg, idx + 1);
                motivo_ = t;
                return 0;
            }
            const Acesso& a = e_.registro_[idx];
            if (a.escrita != escrita || a.endereco != end || a.larg != larg || (escrita && a.valor != v)) {
                std::snprintf(t, sizeof t, "acesso nº %zu: o interpretador %s $%X (%u bits, $%X); o tradutor %s $%X (%u bits, $%X)",
                              idx + 1, escrita ? "escreveu em" : "leu", end, larg, v, a.escrita ? "escreveu em" : "leu",
                              a.endereco, (uint32_t)a.larg, a.valor);
                motivo_ = t;
                return 0;
            }
            idx++;
            if (feitas_ < e_.externas_.size()) externas();
            if (a.lida) std::memcpy(a.lida, a.depois, 4);
            r_.ciclos += a.ciclos_extra;
            r_.regs[kRegCodigoEscrito] |= a.marca;
            if (a.foto >= 0) avancar((size_t)a.foto);
            return a.valor;
        }
        uint32_t ler8(uint32_t end) {
            const uint8_t* p = pagina(end >> e_.mapa_.bits_pagina);
            if (p) return p[end & (e_.mapa_.tamanho_pagina() - 1)];
            if (!motivo_.empty()) return 0xFF;
            char t[200];
            if (idx >= e_.registro_.size()) {
                std::snprintf(t, sizeof t, "o interpretador leu o chip em $%04X e o tradutor não leu (acesso nº %zu)", end, idx + 1);
                motivo_ = t;
                return 0xFF;
            }
            const Acesso& a = e_.registro_[idx];
            if (a.escrita || a.endereco != end || a.larg != 8) {
                std::snprintf(t, sizeof t, "acesso nº %zu: o interpretador leu $%04X; o tradutor %s $%04X (valor $%02X)",
                              idx + 1, end, a.escrita ? "escreveu em" : "leu", a.endereco, a.valor);
                motivo_ = t;
                return 0xFF;
            }
            idx++;
            if (feitas_ < e_.externas_.size()) externas();
            r_.ciclos += a.ciclos_extra;
            r_.regs[kRegCodigoEscrito] |= a.marca;
            if (a.foto >= 0) avancar((size_t)a.foto);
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
            if (!a.escrita || a.endereco != end || a.valor != v || a.larg != 8) {
                std::snprintf(t, sizeof t, "acesso nº %zu: o interpretador escreveu $%02X em $%04X; o tradutor %s $%04X (valor $%02X)",
                              idx + 1, v, end, a.escrita ? "escreveu em" : "leu", a.endereco, a.valor);
                motivo_ = t;
                return;
            }
            idx++;
            if (feitas_ < e_.externas_.size()) externas();
            if (a.ram) *a.ram = (uint8_t)v;
            if (a.lida) std::memcpy(a.lida, a.depois, 4);
            r_.ciclos += a.ciclos_extra;
            r_.regs[kRegCodigoEscrito] |= a.marca;
            if (a.foto >= 0) avancar((size_t)a.foto);
        }
        Executor& e_;
        Contexto& r_;
        std::string& motivo_;
    };

    Repeticao bus(*this, r, motivo);
    const FpDoConsole fp(t_.usa_fp(), r.fp_modo);
    // As últimas instruções, só com o que muda; o texto é montado se houver diferença.
    struct Passo { uint32_t regs[kMaxRegs], pc, ciclos; };
    constexpr uint64_t kRastro = 24;
    Passo rastro[kRastro];
    uint64_t instr = 0;
    while (!passou(r.ciclos, depois.ciclos)) {
        Passo& x = rastro[instr % kRastro];
        std::memcpy(x.regs, r.regs, sizeof x.regs);
        x.pc = r.pc, x.ciclos = r.ciclos;
        ref_.passo(r, bus);
        instr++;
        if (!motivo.empty()) break;
        if (instr > 20000000) {  // um quadro inteiro do PSP tem 3,7 milhões de ciclos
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
    if (motivo.empty() && ctx_.extra && !std::equal(extra_depois.begin(), extra_depois.end(), ctx_.extra)) {
        for (uint32_t k = 0; k < ctx_.extra_bytes; k++)
            if (extra_depois[k] != ctx_.extra[k]) {
                char t[120];
                std::snprintf(t, sizeof t, "estado extra diferente (byte %u: tradutor $%02X, interpretador $%02X)", k,
                              extra_depois[k], ctx_.extra[k]);
                motivo = t;
                break;
            }
    }
    est_.janelas++;
    est_.instrucoes_comparadas += instr;
    if (!motivo.empty()) {
        std::vector<std::string> v;
        Contexto c = antes;
        for (uint64_t k = instr > kRastro ? instr - kRastro : 0; k < instr; k++) {
            const Passo& x = rastro[k % kRastro];
            std::memcpy(c.regs, x.regs, sizeof c.regs);
            c.pc = x.pc, c.ciclos = x.ciclos;
            v.push_back(ref_.desmontar(c.pc, bus) + "   " + ref_.registradores(c));
        }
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
        std::snprintf(t, sizeof t, "  %3zu %s%u $%04X = $%02X%s\n", k + 1, a.escrita ? "esc" : "ler", (unsigned)a.larg,
                      a.endereco, a.valor, a.ram ? " (RAM)" : " (chip)");
        s += t;
    }
    // IR dos blocos que o tradutor usou a partir do começo da fatia (o primeiro, se ainda existir).
    if (BlocoX* b = ativo_.get(antes.pc & mascara_pc_)) {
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

std::string Executor::relatorio_arm64() const {
    ConfigGerador cfg = config_gerador();
    cfg.contar = true;
    std::map<std::string, std::pair<uint64_t, uint64_t>> ops;   // operação -> vezes, instruções ARM64
    uint64_t total = 0, console = 0;
    for (const auto& b : blocos_) {
        CodigoGerado cg;
        if (!b->usos || b->ir.insts.empty() || !gerar_arm64(b->ir, cfg, cg)) continue;
        console += (uint64_t)b->usos * b->ir.instrucoes;
        for (size_t k = 0; k < b->ir.insts.size(); k++) {
            const Inst& in = b->ir.insts[k];
            std::string nome = info(in.op).nome;
            if (in.op == Op::Ler || in.op == Op::Esc || in.op == Op::SomaF || in.op == Op::SubF) nome += std::to_string(in.larg);
            if (in.op == Op::CarryDe || in.op == Op::OverflowDe) nome += std::string(" de ") + info(b->ir.insts[in.a].op).nome;
            auto& o = ops[nome];
            o.first += b->usos, o.second += (uint64_t)b->usos * cg.por_inst[k], total += (uint64_t)b->usos * cg.por_inst[k];
        }
    }
    std::vector<std::pair<std::string, std::pair<uint64_t, uint64_t>>> v(ops.begin(), ops.end());
    std::sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.second.second > y.second.second; });
    char t[160];
    std::snprintf(t, sizeof t, "ARM64 por operação: %llu instruções geradas para %llu do console (%.2f por instrução)\n",
                  (unsigned long long)total, (unsigned long long)console, console ? (double)total / (double)console : 0);
    std::string s = t;
    for (const auto& [nome, o] : v) {
        if (o.second * 1000 < total) continue;
        std::snprintf(t, sizeof t, "  %-22s %6.2f%%  %12llu vezes  %5.2f por vez\n", nome.c_str(), 100.0 * (double)o.second / (double)total,
                      (unsigned long long)o.first, (double)o.second / (double)o.first);
        s += t;
    }
    return s;
}

}  // namespace rhemu::jit
