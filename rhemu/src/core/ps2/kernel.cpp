// RH-Emu — kernel do EE em HLE (S6): threads, semáforos, tratadores de interrupção, alarmes e o SIF visto do EE. Números
// e estruturas: cabeçalhos do ps2sdk; o comportamento vem dos resultados do console de verdade no ps2autotests.
#include <algorithm>

#include "ps2.hpp"

#include "rhemu/util.hpp"

namespace rhemu::ps2 {
namespace {
constexpr uint32_t kFimThread = 0x1008, kFimTrat = 0x1010, kPilhaKernel = 0x7F000;
constexpr uint32_t kErro = ~0u;
constexpr uint32_t kDeci2 = 0x2000, kNumDeci2 = 32;   // os canais do DECI2 na memória do kernel: em uso, protocolo e o pacote do jogo
constexpr uint32_t kTabela = 0x11F80, kTrechos = 0x13000;   // as chamadas do sistema: um endereço por número, e o trecho de 16 bytes de cada um
constexpr uint32_t kTlb = 0x14000, kNumTlb = 48;         // a TLB que o jogo pensa que escreve: máscara, EntryHi e os dois EntryLo de cada entrada
constexpr uint32_t trecho(uint32_t n) { return 0x80000000u | (kTrechos + 16 * n); }
}

// A memória do kernel que as bibliotecas dos jogos leem (D-626): a tabela das 256 chamadas do sistema, onde SetSyscall escreve, e o par
// lui/ori que dá o endereço dela em 0x800002F0. Cada entrada aponta para um trecho nosso, que só faz a chamada daquele número com o código
// 4 (kSysOriginal): a do kernel, mesmo que o jogo tenha posto outra no lugar. Nada aqui vem do kernel da Sony além dos dois endereços.
void Ps2::armadilha_da_volta() { w32(kVoltaJogo, 0x0Cu | kSysVolta << 6); }
void Ps2::memoria_do_kernel() {
    armadilha_da_volta();
    w32(0x2F0, 0x3C1A0000u | (0x80000000u | kTabela) >> 16), w32(0x2F4, 0), w32(0x2F8, 0x375A0000u | (kTabela & 0xFFFF)), w32(0x2FC, 0);
    for (uint32_t n = 0; n < 256; n++) {
        const uint32_t t = kTrechos + 16 * n;
        w32(t, 0x24030000u | n), w32(t + 4, 0x0Cu | kSysOriginal << 6), w32(t + 8, 0x03E00008), w32(t + 12, 0);
        const auto j = sys_jogo_.find(n);
        w32(kTabela + 4 * n, j != sys_jogo_.end() && j->second ? j->second : trecho(n));
    }
}
// A função que o jogo pôs no lugar da chamada n e que vai atendê-la; 0 = nenhuma: o HLE atende. Toda chamada trocada vai para o jogo (D-675),
// menos as desta lista, em que a do jogo mexeria no que o HLE não tem como seguir:
//   55 a 59  a TLB: o EE traduzido não tem tlbwr, tlbwi, tlbr nem tlbp, e o mapa é fixo (D-676);
//   5A       a Copy do jogo só copia, como a nossa, que ainda guarda a página reservada da saída de segurança (D-677);
//   74       SetSyscall: quem escreve a tabela é o HLE (D-677);
//   FC a FF  os alarmes do jogo contam com o tratador do relógio 3 do kernel, que aqui não existe (D-677).
uint32_t Ps2::vai_ao_jogo(uint32_t n) {
    if (n > 255 || (n >= 0x55 && n <= 0x5A) || n == 0x74 || n >= 0xFC || sys_cod_ == kSysOriginal || sys_cod_ == 1 || sys_cod_ == kSysVolta) return 0;
    const uint32_t f = r32(kTabela + 4 * n);
    return f == trecho(n) || (f & 3) ? 0 : f;
}
// Como o kernel do console (D-678): a função roda com os registradores do jogo e, quando volta, o jogo segue da instrução depois da syscall com
// tudo como estava, menos v0 e v1. O ra dela aponta para um trecho nosso, que só faz a syscall com o código 6 (voltar_ao_jogo). O que se
// guarda fica fora da memória do console: na RAM do kernel, a busca do próprio jogo acharia ali os argumentos dela.
void Ps2::levar_ao_jogo(uint32_t n, uint32_t f) {
    const uint32_t pc = ee.ctx.pc, ra = R()[4 * 31];
    Volta v;
    v.dono = dono(), v.n = n, v.f = f, v.pc = pc, v.sp = R()[4 * 29];
    std::memcpy(v.regs, R(), sizeof v.regs);
    if (voltas_.size() >= 256) voltas_.erase(voltas_.begin());   // as que o jogo abandonou
    voltas_.push_back(v);
    R()[4 * 31] = kVoltaJogo, R()[4 * 31 + 1] = 0;
    ee.ctx.pc = f;
    if (!calado && levadas_.size() < 24 && levadas_.insert({n, f, pc, ra}).second)
        anotar("PS2: a chamada %x vai para a função do jogo em %08x, de %08x, volta para %08x", n, f, pc - 4, ra);
}
bool Ps2::voltar_ao_jogo() {
    const int d = dono();
    for (size_t k = voltas_.size(); k--;) {
        if (voltas_[k].dono != d) continue;
        const Volta v = voltas_[k];
        voltas_.erase(voltas_.begin() + (long)k);
        devolver(v);
        if (v.n == 0x5B) anotar_entrada(v.regs[16], R()[8]);
        return true;
    }
    falta("EE: a volta de uma função do jogo que nenhuma chamada abriu");
    return false;
}
void Ps2::devolver(const Volta& v) {
    std::memcpy(R(), v.regs, 4 * 8), std::memcpy(R() + 16, v.regs + 16, 4 * (ee::C0 - 16));   // v0 e v1 são da função; o COP0 é um só
    std::memcpy(R() + ee::FPR, v.regs + ee::FPR, 4 * (ee::ATRASO - ee::FPR));
    ee.ctx.pc = v.pc;
}
void Ps2::anotar_entrada(uint32_t n, uint32_t f) {
    if (!calado && entradas_++ < 24) anotar("PS2: GetEntryAddress (5B) de %x: %08x", n, f);
}
void Ps2::trocar_chamada(uint32_t n, uint32_t f) {
    const uint32_t onde = (kTabela + 4 * n) & 0x7FFFFFFF;   // o kernel não confere o número: as bibliotecas escrevem fora da tabela de propósito
    const bool dentro = n < 256;
    if (n == 0x12C) {   // um libcdvd põe assim o tratador do relógio 3
        por_tratador(trat_intc_[12], f, 0, 0, false), i_mask_ |= 1u << 12;
    } else if (dentro) {
        if (!f || f == trecho(n)) sys_jogo_.erase(n), f = trecho(n);
        else sys_jogo_[n] = f;
        w32(onde, f);
    } else if (onde < 0x80000 && !(onde >= 0x1000 && onde < 0x1028) && !(onde >= kDeci2 && onde < kDeci2 + 12 * kNumDeci2) && !(onde >= kTrechos && onde < kTlb + 16 * kNumTlb)) {
        w32(onde, f);
    }
    if (!calado && trocas_++ < 24) {
        if (dentro) anotar("PS2: o jogo trocou a chamada do sistema %x por %08x", n, f);
        else anotar("PS2: o jogo escreveu %08x na memória do kernel, em %08x (SetSyscall %x)", f, 0x80000000u | onde, n);
    }
}
// FindAddress: a primeira palavra igual a `valor` de `de` até `ate` (comparados com sinal, sem incluir o fim); 0 = não há.
uint32_t Ps2::achar_palavra(uint32_t de, uint32_t ate, uint32_t valor) {
    uint32_t n = 0, a = de & ~3u;
    for (; (int32_t)a < (int32_t)ate && n < kRam / 4; a += 4, n++)
        if (r32(a) == valor) break;
    ee.ctx.ciclos += 4 * std::min(n, 0x80000u);
    return (int32_t)a < (int32_t)ate && n < kRam / 4 ? a : 0;
}

// ---------------------------------------------------------------- threads
void Ps2::guardar() { std::memcpy(atual_->regs, R(), sizeof atual_->regs), atual_->pc = ee.ctx.pc; }
void Ps2::acordar(Th& t, uint32_t r) {
    t.esp = t.esp_id = 0;
    t.regs[8] = r, t.regs[9] = (uint32_t)((int32_t)r >> 31);
    if (t.estado & Suspensa) t.estado = Suspensa;
    else pronta(t);
}
void Ps2::comecar(Th& t, uint32_t arg) {
    zerar(t);
    std::memset(t.regs, 0, sizeof t.regs);
    t.pc = t.entrada;
    t.regs[4 * 4] = arg, t.regs[4 * 28] = t.gp, t.regs[4 * 31] = kFimThread;
    t.regs[4 * 29] = t.regs[4 * 30] = t.pilha + t.tam - 0x2A0;
    t.regs[ee::FCR31] = 0x01000001;
    pronta(t);
}
std::string Ps2::situacao() const {
    std::string s = "EE:";
    int n = 0;
    for (const auto& [id, t] : ths_) {
        if (n++ == 12) { s += " ..."; break; }
        const uint32_t* r = &t == atual_ ? ee.ctx.regs : t.regs;
        char b[96];
        std::snprintf(b, sizeof b, " %d(prio %d) %s", id, t.prio, t.estado == Roda ? "roda" : t.estado == Pronta ? "pronta" : t.estado == Parada ? "parada" : t.estado & Suspensa ? "suspensa" : t.esp == 2 ? "semáforo " : "dormindo");
        s += b;
        if (t.estado == Parada) { s += ";"; continue; }
        if (t.estado & Espera && t.esp == 2) s += std::to_string(t.esp_id);
        std::snprintf(b, sizeof b, " em %08x (de %08x);", &t == atual_ ? ee.ctx.pc : t.pc, r[4 * 31]);
        s += b;
    }
    char b[96];
    std::snprintf(b, sizeof b, " INTC pendentes %x ligadas %x, DMA %x, SMFLG %x, IOP versão %d", i_stat_, i_mask_, d_stat_, sif_reg_[3], iop_versao_);
    s += b;
    std::snprintf(b, sizeof b, "; último registrador lido %08x = %08x", esp_end_, esp_valor_);
    return s + b;
}
// O laço em que o EE está, para achar pelo log o que o jogo espera: o código em volta e os registradores.
std::string Ps2::onde_gira() const {
    const Th* t = atual_;
    if (!t) return {};
    const auto le = [&](uint32_t a) { uint32_t v = 0; if ((a & 0x1FFFFFFC) + 4 <= kRam) std::memcpy(&v, ram_ + (a & (kRam - 4)), 4); return v; };
    char b[48];
    std::string s;
    const auto codigo = [&](const char* nome, uint32_t a) {
        std::snprintf(b, sizeof b, "%s %08x:", nome, a & ~3u), s += b;
        for (uint32_t k = 0; k < 20; k++) std::snprintf(b, sizeof b, " %08x", le(a - 32 + 4 * k)), s += b;
        s += '\n';
    };
    const uint32_t* r = ee.ctx.regs;
    codigo("código em volta de", ee.ctx.pc);
    if ((r[4 * 31] ^ ee.ctx.pc) > 32) codigo("código de quem chamou,", r[4 * 31]);
    static const char* const nomes[32] = {"", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7", "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "s8", "ra"};
    s += "registradores:";
    for (int k = 1; k < 32; k++) std::snprintf(b, sizeof b, " %s %x", nomes[k], r[4 * k]), s += b;
    return s;
}
void Ps2::escolher() {
    if (em_irq_) return;
    if (atual_ && atual_->estado == Roda && sem_troca_) return;
    Th* m = nullptr;
    for (auto& [k, t] : ths_)
        if (t.estado == Pronta && (!m || t.prio < m->prio || (t.prio == m->prio && t.ordem < m->ordem))) m = &t;
    if (atual_ && atual_->estado == Roda) {
        if (!m || m->prio >= atual_->prio) return;
        guardar();
        atual_->estado = Pronta, atual_->ordem = --frente_;
    } else if (atual_) {
        guardar();
    }
    atual_ = m, se_suspendeu_ = false;
    if (!m) return;
    m->estado = Roda;
    // O COP0 é um só para todas.
    std::memcpy(R(), m->regs, 4 * ee::C0);
    std::memcpy(R() + ee::FPR, m->regs + ee::FPR, 4 * (ee::ATRASO - ee::FPR));
    ee.ctx.pc = m->pc;
}
void Ps2::comecar_programa(uint32_t entrada, uint32_t gp, const std::vector<std::string>& args) {
    ths_.clear(), semas_.clear(), alarmes_.clear(), voltas_.clear();
    for (uint32_t k = 0; k < 12 * kNumDeci2; k += 4) w32(kDeci2 + k, 0);   // o programa novo recebe os canais livres
    for (auto& t : trat_intc_) t.clear();
    for (auto& t : trat_dma_) t.clear();
    ids_ = 1, atual_ = nullptr, i_mask_ = 0, d_stat_ &= 0xFFFF;
    Th& t = ths_[ids_] = Th{ids_};
    ids_++;
    t.entrada = entrada, t.gp = gp, t.pilha = kRam - 0x20000, t.tam = 0x20000, t.prio_ini = 0;   // há jogo que gira a fila de prioridade 0 contando com isto
    comecar(t, 0);
    // Os argumentos ficam guardados para o SetupThread, que os entrega ao crt0.
    args_ee_ = args;
    escolher();
}
bool Ps2::irq_aberta() {
    if (em_irq_) return false;
    if (!atual_) return true;
    const uint32_t s = R()[ee::C0 + ee::C0Status];
    return (s & (ee::kStIE | ee::kStEIE)) == (ee::kStIE | ee::kStEIE) && !(s & (ee::kStEXL | ee::kStERL)) && !R()[ee::ATRASO];
}
// Um tratador de interrupção ou um alarme, do começo ao fim, com o resto do console parado, que é como sempre foi (a D-679 mede: o maior de todos
// os testes leva 332 ciclos). Passando de kFolga, o resto do console anda com ele: o que ele espera (o fim de uma DMA, o sinalizador de um
// relógio, o IOP) acontece, mas nenhum outro tratador nem alarme entra. Se nem assim voltar, é interrompido e o programa segue (D-680).
uint32_t Ps2::chamar(int tipo, uint32_t n, uint32_t f, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t gp) {
    static thread_local uint32_t guarda[8][ee::ATRASO_ALVO + 1];
    cortou_ = false;
    if (em_irq_ >= 8) return 0;
    uint32_t* g = guarda[em_irq_];
    std::memcpy(g, R(), sizeof guarda[0]);
    const uint32_t pc = ee.ctx.pc;
    const bool visto = sys_ret_;
    sys_ret_ = false;
    R()[ee::ATRASO] = R()[ee::ATRASO_ALVO] = 0;   // o alarme pode chegar entre um desvio e a instrução de atraso dele
    R()[4 * 4] = a0, R()[4 * 4 + 1] = (uint32_t)((int32_t)a0 >> 31), R()[4 * 5] = a1, R()[4 * 5 + 1] = 0, R()[4 * 6] = a2, R()[4 * 6 + 1] = 0;
    R()[4 * 28] = gp, R()[4 * 29] = kPilhaKernel - 0x2000 * (uint32_t)em_irq_, R()[4 * 29 + 1] = 0, R()[4 * 31] = kFimTrat, R()[4 * 31 + 1] = 0;
    ee.ctx.pc = f;
    em_irq_++;
    lidas_.clear(), lidas_certas_ = false;
    const Preso q{tipo, n, f, tipo == 2 ? a2 : a1, gp};
    const uint64_t t0 = agora(), limite = calado ? kLimiteCalado : kLimiteTrat;
    const auto anda = [&] { return !sys_ret_ && !acabou_ && !diferenca(); };
    if (!contas_.empty() && contas_.count(q.chave())) ler_passo_a_passo();
    while (anda() && agora() - t0 < kFolga) correr(1000);
    solto_ = true;
    while (anda() && agora() - t0 < limite) {
        if (!calado && !avisou_solto_) avisou_solto_ = true, anotar("PS2: %s em %08x já roda há %llu ciclos; o resto do console continua andando", nome_de(q).c_str(), f, (unsigned long long)(agora() - t0));
        acontecer();
        fatia(agora() + kFolga);
    }
    solto_ = false;
    if (anda()) {
        if (calado) acabar(Fim::Parou, "EE: tratador sem fim");   // a partida refeita só quer as leituras
        else cortou_ = interromper(q, agora() - t0);
    }
    if (!cortou_) maior_trat_ = std::max(maior_trat_, agora() - t0);
    esquecer_voltas(-em_irq_);
    em_irq_--;
    const uint32_t v = cortou_ ? 0 : R()[8];
    const uint32_t conta = R()[ee::C0 + ee::C0Count];
    std::memcpy(R(), g, sizeof guarda[0]);
    R()[ee::C0 + ee::C0Count] = conta;
    ee.ctx.pc = pc, sys_ret_ = visto;
    return v;
}
std::string Ps2::nome_de(const Preso& q) const {
    static const char* const intc[16] = {"GS", "SBUS", "começo do apagamento vertical", "fim do apagamento vertical", "VIF0", "VIF1", "VU0", "VU1", "IPU", "relógio 0", "relógio 1", "relógio 2", "relógio 3", "SFIFO", "VU0, tempo esgotado", "15"};
    static const char* const dmac[16] = {"VIF0", "VIF1", "GIF", "IPU, saída", "IPU, entrada", "SIF0", "SIF1", "SIF2", "SPR, saída", "SPR, entrada", "10", "11", "12", "MEIS", "MFIFO", "BEIS"};
    char b[96];
    if (q.tipo == 2) std::snprintf(b, sizeof b, "o tratador de alarme %u", q.n);
    else if (q.tipo == 3) std::snprintf(b, sizeof b, "a função do jogo para a chamada %x", q.n);
    else std::snprintf(b, sizeof b, "o tratador de %s %u, %s", q.tipo ? "DMAC" : "INTC", q.n, (q.tipo ? dmac : intc)[q.n & 15]);
    return b;
}
// Na terceira vez que o mesmo não volta, ele sai da lista; sem mais ninguém nela, a causa é desligada, como o jogo faria.
void Ps2::tirar(const Preso& q) {
    const auto dele = [&](const auto& t) { return t.f == q.f; };
    bool desligou = false;
    if (q.tipo == 0) {
        if (std::erase_if(trat_intc_[q.n & 15], dele), trat_intc_[q.n & 15].empty()) i_mask_ &= ~(1u << (q.n & 15)), desligou = true;
    } else if (q.tipo == 1) {
        if (std::erase_if(trat_dma_[q.n & 15], dele), trat_dma_[q.n & 15].empty()) d_stat_ &= ~(0x10000u << (q.n & 15)), desligou = true;
    } else if (q.tipo == 2) {
        std::erase_if(alarmes_, dele), alarmes_mudos_.insert(q.f);
    } else {
        sys_jogo_.erase(q.n), w32(kTabela + 4 * q.n, trecho(q.n));
    }
    anotar("PS2: %s em %08x %s", nome_de(q).c_str(), q.f, q.tipo == 2 ? "não toca mais" : q.tipo == 3 ? "foi tirada: a chamada voltou ao kernel do RH-Emu" : desligou ? "saiu da lista, e a causa foi desligada" : "saiu da lista");
}
// O mesmo para a função que o jogo pôs numa chamada do sistema (D-681). Ela roda com o console andando, então só se conta o tempo seguido que a
// thread passa dentro dela sem chamar o sistema; com a pilha acima da de quando foi chamada, o jogo já saiu dela sem voltar.
void Ps2::vigiar_volta(int de, uint64_t ciclos) {
    if (em_irq_ || !atual_ || atual_->id != de) return;
    const auto topo = [&] { for (size_t k = voltas_.size(); k--;) if (voltas_[k].dono == de) return (long)k; return -1L; };
    const long k = topo();
    if (k < 0 || (R()[4 * 29] & 0x1FFFFFFF) > (voltas_[(size_t)k].sp & 0x1FFFFFFF)) return;
    Volta& v = voltas_[(size_t)k];
    if ((v.gasto += ciclos) < kLimiteTrat) return;
    const Preso q{3, v.n, v.f, v.regs[16], v.regs[4 * 28]};
    const uint64_t gasto = std::exchange(v.gasto, 0);
    if (!interromper(q, gasto)) return;
    const Volta volta = voltas_[(size_t)k];
    voltas_.erase(voltas_.begin() + k);
    devolver(volta), R()[ee::ATRASO] = R()[ee::ATRASO_ALVO] = 0, ret(0);
}
void Ps2::atender_irq() {
    for (int volta = 0; volta < 16 && irq_aberta() && !acabou_; volta++) {
        const uint32_t i = i_stat_ & i_mask_, d = d_stat_ & d_stat_ >> 16 & 0x3FF;
        if (!i && !d) return;
        std::vector<Trat> l;
        uint32_t causa;
        if (i) {
            causa = (uint32_t)__builtin_ctz(i);
            i_stat_ &= ~(1u << causa);
            l = trat_intc_[causa];
        } else {
            causa = (uint32_t)__builtin_ctz(d);
            d_stat_ &= ~(1u << causa);
            l = trat_dma_[causa];
        }
        for (const Trat& t : l) {
            if ((int32_t)chamar(i ? 0 : 1, causa, t.f, causa, t.arg, 0, t.gp) < 0) break;   // negativo: os próximos não rodam
            if (cortou_) return;   // o programa anda antes do próximo
        }
    }
}
int Ps2::por_tratador(std::vector<Trat>& l, uint32_t f, int antes, uint32_t arg, bool dois) {
    const Trat t{hids_++, f, arg, R()[4 * 28], dois};
    auto i = l.end();
    if (antes == 0) i = l.begin();
    else if (antes > 0) {
        i = std::find_if(l.begin(), l.end(), [&](const Trat& x) { return x.id == antes; });
        if (i == l.end()) return -1;
    }
    l.insert(i, t);
    return t.id;
}

// ---------------------------------------------------------------- SIF
void Ps2::sif_dma(uint32_t lista, uint32_t n) {
    for (uint32_t k = 0; k < n && k < 64; k++) {
        const uint32_t e = lista + 16 * k, de = r32(e), para = r32(e + 4) & (kIopRam - 1), attr = r32(e + 12);
        uint32_t tam = (r32(e + 8) + 15) & ~15u;
        if (!tam) continue;
        // O pedido de reinício pode vir antes de a biblioteca perguntar o endereço dos comandos: aí o destino é zero.
        const bool cmd = para == (sif_reg_[1] & (kIopRam - 1)) && ((attr & 4) || r32(de + 8) >> 31);
        if (cmd || (!para && (r32(de) & 0xFF) >= 24 && r32(de + 8) == 0x80000003)) {
            uint8_t c[128] = {};
            for (uint32_t o = 0; o < 112; o++) c[o] = *p(de + o);
            iop.comando_do_ee(c);
            continue;
        }
        const bool spr = (de & 0x70000000) == 0x70000000;
        tam = std::min({tam, kIopRam - para, spr ? 0x4000 - (de & 0x3FFF) : kRam - (de & (kRam - 1))});
        std::memcpy(iop.ram() + para, p(de), tam);
        iop.escrita_externa(para, tam);
    }
}
void Ps2::entregar_comandos() {
    // Um pacote de cada vez: o próximo só vai quando o EE já leu o anterior (o tamanho volta a zero).
    if (comandos_.empty() || !iop.ee_comandos || (d_stat_ >> 5 & 1) || (em_irq_ ? !solto_ : !irq_aberta())) return;
    const uint32_t b = iop.ee_comandos & 0x1FFFFFFF;
    if (r32(b) & 0xFF) { if (em_irq_ || ++sif_espera_ < 4000) return; }
    sif_espera_ = 0;
    Pacote& c = comandos_.front();
    if (const uint32_t n = std::min((uint32_t)c.dados.size(), kRam - (c.para & (kRam - 1)))) std::memcpy(p(c.para), c.dados.data(), n), mudou(c.para, n);
    std::memcpy(p(b), c.k.data(), 112);
    mudou(b, 112);
    comandos_.pop_front();
    d_stat_ |= 1u << 5;
}

// O console de depuração, por onde sai o scePrintf dos jogos. No kernel quem envia é o tratador; aqui o texto sai na hora e o pacote
// volta desocupado: sem isso a biblioteca espera para sempre, antes mesmo de ligar o SIF (D-566).
// Pacote do jogo (o segundo argumento de sceDeci2Open): +4 quanto falta enviar, +12 ocupado, +16 os dados (12 bytes de cabeçalho e o texto).
uint32_t Ps2::deci2(uint32_t f, uint32_t q) {
    const auto canal = [&]() -> uint32_t {
        const uint32_t id = r32(q);
        return id && id <= kNumDeci2 && r32(kDeci2 + 12 * (id - 1)) ? r32(kDeci2 + 12 * (id - 1) + 8) : 0;
    };
    switch (f) {
        case 1:
            for (uint32_t k = 0; k < kNumDeci2; k++) {
                const uint32_t c = kDeci2 + 12 * k;
                if (r32(c)) continue;
                w32(c, 1), w32(c + 4, r32(q)), w32(c + 8, r32(q + 4));
                return k + 1;
            }
            return (uint32_t)-4;    // não cabe mais nenhum
        case 2:
            if (const uint32_t id = r32(q); id && id <= kNumDeci2) w32(kDeci2 + 12 * (id - 1), 0);
            return 1;
        case 3: {
            const uint32_t b = canal();
            if (!b) return (uint32_t)-2;
            const uint32_t d = r32(b + 16), falta_ = r32(b + 4), n = falta_ >= 12 && falta_ < 0x10000 ? falta_ : d ? r32(d) & 0xFFFF : 0;
            if (n > 12 && d && texto) {
                std::string s;
                for (uint32_t k = 12; k < std::min(n, 1036u) && *p(d + k); k++) s += (char)*p(d + k);
                texto(s);
            }
            w32(b + 4, d ? 0 : kErro), w32(b + 12, 0), mudou(b + 4, 12);
            return 1;
        }
        case 4:
            if (const uint32_t b = canal()) w32(b + 12, 0), mudou(b + 12, 4);
            return 1;
        case 0x10:
            if (texto) texto(str(r32(q)));
            return 1;
        default: return 1;
    }
}

// ---------------------------------------------------------------- a TLB (D-676)
// O mapa do EE é fixo: aqui só se guarda o que o jogo escreve, para as respostas serem as do console (um índice de 0 a 47, ou -1).
uint32_t Ps2::tlb(uint32_t n, const uint32_t* a) {
    const auto e = [](uint32_t i) { return kTlb + 16 * i; };
    const auto por = [&](uint32_t i, uint32_t m, uint32_t h, uint32_t l0, uint32_t l1) { return w32(e(i), m), w32(e(i) + 4, h), w32(e(i) + 8, l0), w32(e(i) + 12, l1), i; };
    const auto achar = [&](uint32_t h) {
        for (uint32_t i = 0; i < kNumTlb; i++)
            if (const uint32_t fora = r32(e(i)) | 0x1FFF; (r32(e(i) + 8) | r32(e(i) + 12)) && !((r32(e(i) + 4) ^ h) & ~fora)) return i;
        return kErro;
    };
    const auto livre = [&] {
        for (uint32_t i = kNumTlb; i--;) if (!(r32(e(i) + 8) | r32(e(i) + 12))) return i;
        return kNumTlb - 1;
    };
    const auto dar = [&](uint32_t onde, uint32_t v) { if (onde) w32(onde, v); };
    switch (n) {
        case 0x55: {   // PutTLBEntry(máscara, EntryHi, EntryLo0, EntryLo1)
            if (const uint32_t t = a[1] >> 24; t != 0x40 && t != 0x30 && t != 0x20 && t) return kErro;
            const uint32_t i = achar(a[1]);
            return por(i == kErro ? livre() : i, a[0], a[1], a[2], a[3]);
        }
        case 0x56: return a[0] < kNumTlb ? por(a[0], a[1], a[2], a[3], a[4]) : kErro;
        case 0x57:
            if (a[0] >= kNumTlb) return kErro;
            for (uint32_t k = 0; k < 4; k++) dar(a[1 + k], r32(e(a[0]) + 4 * k));
            return a[0];
        case 0x58: {
            const uint32_t i = achar(a[0]);
            if (i != kErro) dar(a[1], r32(e(i))), dar(a[2], r32(e(i) + 8)), dar(a[3], r32(e(i) + 12));
            return i;
        }
        default: {     // ExpandScratchPad(página)
            if ((a[0] & 0xFFF) || (a[0] && a[0] < 0x100000)) return kErro;
            if (!a[0]) return 0;
            const uint32_t i = achar(0x70004000);
            return por(i == kErro ? livre() : i, 0, 0x70004000, (a[0] + 0x1000) >> 6 | 0x1F, a[0] >> 6 | 0x1F);
        }
    }
}

// ---------------------------------------------------------------- ResetEE (D-682)
// Os bits são os do ps2tek; o INTC reinicia sempre. Os três canais do SIF ficam: são do IOP, e a DMA das bibliotecas também os poupa.
void Ps2::reset_ee(uint32_t bits) {
    juntar();
    if (bits & 1) {
        for (const int k : {0, 1, 2, 3, 4, 8, 9}) can_[k] = {};
        d_ctrl_ = 1, d_pcr_ = d_sqwc_ = d_rbsr_ = d_rbor_ = d_stadr_ = 0, d_stat_ &= 0x00E000E0;
        gasto_vu_ = 0;
    }
    vu0_macro(28u << 11, (bits & 2 ? 0x200 : 0) | (bits & 16 ? 2 : 0));   // como pelo FBRST
    for (int k = 0; k < 2; k++) if (bits & (k ? 4u : 32u)) vif_[k] = {}, vif_[k].n = k, vif_volta_ &= ~(1u << k), olho_certo_ = false;
    if (bits & 8) {
        for (int k = 1; k < 4; k++) gs.soltar(k);
        gif_ctrl_ = gif_mode_ = m3p_ = 0;
    }
    if (bits & 64) ipu_.reiniciar();
    i_stat_ = i_mask_ = 0;
}

// ---------------------------------------------------------------- chamadas do sistema
void Ps2::syscall() {
    if (sys_cod_ == 5 && isca_) { sys_ = false, isca_chamada(); return; }
    if (sys_cod_ && sys_cod_ != kSysOriginal) return atender_syscall();
    ChamadaSys s;
    s.n = (int32_t)R()[4 * 3], s.pc = ee.ctx.pc - 4, s.ra = R()[4 * 31], s.quadro = quadros_;
    for (int k = 0; k < 4; k++) s.a[k] = R()[4 * (4 + k)];
    const int de = atual_ ? atual_->id : 0;
    atender_syscall();
    if (const uint32_t f = vai_ao_jogo((uint32_t)std::abs(s.n)); f && ee.ctx.pc == f) s.do_jogo = true, s.ret = f;
    else if (!atual_ || atual_->id == de) s.ret = R()[8];
    else if (const Th* t = th((uint32_t)de)) s.ret = t->regs[8];
    anotar_syscall(s);
}
void Ps2::atender_syscall() {
    sys_ = false;
    if (sys_cod_ == 2) { sys_ret_ = true; return; }
    int32_t n = (int32_t)R()[4 * 3];
    if (sys_cod_ == 1) n = 35;
    if (sys_cod_ == kSysVolta && (ee.ctx.pc & 0x1FFFFFFF) == kVoltaJogo + 4) {
        if (voltar_ao_jogo()) return;
        if (em_irq_) { sys_ret_ = true; return; }
        n = 35;
    }
    const bool i_ = n < 0;
    if (i_) n = -n;
    const auto A = [&](int k) { return R()[4 * (4 + k)]; };
    ee.ctx.ciclos += 60;
    if (n != 48 && n != 49 && n != 55) se_suspendeu_ = false;
    if (!voltas_.empty()) for (size_t k = voltas_.size(); k--;) if (voltas_[k].dono == dono()) { voltas_[k].gasto = 0; break; }
    if (const uint32_t f = vai_ao_jogo((uint32_t)n)) return levar_ao_jogo((uint32_t)n, f);
    const uint32_t de = ee.ctx.pc - 4, ra = R()[4 * 31];
    switch (n) {
        case 0: case 1:
            if (!calado && resets_++ < 24) {
                const uint32_t t = de & 0x1FFFFFFF;
                std::string onde;
                if (t >= kTrechos && t < kTrechos + 0x1000) onde = "; o jogo chamou o nosso trecho da chamada " + std::to_string((t - kTrechos) / 16) + ", que pegou na tabela";
                anotar("PS2: chamada %d (%sa0 %x) de %08x, volta para %08x%s", n, n ? "ResetEE " : "", A(0), de, ra, onde.c_str());
            }
            if (n) reset_ee(A(0));
            ret(0);
            break;
        case 2: gs.crt(A(0), A(1) & 255, A(2)); break;
        case 4: case 5: saida_ = (int)A(0), acabar(Fim::Saiu, "o jogo pediu para sair (código " + std::to_string(saida_) + ")"); break;
        case 6: case 7: {   // LoadExecPS2, ExecPS2
            std::vector<std::string> a;
            const uint32_t nome = A(0), gp = A(1), argc = n == 6 ? A(1) : A(2), argv = n == 6 ? A(2) : A(3);
            for (uint32_t k = 0; k < std::min(argc, 16u); k++) a.push_back(str(r32(argv + 4 * k)));
            if (n == 7) { comecar_programa(nome, gp, a); return; }
            const std::string s = str(nome);
            if (!executar(s, a)) acabar(Fim::Parou, "LoadExecPS2: o programa " + s + " não abriu");
            return;
        }
        case 16: case 18: {
            const uint32_t c = A(0) & 15;
            auto& l = n == 16 ? trat_intc_[c] : trat_dma_[c];
            ret((uint32_t)por_tratador(l, A(1), (int)A(2), A(3), true));
            break;
        }
        case 17: case 19: {
            auto& l = n == 17 ? trat_intc_[A(0) & 15] : trat_dma_[A(0) & 15];
            const auto j = std::find_if(l.begin(), l.end(), [&](const Trat& t) { return t.id == (int)A(1); });
            if (j == l.end()) { ret(kErro); break; }
            l.erase(j);
            ret((uint32_t)l.size());
            break;
        }
        case 20: case 26: { const uint32_t b = 1u << (A(0) & 15); ret(!(i_mask_ & b)), i_mask_ |= b; break; }
        case 21: case 27: { const uint32_t b = 1u << (A(0) & 15); ret(!!(i_mask_ & b)), i_mask_ &= ~b; break; }
        case 22: case 28: { const uint32_t b = 0x10000u << (A(0) & 15); ret(!(d_stat_ & b)), d_stat_ |= b; break; }
        case 23: case 29: { const uint32_t b = 0x10000u << (A(0) & 15); ret(!!(d_stat_ & b)), d_stat_ &= ~b; break; }
        case 24: case 30: case 252: case 253:   // SetAlarm: em linhas da tela
            alarmes_.push_back({aids_, agora() + (uint64_t)(A(0) & 0xFFFF) * 18743, A(1), A(2), A(0) & 0xFFFF, R()[4 * 28]});
            ret((uint32_t)aids_++);
            break;
        case 25: case 31: case 254: case 255: {
            const auto j = std::find_if(alarmes_.begin(), alarmes_.end(), [&](const Alarme& a) { return a.id == (int)A(0); });
            if (j == alarmes_.end()) { ret(kErro); break; }
            alarmes_.erase(j), ret(0);
            break;
        }
        case 32: {
            const uint32_t q = A(0);
            const int id = ids_++;
            Th& t = ths_[id] = Th{id};
            t.entrada = r32(q + 4), t.pilha = r32(q + 8), t.tam = r32(q + 12), t.gp = r32(q + 16), t.prio_ini = t.prio = (int)r32(q + 20), t.attr = r32(q + 28), t.option = r32(q + 32);
            if (t.prio_ini < 0 || t.prio_ini > 127) { ths_.erase(id), ret(kErro); break; }
            ret((uint32_t)id);
            break;
        }
        case 33: {
            Th* t = th(A(0));
            if (!t || t == atual_ || t->estado != Parada) { ret(kErro); break; }
            const uint32_t id = A(0);
            ths_.erase((int)id), ret(id);
            break;
        }
        case 34: {
            Th* t = th(A(0));
            if (!t || t == atual_ || t->estado != Parada) { ret(kErro); break; }
            const uint32_t id = A(0);
            comecar(*t, A(1)), ret(id);
            break;
        }
        case 35: case 36: {
            if (!atual_) break;
            Th& t = *atual_;
            zerar(t);
            atual_ = nullptr;
            if (n == 36) ths_.erase(t.id);
            break;
        }
        case 37: case 38: {
            Th* t = th(A(0));
            if (!t || t == atual_ || t->estado == Parada) { ret(kErro); break; }
            const uint32_t id = A(0);
            zerar(*t), ret(id);
            break;
        }
        case 39: sem_troca_ = true, ret(0); break;
        case 40: sem_troca_ = false, ret(0); break;
        case 41: case 42: {
            Th* t = A(0) ? th(A(0)) : atual_;
            if (!t || A(1) > 127 || t->estado == Parada) { ret(kErro); break; }
            const uint32_t velha = (uint32_t)t->prio;
            t->prio = (int)A(1);
            if (t->estado == Pronta) t->ordem = ordem_++;
            ret(velha);
            break;
        }
        case 43: case 44: {
            const int q = (int)A(0);
            ret((uint32_t)q);
            if (atual_ && atual_->prio == q && atual_->estado == Roda && !em_irq_) {
                guardar(), pronta(*atual_);
                atual_ = nullptr;
                break;
            }
            Th* m = nullptr;
            for (auto& [k, t] : ths_) if (t.estado == Pronta && t.prio == q && (!m || t.ordem < m->ordem)) m = &t;
            if (m) m->ordem = ordem_++;
            break;
        }
        case 45: case 46: {
            Th* t = th(A(0));
            if (!t || !(t->estado & Espera)) { ret(kErro); break; }
            ret(A(0)), acordar(*t, kErro);
            break;
        }
        case 47: ret(atual_ ? (uint32_t)atual_->id : 0); break;
        case 48: case 49: {
            Th* t = A(0) ? th(A(0)) : atual_;
            if (!t) { ret(kErro); break; }
            const uint32_t q = A(1), st = t == atual_ && se_suspendeu_ ? (uint32_t)Suspensa : (uint32_t)t->estado;
            if (q) {
                const uint32_t v[12] = {st, t->entrada, t->pilha, t->tam, t->gp, (uint32_t)t->prio_ini, (uint32_t)t->prio, t->attr, t->option, (uint32_t)t->esp, (uint32_t)t->esp_id, (uint32_t)t->acordadas};
                for (uint32_t k = 0; k < 12; k++) w32(q + 4 * k, v[k]);
            }
            ret(st);
            break;
        }
        case 50:
            if (!atual_) break;
            ret((uint32_t)atual_->id);
            if (atual_->acordadas > 0) atual_->acordadas--;
            else atual_->estado = Espera, atual_->esp = 1, atual_->ordem = ordem_++;
            break;
        case 51: case 52: {
            Th* t = th(A(0));
            if (!t || t == atual_ || t->estado == Parada) { ret(kErro); break; }
            ret(A(0));
            if (t->esp == 1) acordar(*t, (uint32_t)t->id);
            else t->acordadas++;
            break;
        }
        case 53: case 54: {
            Th* t = A(0) ? th(A(0)) : atual_;
            if (!t) { ret(kErro); break; }
            ret((uint32_t)t->acordadas), t->acordadas = 0;
            break;
        }
        case 55: case 56: {
            Th* t = th(A(0));
            if (!t || t->estado == Parada || (t->estado & Suspensa)) { ret(kErro); break; }
            ret(A(0));
            if (t == atual_) { se_suspendeu_ = true; break; }   // continua rodando até a próxima troca
            t->estado = t->estado == Espera ? Espera | Suspensa : Suspensa;
            break;
        }
        case 57: case 58: {
            Th* t = th(A(0));
            if (!t || t == atual_ || !(t->estado & Suspensa)) { ret(kErro); break; }
            ret(A(0));
            if (t->estado == Suspensa) pronta(*t);
            else t->estado = Espera;
            break;
        }
        case 60: {   // SetupThread(gp, pilha, tamanho, argumentos, raiz)
            if (!atual_) break;
            Th& t = *atual_;
            t.gp = A(0), t.tam = A(2);
            t.pilha = A(1) == ~0u ? kRam - 0x1000 - t.tam : A(1);   // o kernel guarda os últimos 4 KB
            const uint32_t a = A(3);
            if (a) {
                uint32_t txt = a + 4 + 16 * 4;
                w32(a, (uint32_t)std::min<size_t>(args_ee_.size(), 16));
                for (size_t k = 0; k < args_ee_.size() && k < 16; k++) {
                    w32(a + 4 + 4 * (uint32_t)k, txt);
                    for (const char c : args_ee_[k]) *p(txt++) = (uint8_t)c;
                    *p(txt++) = 0;
                }
                mudou(a, 512);
            }
            ret((t.pilha + t.tam - 0x2A0) & ~15u);
            break;
        }
        case 61: fim_heap_ = A(1) == ~0u ? (atual_ ? atual_->pilha : kRam) : A(0) + A(1), ret(fim_heap_); break;
        case 62: ret(fim_heap_); break;
        case 64: {
            const uint32_t q = A(0);
            Sema s{(int)r32(q + 8), (int)r32(q + 4), (int)r32(q + 8), r32(q + 16), r32(q + 20)};
            if (s.ini < 0) { ret(kErro); break; }
            semas_[sids_] = s, ret((uint32_t)sids_++);
            break;
        }
        case 65: case 73: {
            const auto j = semas_.find((int)A(0));
            if (j == semas_.end()) { ret(kErro); break; }
            ret(A(0));
            semas_.erase(j);
            for (auto& [k, t] : ths_) if (t.esp == 2 && t.esp_id == (int)A(0)) acordar(t, kErro);
            break;
        }
        case 66: case 67: {
            const auto j = semas_.find((int)A(0));
            if (j == semas_.end()) { ret(kErro); break; }
            Th* m = nullptr;
            for (auto& [k, t] : ths_) if (t.esp == 2 && t.esp_id == (int)A(0) && (!m || t.ordem < m->ordem)) m = &t;
            ret(A(0));
            if (m) acordar(*m, A(0));
            else j->second.conta++;
            break;
        }
        case 68: case 69: case 70: {
            const auto j = semas_.find((int)A(0));
            if (j == semas_.end()) { ret(kErro); break; }
            if (j->second.conta > 0) j->second.conta--, ret(A(0));
            else if (n != 68 || !atual_) ret(kErro);
            else ret(A(0)), atual_->estado = Espera, atual_->esp = 2, atual_->esp_id = (int)A(0), atual_->ordem = ordem_++;
            break;
        }
        case 71: case 72: {
            const auto j = semas_.find((int)A(0));
            if (j == semas_.end()) { ret(kErro); break; }
            uint32_t esperam = 0;
            for (auto& [k, t] : ths_) esperam += t.esp == 2 && t.esp_id == (int)A(0);
            const uint32_t q = A(1), v[6] = {(uint32_t)j->second.conta, (uint32_t)j->second.max, (uint32_t)j->second.ini, esperam, j->second.attr, j->second.option};
            for (uint32_t k = 0; k < 6; k++) w32(q + 4 * k, v[k]);
            ret(A(0));
            break;
        }
        case 74: osd_[0] = r32(A(0)); break;
        case 75: w32(A(0), osd_[0]); break;
        case 110: case 111: for (uint32_t k = 0; n == 111 && k < A(1) && k < 64; k++) *p(A(0) + k) = 0; mudou(A(0), 64); break;
        case 76: for (int k = 0; k < 3; k++) if (A(k)) w32(A(k), 0); break;
        case 77: ret(0); break;
        case 78: case 79: break;
        case 85: case 86: case 87: case 88: case 89: { const uint32_t a[5] = {A(0), A(1), A(2), A(3), A(4)}; ret(tlb((uint32_t)n, a)); break; }
        case 130: ret(0); break;   // _InitTLB: o mapa é fixo
        case 90:
            if (!calado && copias_++ < 24) anotar("PS2: Copy (5A) para %08x, de %08x, %x bytes", A(0), A(1), A(2));
            if (isca_ && (A(0) & 0x1FFFFFFF) < 0x79000 && (A(0) & 0x1FFFFFFF) + A(2) > 0x78000) {   // a página reservada não se escreve (D-632)
                for (uint32_t k = 0; k + 4 <= A(2) && k < 0x10000; k += 4)
                    if (const uint32_t e = (A(0) + k) & 0x1FFFFFFF; e >= 0x78000 && e < 0x79000) isca_escrita(e, r32(A(1) + k), 32); else w32(A(0) + k, r32(A(1) + k));
                break;
            }
            for (uint32_t k = 0; k < A(2) && k < 0x10000; k++) *p(A(0) + k) = *p(A(1) + k);
            mudou(A(0), A(2));
            break;
        case 91: { const auto j = sys_jogo_.find(A(0)); const uint32_t q = A(0); ret(j == sys_jogo_.end() || q < 132 || q > 251 ? 0 : j->second), anotar_entrada(q, R()[8]); break; }
        case 96: case 97: case 98: case 100: case 101: case 102: case 104: case 105: ret(0); break;   // cache
        case 99: case 103: ret((A(0) & 31) == ee::C0Count ? ee::contador(ee.ctx) : R()[ee::C0 + (A(0) & 31)]); break;   // GetCop0
        case 107: ret(0); break;   // SifStopDma: os pacotes do IOP já chegaram inteiros
        case 112: juntar(), ret(gs.ler_priv(0x1010)); break;
        case 113: juntar(), ret(gs.ler_priv(0x1010)), gs.esc_priv(0x1010, A(0)); break;
        case 114: ret(0); break;
        case 115: vsync_flag_[0] = A(0), vsync_flag_[1] = A(1); break;
        case 116: trocar_chamada(A(0), A(1)), ret(0); break;
        case 117: if (texto) texto(str(A(0))); ret(0); break;
        case 118: ret(A(0) == sif_num_ && agora() - sif_quando_ < 1000 ? 1 : kErro); break;   // SifDmaStat: na fila só por um instante
        case 119: sif_dma(A(0), std::max(1u, A(1))), sif_quando_ = agora(), ret(++sif_num_ ? sif_num_ : ++sif_num_), ee.ctx.ciclos += 300; break;
        case 120: can_[5].chcr |= 0x100; break;
        case 121: {
            const uint32_t r = A(0), v = A(1);
            if (r >> 31) sif_soft_[r & 31] = v;
            else if (r == 1) sif_reg_[0] = v;
            else if (r == 3) sif_reg_[2] |= v;
            else if (r == 4) sif_reg_[3] &= ~v;
            ret(0);
            break;
        }
        case 122: {
            const uint32_t r = A(0);
            ret(r >> 31 ? sif_soft_[r & 31] : r == 1 ? sif_reg_[0] : r == 2 ? sif_reg_[1] : r == 3 ? sif_reg_[2] : r == 4 ? sif_reg_[3] : 0);
            break;
        }
        case 123: acabar(Fim::Saiu, "o jogo pediu para sair (ExecOSD)"); break;
        case 124: ret(deci2(A(0), A(1))); break;
        case 126: ret(0); break;
        case 127: ret(kRam); break;
        case 131: ret(achar_palavra(A(0), A(1), A(2))); break;
        default: {   // de onde veio, até quatro lugares por número
            const std::string s = "EE: syscall " + std::to_string(i_ ? -n : n) + " (";
            size_t vezes = 0;
            for (size_t k = diario_.find(s); k != std::string::npos; k = diario_.find(s, k + 1)) vezes++;
            char b[48];
            std::snprintf(b, sizeof b, "PC %08x, ra %08x)", de, ra);
            if (vezes < 4) falta(s + b);
            ret(0);
        }
    }
    escolher();
}
}  // namespace rhemu::ps2
