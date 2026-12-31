// RH-Emu — IOP em HLE (S6): memória, threads, interrupções, relógios e carregador de módulos.
#include "iop.hpp"

#include <algorithm>

namespace rhemu::ps2 {

namespace {
constexpr uint32_t kTrap = 0x100, kPilhaIrq = 0x8000, kHeap = 0x10000;
constexpr uint64_t kNunca = ~0ull;
int linha_dma(int canal) { return canal < 7 ? 0x20 + canal : 0x28 + canal - 7; }
int linha_relogio(int k) { return k < 3 ? 4 + k : 14 + k - 3; }
}  // namespace

Iop::Iop() {
    jit::Mapa& m = c_.mapa;
    m.espera = true;   // só lendo a RAM (D-444)
    m.preparar(29, 12);
    m.bits_pc = 32;
    m.chip = this;
    m.chip_ler = [](void* o, uint32_t e) -> uint32_t { return eu(o)->ler_chip(e, 8); };
    m.chip_esc = [](void* o, uint32_t e, uint32_t v) { eu(o)->esc_chip(e, v & 0xFF, 8); };
    m.chip_ler_larg = [](void* o, uint32_t e, uint32_t l) -> uint32_t { return eu(o)->ler_chip(e, l); };
    m.chip_esc_larg = [](void* o, uint32_t e, uint32_t v, uint32_t l) { eu(o)->esc_chip(e, v, l); };
    for (uint32_t a = 0; a < 0x800000; a += kIopRam) m.ligar(a, kIopRam, ram_, true, true);
    m.ligar(0x1F800000, sizeof rapida_, rapida_, true, true);
    ref_.mapa = &m;
    ganchos_.dono = this;
    ganchos_.chamada = [](void* o, uint32_t) {
        eu(o)->chamada_ = true;
        eu(o)->parar();
        return true;
    };
    c_.ctx.usuario = &ganchos_;
    c_.ctx.espera[mips::EspCarga][0] = 1;
    registrar_libs();
}

void Iop::reiniciar() {
    std::memset(ram_, 0, sizeof ram_);
    std::memset(rapida_, 0, sizeof rapida_);
    ths_.clear(), semas_.clear(), evs_.clear(), caixas_.clear(), vpls_.clear(), fpls_.clear(), mem_.clear(), alarmes_.clear();
    exportadas_.clear(), mods_.clear(), filas_rpc_.clear(), cmds_.clear();
    for (auto& r : rel_) r = {};
    for (auto& r : trat_) r = {};
    for (auto& l : vbl_) for (auto& r : l) r = {};
    std::memset(reg_dma_, 0, sizeof reg_dma_), std::memset(reg_dicr_, 0, sizeof reg_dicr_), std::memset(reg_dpcr_, 0, sizeof reg_dpcr_);
    std::memset(reg_outro_, 0, sizeof reg_outro_), std::memset(sreg, 0, sizeof sreg);
    reg_istat_ = reg_imask_ = 0;
    dma_volta_[0] = dma_volta_[1] = 0;
    atual_ = nullptr;
    irq_pend_ = irq_masc_ = 0;
    irq_on_ = true, sem_troca_ = chamada_ = ret_visto_ = false;
    em_irq_ = 0, ids_ = 1, strtok_ = 0;
    diario_.clear();
    sio2.reiniciar();
    mem_[0] = kHeap;
    for (uint32_t k = 1; k < 16; k++) w32(kTrap + 8 * k, 0x0000000Cu | k << 6);
    // Tabela de caracteres do sysclib: 1 maiúscula, 2 minúscula, 4 dígito, 8 espaço, 16 pontuação, 32 controle, 64 hexadecimal.
    for (int k = 0; k < 256; k++) {
        uint8_t t = 0;
        if (k < 128) {
            const char c = (char)k;
            if (c >= 'A' && c <= 'Z') t = c <= 'F' ? 0x41 : 1;
            else if (c >= 'a' && c <= 'z') t = c <= 'f' ? 0x42 : 2;
            else if (c >= '0' && c <= '9') t = 4;
            else if (c == ' ') t = 0x88;
            else if (c >= 9 && c <= 13) t = 0x28;
            else t = c < 32 || c == 127 ? 0x20 : 0x10;
        }
        ram_[0x1000 + k] = t;
    }
    mips::reiniciar(c_.ctx);
    c_.ctx.regs[mips::SR] = 0;
    t_ = 0, base_ = c_.ctx.ciclos;
    if (c_.exec) c_.exec->esquecer_tudo();
}

void Iop::escrita_externa(uint32_t a, uint32_t n) {
    if (!c_.exec) return;
    a &= kIopRam - 1;
    for (uint32_t o = a & ~0xFFFu; o < a + n && o < kIopRam; o += 0x1000) c_.exec->escrita_externa(ram_, std::max(o, a));
}

// ---------------------------------------------------------------- memória do sistema (blocos de 256 bytes)
uint32_t Iop::alocar(uint32_t n, uint32_t modo, uint32_t end) {
    n = (n + 255) & ~255u;
    if (!n || n > kIopRam) return 0;
    if (modo == 2) {
        end &= ~255u;
        for (auto& [a, t] : mem_) if (end < a + t && a < end + n) return 0;
        if (end + n > kIopRam) return 0;
        mem_[end] = n;
        return end;
    }
    uint32_t achado = 0, livre = 0;
    for (auto i = mem_.begin(); i != mem_.end(); ++i) {
        livre = i->first + i->second;
        const auto j = std::next(i);
        const uint32_t ate = j == mem_.end() ? kIopRam : j->first;
        if (ate - livre < n) continue;
        achado = modo == 1 ? ate - n : livre;
        if (modo == 0) break;
    }
    if (achado) mem_[achado] = n;
    return achado;
}
bool Iop::liberar(uint32_t a) { return a && mem_.erase(a & (kIopRam - 1)); }
uint32_t Iop::memoria_livre(bool maior) const {
    uint32_t total = 0, m = 0;
    for (auto i = mem_.begin(); i != mem_.end(); ++i) {
        const auto j = std::next(i);
        const uint32_t v = (j == mem_.end() ? kIopRam : j->first) - i->first - i->second;
        total += v, m = std::max(m, v);
    }
    return maior ? m : total;
}

// ---------------------------------------------------------------- threads
Iop::Th* Iop::nova(uint32_t attr, uint32_t option, uint32_t f, uint32_t tam, int prio, int& erro) {
    if (attr & ~0x03000008u) return erro = -401, nullptr;
    if (f & 3) return erro = -402, nullptr;
    if (prio < 1 || prio > 126) return erro = -403, nullptr;
    if (tam < 0x130) return erro = -404, nullptr;
    const uint32_t n = (tam + 255) & ~255u, a = tam > kIopRam ? 0 : alocar(n, 1);
    if (!a) return erro = -400, nullptr;
    auto t = std::make_unique<Th>();
    t->id = ids_++, t->attr = attr, t->option = option, t->entrada = f, t->pilha = a, t->tam_pilha = n, t->gp = R()[28];
    t->prio_ini = prio, t->prio = 0, t->estado = Parada;
    std::memset(t->regs, 0, sizeof t->regs), t->pc = f;
    Th* q = t.get();
    ths_[q->id] = std::move(t);
    return q;
}
void Iop::comecar(Th& t, uint32_t a0, uint32_t a1) {
    std::memset(p(t.pilha), 0xFF, t.tam_pilha);
    std::memset(t.regs, 0, sizeof t.regs);
    t.prio = t.prio_ini, t.acordadas = 0, t.irq = true;
    t.molduras.clear();
    t.pc = t.entrada;
    t.regs[4] = a0, t.regs[5] = a1, t.regs[28] = t.gp, t.regs[29] = t.pilha + t.tam_pilha - 40, t.regs[30] = t.regs[29], t.regs[31] = kTrap + 8 * TrFimThread;
    pronta(t);
}
void Iop::pronta(Th& t) { t.estado = Pronta, t.ordem = ordem_++; }
void Iop::acordar(Th& t, uint32_t ret) {
    t.esp = t.esp_id = 0;
    t.regs[2] = ret;
    if (t.estado & Suspensa) t.estado = Suspensa;
    else pronta(t);
}
uint32_t Iop::esperar(int tipo, int id, uint64_t acorda) {
    atual_->estado = Espera, atual_->esp = tipo, atual_->esp_id = id, atual_->acorda = acorda, atual_->ordem = ordem_++;
    return 0;
}
void Iop::parar_thread(Th& t) { t.estado = Parada, t.esp = t.esp_id = 0, t.molduras.clear(); }
void Iop::apagar(Th& t) {
    liberar(t.pilha);
    if (atual_ == &t) atual_ = nullptr;
    ths_.erase(t.id);
}
void Iop::guardar() {
    std::memcpy(atual_->regs, R(), sizeof atual_->regs);
    atual_->pc = c_.ctx.pc, atual_->irq = irq_on_;
}
void Iop::escolher() {
    if (em_irq_) return;
    if (atual_ && atual_->estado == Roda && (sem_troca_ || !irq_on_)) return;
    Th* m = nullptr;
    for (auto& [k, t] : ths_)
        if (t->estado == Pronta && (!m || t->prio < m->prio || (t->prio == m->prio && t->ordem < m->ordem))) m = t.get();
    if (atual_ && atual_->estado == Roda) {
        if (!m || m->prio >= atual_->prio) return;
        guardar();
        atual_->estado = Pronta, atual_->ordem = --frente_;
    } else if (atual_) {
        guardar();
        if (atual_->apagar) apagar(*atual_);
    }
    atual_ = m;
    if (!m) { irq_on_ = true; return; }
    m->estado = Roda;
    std::memcpy(R(), m->regs, sizeof m->regs);
    c_.ctx.pc = m->pc, irq_on_ = m->irq;
}
std::vector<Iop::Th*> Iop::esperando(int tipo, int id, bool por_prio) {
    std::vector<Th*> v;
    for (auto& [k, t] : ths_) if (t->esp == tipo && t->esp_id == id) v.push_back(t.get());
    std::sort(v.begin(), v.end(), [&](Th* a, Th* b) { return por_prio && a->prio != b->prio ? a->prio < b->prio : a->ordem < b->ordem; });
    return v;
}

// ---------------------------------------------------------------- execução
void Iop::correr(uint32_t n) {
    if (c_.exec->diferenca()) { c_.ctx.ciclos += n; return; }
    c_.exec->rodar(c_.ctx.ciclos + std::max(1u, n));
    if (chamada_) atender();
}
void Iop::rodar(uint64_t ate) {
    while (agora() < ate) {
        vencer();
        atender_irq();
        escolher();
        const uint64_t t = agora(), prox = std::min(proximo(ate), ate);
        if (!atual_) {
            if (prox > t) c_.ctx.ciclos += (uint32_t)std::min<uint64_t>(prox - t, 1u << 30);
        } else {
            correr(prox > t ? (uint32_t)std::min<uint64_t>(prox - t, 1u << 20) : 1);
        }
        t_ = agora(), base_ = c_.ctx.ciclos;
    }
}
void Iop::atender() {
    chamada_ = false;
    const uint32_t cod = r32(c_.ctx.pc) >> 6 & 0xFFFFF, lib = cod >> 12, fn = cod & 0xFFF;
    if (!lib) { armadilha(fn); escolher(); return; }
    pc_chamada_ = c_.ctx.pc;
    c_.ctx.pc = R()[31];
    c_.ctx.ciclos += 40;
    uint32_t ret = 0;
    sem_ret_ = false;
    if (lib <= libs_.size()) {
        Lib& l = libs_[lib - 1];
        const auto i = l.f.find((int)fn);
        if (i != l.f.end()) ret = i->second(*this);
        else if (!elo.outra || !elo.outra(l.nome, (int)fn, ret)) falta("IOP: " + l.nome + " " + std::to_string(fn));
    }
    if (!sem_ret_) R()[2] = ret;
    escolher();
}
void Iop::empilhar(int tipo, uint32_t f, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t aux, uint32_t aux2) {
    Moldura q{tipo, {}, c_.ctx.pc, aux, aux2};
    std::memcpy(q.regs, R(), sizeof q.regs);
    atual_->molduras.push_back(q);
    R()[4] = a0, R()[5] = a1, R()[6] = a2, R()[29] -= 64, R()[31] = kTrap + 8 * (uint32_t)tipo;
    c_.ctx.pc = f;
    sem_ret_ = true;
}
void Iop::armadilha(uint32_t k) {
    const uint32_t v0 = R()[2];
    if (k == TrRetorno) { ret_visto_ = true; return; }
    if (!atual_) return;
    Th& t = *atual_;
    if (k == TrFimThread) { parar_thread(t); return; }
    if (k == TrFimCarga) {   // o _start de um módulo pedido pelo console
        const Rpc r = std::move(t.pedido);
        const int m = t.modulo;
        const bool avisa = t.com_pedido;
        parar_thread(t), t.apagar = true;
        escolher();
        if (avisa && elo.modulo_pronto) elo.modulo_pronto(r, m, (int)v0);
        return;
    }
    if (t.molduras.empty()) { parar_thread(t); return; }
    const Moldura q = t.molduras.back();
    t.molduras.pop_back();
    std::memcpy(R(), q.regs, sizeof q.regs);
    c_.ctx.pc = q.pc;
    if (k == TrFimModulo) {
        R()[2] = q.aux;
        if (q.aux2) w32(q.aux2, v0);
    } else if (k == TrFimRpc) {
        devolver(q.aux, v0);
    }
}
uint32_t Iop::chamar(uint32_t f, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    uint32_t regs[34];
    std::memcpy(regs, R(), sizeof regs);
    const uint32_t pc = c_.ctx.pc;
    const bool on = irq_on_, visto = ret_visto_, sr = sem_ret_;
    irq_on_ = false, ret_visto_ = false;
    R()[4] = a0, R()[5] = a1, R()[6] = a2, R()[7] = a3;
    R()[29] = kPilhaIrq - 64 - 0x1000 * (uint32_t)em_irq_, R()[31] = kTrap + 8 * TrRetorno;
    c_.ctx.pc = f;
    em_irq_++;
    for (int n = 0; !ret_visto_ && n < 200000 && !c_.exec->diferenca(); n++) correr(1000);
    em_irq_--;
    const uint32_t v = R()[2];
    std::memcpy(R(), regs, sizeof regs);
    c_.ctx.pc = pc, irq_on_ = on, ret_visto_ = visto, sem_ret_ = sr;
    return v;
}

// ---------------------------------------------------------------- tempo e interrupções
uint64_t Iop::passo_relogio(int k) const {
    const uint32_t m = rel_[k].modo;
    if (m >> 8 & 1) return k == 0 ? 3 : k == 1 || k == 3 ? kIopHz / 15734 : 1;  // pixel e linha
    if (k == 2) return m >> 9 & 1 ? 8 : 1;
    static const uint64_t d[4] = {1, 8, 16, 256};
    return k >= 4 ? d[m >> 13 & 3] : 1;
}
uint32_t Iop::contagem(int k) const {
    const Relogio& r = rel_[k];
    const uint64_t v = r.base + (agora() - r.desde) / passo_relogio(k);
    return k < 3 ? (uint32_t)v & 0xFFFF : (uint32_t)v;
}
uint64_t Iop::estouro(int k, bool alvo) const {
    const Relogio& r = rel_[k];
    if (!(r.modo & (alvo ? 0x18 : 0x20)) || (alvo && r.passou)) return kNunca;
    const uint64_t max = k < 3 ? 0x10000 : 1ull << 32, fim = alvo ? (r.alvo > r.base ? r.alvo : max + r.alvo) : max;
    return r.desde + (fim - r.base) * passo_relogio(k);
}
uint64_t Iop::proximo(uint64_t ate) const {
    uint64_t t = ate;
    for (const auto& a : alarmes_) t = std::min(t, a.t);
    for (const uint64_t d : dma_volta_) if (d) t = std::min(t, d);
    for (const auto& [k, h] : ths_) if (h->esp == EspTempo) t = std::min(t, h->acorda);
    for (int k = 0; k < 6; k++) t = std::min({t, estouro(k, true), estouro(k, false)});
    return t;
}
void Iop::vencer() {
    const uint64_t t = agora();
    for (int b = 0; b < 2; b++) if (dma_volta_[b] && dma_volta_[b] <= t) dma_volta_[b] = 0, fim_dma(b, b ? 0 : 4);
    for (size_t k = 0; k < alarmes_.size();) {
        if (alarmes_[k].t > t) { k++; continue; }
        const Alarme a = alarmes_[k];
        alarmes_.erase(alarmes_.begin() + (long)k);
        const uint32_t n = chamar(a.f, a.arg);
        if (n) alarmes_.push_back({a.t + n, a.f, a.arg});
        k = 0;
        if (agora() > t + 100000) break;
    }
    for (auto& [k, h] : ths_) if (h->esp == EspTempo && h->acorda <= t) acordar(*h, 0);
    for (int k = 0; k < 6; k++) {
        Relogio& r = rel_[k];
        for (const bool alvo : {true, false}) {
            const uint64_t e = estouro(k, alvo);
            if (e > t) continue;
            if (alvo && !(r.modo & 8)) r.passou = true;
            else r.base = 0, r.desde = e, r.passou = false;
            const uint32_t f = alvo ? r.f_alvo : r.f_volta;
            r.modo |= alvo ? 0x800 : 0x1000;
            if (f) {
                const uint32_t n = chamar(f, alvo ? r.a_alvo : r.a_volta);
                if (alvo && n) r.alvo = n;
                else if (alvo) r.modo &= ~0x18u;
            } else if (r.modo & (alvo ? 0x10 : 0x20)) {
                interrupcao(linha_relogio(k));
            }
        }
    }
}
void Iop::fim_dma(int b, int k) {
    reg_dma_[b][4 * k + 2] &= ~0x01000000u;
    reg_dicr_[b] |= 1u << (24 + k);
    interrupcao(linha_dma(7 * b + k));
}
void Iop::sio2_dma(uint32_t* c) {   // canal 12: espera o chip ter a resposta
    const uint32_t a = c[0] & (kIopRam - 1), n = std::min(4 * (c[1] & 0xFFFF) * std::max(1u, c[1] >> 16), kIopRam - a);
    if (!sio2.entregar(p(a), n)) return;
    escrita_externa(a, n);
    fim_dma(1, 5);
}
void Iop::vblank(bool inicio) {
    interrupcao(inicio ? 0 : 11);
    for (const Trat& v : vbl_[!inicio]) if (v.tem && v.f) chamar(v.f, v.arg);
    for (Th* t : esperando(EspVblank, inicio ? 0 : 1, false)) acordar(*t, 0);
}
void Iop::atender_irq() {
    if (!irq_on_ || em_irq_) return;
    for (uint64_t q; (q = irq_pend_ & irq_masc_) != 0;) {
        const int k = __builtin_ctzll(q);
        irq_pend_ &= ~(1ull << k);
        if (k < 32) reg_istat_ |= 1u << k;
        const Trat h = trat_[k];
        if (h.tem && h.f && !chamar(h.f, h.arg)) irq_masc_ &= ~(1ull << k);
    }
    irq_pend_ &= irq_masc_ | 0xFFFFFFFF00000000ull;
}

// ---------------------------------------------------------------- registradores do IOP
uint32_t Iop::ler_chip(uint32_t e, uint32_t l) {
    e &= 0x1FFFFFFF;
    const uint32_t bits = l == 8 ? 0xFF : l == 16 ? 0xFFFF : ~0u, s = 8 * (e & 3);
    if (e >= 0x1F801000 && e < 0x1F802000) {
        const uint32_t a = e & 0xFFC;
        uint32_t v = reg_outro_[a >> 2 & 0xFF];
        if (a == 0x070) v = reg_istat_;
        else if (a == 0x074) v = reg_imask_;
        else if (a == 0x078) { v = irq_on_; irq_on_ = false; }
        else if (a >= 0x080 && a < 0x0F0) v = reg_dma_[0][(a - 0x80) >> 2];
        else if (a == 0x0F0) v = reg_dpcr_[0];
        else if (a == 0x0F4) v = reg_dicr_[0];
        else if (a >= 0x500 && a < 0x570) v = reg_dma_[1][(a - 0x500) >> 2];
        else if (a == 0x570) v = reg_dpcr_[1];
        else if (a == 0x574) v = reg_dicr_[1];
        else if ((a >= 0x100 && a < 0x130) || (a >= 0x480 && a < 0x4B0)) {
            const int k = a < 0x400 ? (int)(a - 0x100) >> 4 : 3 + ((int)(a - 0x480) >> 4);
            const uint32_t r = a & 12;
            v = r == 0 ? contagem(k) : r == 4 ? rel_[k].modo : r == 8 ? rel_[k].alvo : 0;
            if (r == 4) rel_[k].modo &= ~0x1800u;
        } else if (a == 0x450) v = 8;
        return v >> s & bits;
    }
    if (e >= 0x1F808200 && e < 0x1F808300) return sio2.ler(e - 0x1F808200) >> s & bits;
    if (e >= 0x1FC00000) return 0;
    return elo.chip_ler ? elo.chip_ler(e, l) : 0;
}
void Iop::esc_chip(uint32_t e, uint32_t v, uint32_t l) {
    e &= 0x1FFFFFFF;
    if (e >= 0x1F808200 && e < 0x1F808300) {
        if (!sio2.escrever(e - 0x1F808200, v)) return;
        if (uint32_t* c = &reg_dma_[1][4 * 5]; c[2] >> 24 & 1) sio2_dma(c);   // a volta já estava pedida
        interrupcao(17), parar();
        return;
    }
    if (e < 0x1F801000 || e >= 0x1F802000) {
        if (elo.chip_esc) elo.chip_esc(e, v, l);
        return;
    }
    const uint32_t a = e & 0xFFC, s = 8 * (e & 3), m = (l == 8 ? 0xFFu : l == 16 ? 0xFFFFu : ~0u) << s;
    const auto por = [&](uint32_t& r) { r = (r & ~m) | (v << s & m); };
    const auto dma = [&](int b, uint32_t i) {
        uint32_t* c = &reg_dma_[b][i & ~3u];
        por(reg_dma_[b][i]);
        if ((i & 3) != 2 || !(c[2] >> 24 & 1)) return;
        const int canal = 7 * b + (int)(i >> 2);
        if ((canal == 4 || canal == 7) && elo.dma_spu) {
            const uint32_t n = (c[1] & 0xFFFF) * std::max(1u, c[1] >> 16);
            const uint64_t demora = elo.dma_spu(canal == 7, c[0], n, c[2] & 1);
            if (!(c[2] & 1)) escrita_externa(c[0], n * 4);
            dma_volta_[b] = agora() + std::max<uint64_t>(1, demora);
            parar();
            return;
        }
        if (canal == 11) {
            const uint32_t bloco = 4 * (c[1] & 0xFFFF), n = std::min(bloco * std::max(1u, c[1] >> 16), kIopRam - (c[0] & (kIopRam - 1)));
            sio2.receber(p(c[0]), bloco, n);
        } else if (canal == 12) {
            sio2_dma(c);
            return;
        }
        fim_dma(b, (int)(i >> 2));
    };
    const auto dicr = [&](uint32_t& d) { const uint32_t f = d & 0x7F000000 & ~(v << s & m); por(d); d = (d & 0x00FFFFFF) | f; };
    if (a == 0x070) reg_istat_ &= v << s | ~m;
    else if (a == 0x074) por(reg_imask_);
    else if (a == 0x078) irq_on_ = v & 1;
    else if (a >= 0x080 && a < 0x0F0) dma(0, (a - 0x80) >> 2);
    else if (a == 0x0F0) por(reg_dpcr_[0]);
    else if (a == 0x0F4) dicr(reg_dicr_[0]);
    else if (a >= 0x500 && a < 0x570) dma(1, (a - 0x500) >> 2);
    else if (a == 0x570) por(reg_dpcr_[1]);
    else if (a == 0x574) dicr(reg_dicr_[1]);
    else if ((a >= 0x100 && a < 0x130) || (a >= 0x480 && a < 0x4B0)) {
        Relogio& r = rel_[a < 0x400 ? (a - 0x100) >> 4 : 3 + ((a - 0x480) >> 4)];
        const uint32_t q = a & 12, n = contagem((int)(&r - rel_));
        if (q == 0) r.base = v, r.desde = agora();
        else if (q == 4) r.modo = v & 0x7FFF, r.base = 0, r.desde = agora();
        else if (q == 8) r.alvo = v, r.base = n, r.desde = agora();
        r.passou = false;
        parar();
    } else por(reg_outro_[a >> 2 & 0xFF]);
}

// ---------------------------------------------------------------- módulos (.irx)
Iop::Modulo* Iop::instalar(const std::vector<uint8_t>& d, const std::string& nome, int& erro) {
    const auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; };
    const auto u16 = [&](size_t o) { return u32(o) & 0xFFFF; };
    erro = -201;  // KE_ILLEGAL_OBJECT
    if (d.size() < 52 || u32(0) != 0x464C457F || (u16(16) != 0xFF80 && u16(16) != 0xFF81)) return nullptr;
    const uint32_t ph = u32(28), nph = u16(44), sh = u32(32), nsh = u16(48);
    uint32_t gp = 0, base = 0, tam = 0, texto_ini = 0;
    std::string interno;
    for (uint32_t k = 0; k < nph; k++) {
        const uint32_t h = ph + 32 * k, o = u32(h + 4);
        if (u32(h) == 0x70000080) {
            gp = u32(o + 8);
            for (uint32_t c = o + 26; c < d.size() && d[c]; c++) interno += (char)d[c];
        } else if (u32(h) == 1) {
            const uint32_t n = u32(h + 16);
            tam = u32(h + 20), texto_ini = u32(h + 8);
            if ((size_t)o + n > d.size() || tam > kIopRam || n > tam) return nullptr;
            base = alocar(tam + 16);
            if (!base) { erro = -400; return nullptr; }
            std::memset(p(base), 0, tam);
            std::memcpy(p(base), &d[o], n);
        }
    }
    if (!base) return nullptr;
    const uint32_t soma = base - texto_ini;
    for (uint32_t k = 0; k < nsh; k++) {
        const uint32_t h = sh + 40 * k;
        if (u32(h + 4) != 9) continue;
        const uint32_t o = u32(h + 16), n = u32(h + 20) / 8;
        std::vector<uint32_t> altos;
        for (uint32_t r = 0; r < n; r++) {
            const uint32_t onde = u32(o + 8 * r) + soma, tipo = u32(o + 8 * r + 4) & 0xFF;
            if (onde + 4 > kIopRam) continue;
            uint32_t v = r32(onde);
            if (tipo == 2) w32(onde, v + soma);
            else if (tipo == 4) w32(onde, (v & 0xFC000000) | (((v & 0x3FFFFFF) + (soma >> 2)) & 0x3FFFFFF));
            else if (tipo == 5) altos.push_back(onde);
            else if (tipo == 6) {
                const uint32_t baixo = (uint32_t)(int32_t)(int16_t)v;
                for (uint32_t a : altos) {
                    const uint32_t x = r32(a), e = (x << 16) + baixo + soma;
                    w32(a, (x & 0xFFFF0000) | ((e + 0x8000) >> 16));
                }
                altos.clear();
                w32(onde, (v & 0xFFFF0000) | ((baixo + soma) & 0xFFFF));
            }
        }
    }
    escrita_externa(base, tam);
    ligar_importacoes(base, base + tam);
    Modulo m{ids_++, interno.empty() ? nome : interno, base, tam, u32(24) + soma, gp + soma};
    return &(mods_[m.id] = m);
}
void Iop::ligar_importacoes(uint32_t ini, uint32_t fim) {
    for (uint32_t a = ini; a + 28 <= fim; a += 4) {
        if (r32(a) != 0x41E00000 || r32(a + 4)) continue;
        char n[9] = {};
        std::memcpy(n, p(a + 12), 8);
        const std::string nome = std::string(n);
        const auto ex = exportadas_.find(nome);
        uint32_t lib = 0;
        for (size_t k = 0; k < libs_.size(); k++) if (libs_[k].nome == nome) lib = (uint32_t)k + 1;
        if (!lib && ex == exportadas_.end()) libs_.push_back({nome, {}}), lib = (uint32_t)libs_.size();
        for (uint32_t s = a + 20; s + 8 <= fim && r32(s) == 0x03E00008; s += 8) {
            const uint32_t fn = r32(s + 4) & 0xFFFF;
            if (ex != exportadas_.end()) {
                uint32_t t = ex->second + 20;
                for (uint32_t k = 0; k < fn && r32(t); k++) t += 4;
                w32(s, 0x08000000 | (r32(t) >> 2 & 0x3FFFFFF)), w32(s + 4, 0);
            } else {
                w32(s, 0xC | (lib << 12 | (fn & 0xFFF)) << 6);
            }
        }
    }
}
uint32_t Iop::pilha_args(uint32_t sp, const std::vector<std::string>& args, uint32_t& argc, uint32_t& argv) {
    std::vector<uint32_t> q;
    for (const auto& s : args) {
        sp -= ((uint32_t)s.size() + 4) & ~3u;
        std::memcpy(p(sp), s.c_str(), s.size() + 1);
        q.push_back(sp);
    }
    sp = (sp - 4 * ((uint32_t)q.size() + 1)) & ~15u;
    argc = (uint32_t)q.size(), argv = sp;
    for (size_t k = 0; k < q.size(); k++) w32(sp + 4 * (uint32_t)k, q[k]);
    w32(sp + 4 * argc, 0);
    return sp - 64;
}
int Iop::carregar_modulo(const std::vector<uint8_t>& irx, const std::string& nome, const std::vector<std::string>& args,
                         const Rpc* pedido, std::string& erro) {
    int e = 0;
    Modulo* m = instalar(irx, nome, e);
    if (!m) { erro = nome + ": módulo do IOP inválido (" + std::to_string(e) + ")"; return e; }
    Th* t = nova(0x02000000, 0, m->entrada & ~3u, 0x4000, 8, e);
    if (!t) { erro = "sem memória no IOP"; return e; }
    t->gp = m->gp, t->modulo = m->id;
    if (pedido) t->pedido = *pedido, t->com_pedido = true;
    comecar(*t, 0, 0);
    std::vector<std::string> a = {nome};
    a.insert(a.end(), args.begin(), args.end());
    uint32_t argc, argv;
    t->regs[29] = pilha_args(t->regs[29], a, argc, argv);
    t->regs[4] = argc, t->regs[5] = argv, t->regs[31] = kTrap + 8 * TrFimCarga;
    return m->id;
}
}  // namespace rhemu::ps2
