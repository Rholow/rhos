// RH-Emu — PS2: o laço sem saída, o ps2-preso.txt e a saída de segurança (Prompt P1, D-627 a D-632).
#include "preso.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "../jit/fp_host.hpp"
#include "../mips/ee_desmonta.hpp"
#include "ps2.hpp"
#include "rhemu/util.hpp"

namespace rhemu::ps2 {
namespace {
using namespace ee;
constexpr uint32_t kIsca = 0x78000;                       // a página reservada da saída de segurança
constexpr size_t kMaxInterrompido = 9000;                 // cada um dos dois que cabem no topo do arquivo
constexpr uint32_t kCheia = 0x0C | 5u << 6;               // ela toda: syscall 5 = volta a quem chamou, com zero

std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    return b;
}
// Olha o que passa pelo barramento numa instrução. A primeira leitura de cada uma é a da própria instrução.
class Vigia final : public jit::Barramento {
public:
    Vigia(jit::Barramento& b, uint8_t* ram) : b_(b), ram_(ram) {}
    bool chip = false, fora = false, busca = false;
    std::map<uint32_t, uint32_t> antes;                   // o que havia em cada palavra escrita
    std::vector<Lido>* lidos = nullptr;                   // as últimas leituras diferentes
    static bool na_ram(uint32_t e) { return !(e & 0x1E000000); }
    uint32_t ler(uint32_t e, uint32_t larg) override {
        if (busca) return busca = false, pc_ = e, b_.ler(e, larg);
        if (lidos) {
            const uint32_t v = b_.ler(e, larg);
            const auto i = std::find_if(lidos->begin(), lidos->end(), [&](const Lido& l) { return l.pc == pc_ && l.e == e; });
            if (i != lidos->end()) i->v = v;
            else if (lidos->push_back({pc_, e, v}); lidos->size() > 32) lidos->erase(lidos->begin());
            return v;
        }
        if (!na_ram(e)) chip |= (e & 0x70000000) != 0x70000000;
        else if (const uint32_t a = e & (kRam - 1) & ~3u; a >= 0x80000 && !fora && !antes.count(a)) fora = true;
        return b_.ler(e, larg);
    }
    void esc(uint32_t e, uint32_t v, uint32_t larg) override {
        if (!na_ram(e)) chip = true;                      // a memória rápida também conta: aqui só se guarda o que havia na RAM
        else if (const uint32_t a = e & (kRam - 1) & ~3u; antes.size() <= 4096) antes.try_emplace(a, palavra(a));
        b_.esc(e, v, larg);
    }
    uint32_t espiar(uint32_t e) override { return b_.espiar(e); }
    uint32_t palavra(uint32_t a) const { uint32_t v; std::memcpy(&v, ram_ + a, 4); return v; }
    bool tudo_igual() const { return std::all_of(antes.begin(), antes.end(), [&](const auto& x) { return palavra(x.first) == x.second; }); }

private:
    jit::Barramento& b_;
    uint8_t* ram_;
    uint32_t pc_ = 0;
};
// O registrador que a instrução escreve (0 = nenhum que interesse aqui).
uint32_t destino(uint32_t i) {
    const uint32_t op = op_de(i);
    if (op == 0) return fn_de(i) == 8 || (fn_de(i) >= 0x0C && fn_de(i) < 0x10) ? 0 : rd_de(i);
    if (op == 0x1C) return rd_de(i);
    if ((op >= 8 && op <= 0x0F) || op == 0x18 || op == 0x19 || op == 0x1A || op == 0x1B || op == 0x1E || (op >= 0x20 && op <= 0x27) || op == 0x37) return rt_de(i);
    return (op == 0x10 || op == 0x11 || op == 0x12) && rs_de(i) < 4 ? rt_de(i) : 0;
}
bool eh_chamada(uint32_t i) { return op_de(i) == 3 || (op_de(i) == 0 && fn_de(i) == 9) || (op_de(i) == 1 && (rt_de(i) & 0x1C) == 0x10); }
bool eh_igualdade(uint32_t i) { const uint32_t op = op_de(i); return (op == 4 || op == 5 || op == 0x14 || op == 0x15) && rs_de(i) && rt_de(i) && rs_de(i) != rt_de(i); }
}  // namespace

// ---------------------------------------------------------------- as primeiras leituras
void Leituras::por(std::vector<Faixa>& l, uint32_t pc, uint32_t e, uint32_t v) {
    for (size_t k = l.size(), n = 0; k-- && n < 8; n++) {
        Faixa& f = l[k];
        if (f.pc != pc) continue;
        if (e == f.ate + 4) f.ate = e;
        else if (e < f.de || e > f.ate) continue;
        f.vezes++;
        return;
    }
    if (l.size() < 64) l.push_back({pc, e, e, v, 1});
}
void Olheiro::passo(jit::Contexto& c, jit::Barramento& b) {
    struct Passa final : jit::Barramento {
        jit::Barramento& b;
        Leituras& l;
        uint32_t pc;
        bool busca = true;
        Passa(jit::Barramento& b_, Leituras& l_, uint32_t p) : b(b_), l(l_), pc(p) {}
        uint32_t ler(uint32_t e, uint32_t larg) override {
            const uint32_t v = b.ler(e, larg);
            if (busca) { busca = false; return v; }
            if ((e & 0x7FFFFFFF) >= 0x70000000) return v;
            const uint32_t f = e & 0x1FFFFFFC;
            if (f < 0x80000) Leituras::por(l.kernel, pc, e & ~3u, v);
            else if (f >= 0x1FC00000) Leituras::por(l.rom, pc, e & ~3u, v);
            else if (f >= kRam) Leituras::por(l.chip, pc, e & ~3u, v);
            return v;
        }
        void esc(uint32_t e, uint32_t v, uint32_t larg) override { b.esc(e, v, larg); }
        uint32_t espiar(uint32_t e) override { return b.espiar(e); }
    } p(b, lidas, c.pc & 0x7FFFFFFF);
    passos++, chegou |= p.pc == alvo;
    uint32_t i = 0;
    for (uint32_t k = 0; k < 4; k++) i |= b.espiar((c.pc & ~3u) + k) << 8 * k;
    ref_.passo(c, p);
    if (op_de(i) == 0x10 && rs_de(i) == 0) Leituras::por(lidas.cop0, p.pc, 4 * rd_de(i), c.regs[4 * rt_de(i)]);
}

std::string Leituras::texto() const {
    std::string s = "\n== Primeiras leituras desde a partida, refeita à parte (PC, endereços, primeiro valor, vezes)\n";
    for (const auto& [nome, v] : {std::pair<const char*, const std::vector<Faixa>*>{"kernel", &kernel}, {"ROM", &rom}, {"chips", &chip}, {"COP0", &cop0}}) {
        s += std::string(nome) + (v->empty() ? ": nenhuma\n" : ":\n");
        for (const Faixa& x : *v) s += v == &cop0 ? fmt("  %08x $%u = %08x x%u\n", x.pc, x.de / 4, x.valor, x.vezes) : fmt("  %08x %08x-%08x = %08x x%u\n", x.pc, x.de, x.ate + 3, x.valor, x.vezes);
    }
    if (s.size() > kMaxLeituras) s.resize(kMaxLeituras);
    return s;
}

// ---------------------------------------------------------------- o laço
// Nada de fora do EE pode mudar a RAM: só vale antes de o SIF ligar, que é quando um jogo se prende assim.
bool Ps2::quieto() const {
    if (!alarmes_.empty() || !comandos_.empty() || !adiados_.empty() || iop_volta_ || vsync_flag_[0] || vsync_flag_[1] || iop.ee_comandos || area_pad_[0] || area_pad_[1]) return false;
    for (const Canal& c : can_) if (c.ativo) return false;
    for (uint32_t k = 0; k < 16; k++) if ((i_mask_ >> k & 1 && !trat_intc_[k].empty()) || (k < 10 && d_stat_ >> (16 + k) & 1 && !trat_dma_[k].empty())) return false;
    return true;
}
// Uma instrução do EE pelo interpretador, no console de verdade, com o que ela pedir já atendido. Devolve por que não dá para dizer que a
// volta seguinte será igual, ou nulo. Com `tudo` (um tratador que não volta) chips, chamadas e o contador valem.
const char* Ps2::passo_visto(jit::Barramento& barr, bool tudo) {
    Vigia& b = static_cast<Vigia&>(barr);
    jit::Contexto& c = ee.ctx;
    c.pc &= 0x7FFFFFFF;
    const uint32_t i = Vigia::na_ram(c.pc) ? r32(c.pc) : 0, op = op_de(i);
    if (!tudo && op == 0x10 && rs_de(i) == 0 && (rd_de(i) == C0Count || rd_de(i) == C0Perf)) return "lê o contador de ciclos";
    if (op == 0x12 || op == 0x36 || op == 0x3E) return "usa a VU0";
    b.busca = true;
    ref_.passo(c, b);
    if (sys_) {
        int32_t n = (int32_t)R()[4 * 3];
        n = n < 0 ? -n : n;
        const bool puro = sys_cod_ == kSysVolta || ((sys_cod_ == 0 || sys_cod_ == kSysOriginal) && (n == 47 || n == 62 || n == 91 || (n >= 96 && n <= 105) || n == 112 || n == 127 || n == 131 || vai_ao_jogo((uint32_t)n)));
        syscall();
        if (!puro && !tudo) return "chama o sistema";
    }
    if (acabou_ || (!atual_ && !em_irq_)) return "parou";
    if (b.chip && !tudo) return "usa um chip";
    if (b.antes.size() > 4096) return "escreve muito na RAM";
    return nullptr;
}
Laco Ps2::procurar_laco(uint32_t limite, Giro* g) {
    Laco l;
    jit::Contexto& c = ee.ctx;
    const auto nao = [&](const char* m) { l.motivo = m; return l; };
    if (acabou_ || !ee.exec || ee.exec->comparando() || diferenca()) return nao("o console parou");
    if (!atual_ && !em_irq_) return nao("nenhuma thread está rodando");
    if ((em_irq_ && !g) || sys_ || !vu_pedidos_.empty()) return nao("o sistema está no meio de um pedido");
    const jit::FpDoConsole fp(true, c.fp_modo);
    Vigia b(ee.exec->barramento(), ram_);
    const int quem = dono();
    const size_t abertas = voltas_.size();
    const auto passo = [&]() -> const char* {
        const char* m = passo_visto(b, g != nullptr);
        if (!g) return m;
        g->vezes[c.pc & 0x7FFFFFFF]++;
        g->voltou = sys_ret_ || dono() != quem || (!em_irq_ && voltas_.size() < abertas);
        return g->voltou ? "voltou" : m;
    };
    if (g) b.lidos = &g->lidos;
    while (R()[ATRASO]) if (const char* m = passo()) return nao(m);

    // Brent: o ponto de comparação anda nas potências de dois, então os primeiros passos podem não ser do laço.
    std::vector<uint32_t> regs;
    const auto foto = [&] { c.pc &= 0x7FFFFFFF, l.pc = c.pc, regs.assign(R(), R() + ATRASO + 2), b.antes.clear(), b.fora = false; };
    const auto volta = [&] {
        if ((c.pc & 0x7FFFFFFF) != l.pc) return false;
        for (uint32_t k = 0; k < regs.size(); k++) if (R()[k] != regs[k] && k != C0 + C0Count) return false;
        return b.tudo_igual();
    };
    foto();
    uint32_t n = 0, de = 0, prox = 4096;
    for (;;) {
        if (const char* m = passo()) return nao(m);
        if (volta()) break;
        if (++n >= limite) return nao("não se repete");
        if (n == prox) foto(), de = n, prox *= 2;
    }
    l.passos = n - de + 1;
    if (!g && b.fora && !quieto()) return nao("espera a RAM mudar");
    l.fechado = true;

    // Mais duas voltas: uma para achar a função de mais baixo nível, outra, a partir dela, para anotar o corpo.
    struct Quadro { uint32_t de, f, a[4], volta; };
    std::vector<Quadro> pilha;
    std::map<uint32_t, int> lados;   // beq/bne do corpo: 1 = tomado, 2 = não tomado
    int nivel = 0, base = 0;
    bool anotar_ = false;
    const auto andar = [&] {
        c.pc &= 0x7FFFFFFF;
        const uint32_t pc = c.pc, i = r32(pc);
        const bool atraso = R()[ATRASO], sys = op_de(i) == 0 && fn_de(i) == 0x0C;
        if (anotar_ && pilha.empty() && (pc & 0x1FFFFFFF) != kVoltaJogo) {
            if (l.corpo.size() < 8192) l.corpo.insert(pc);
            if (eh_igualdade(i)) {
                const uint32_t *s = R() + 4 * rs_de(i), *t = R() + 4 * rt_de(i);
                lados[pc] |= (s[0] == t[0] && s[1] == t[1]) != (op_de(i) & 1) ? 1 : 2;
            }
        }
        const size_t tinha = voltas_.size();
        if (const char* m = passo(); m && g && g->voltou) return;
        if (sys && voltas_.size() > tinha) {   // a função do jogo que atende: o jr ra dela fecha
            const uint32_t alvo = c.pc & 0x7FFFFFFF;
            if (anotar_ && l.funcoes.size() < 12) l.funcoes.insert(alvo);
            pilha.push_back({pc, alvo, {R()[16], R()[20], R()[24], R()[28]}, pc + 4}), nivel++;
        }
        if (!atraso) return;
        const uint32_t d = r32(pc - 4);   // o desvio de que esta é a instrução de atraso
        if (eh_chamada(d)) {
            const uint32_t alvo = c.pc & 0x7FFFFFFF;
            if (anotar_ && l.funcoes.size() < 12) l.funcoes.insert(alvo);
            pilha.push_back({pc - 4, alvo, {R()[16], R()[20], R()[24], R()[28]}, pc + 4}), nivel++;
        } else if (op_de(d) == 0 && fn_de(d) == 8 && rs_de(d) == 31) {
            nivel--;
            if (pilha.empty()) return;
            const Quadro q = pilha.back();
            pilha.pop_back();
            if (!anotar_ || !pilha.empty()) return;
            for (Laco::Chamada& x : l.chamadas)
                if (x.de == q.de && x.f == q.f) { x.vezes++, x.varia |= x.v0 != R()[8]; return; }
            if (l.chamadas.size() < 32) l.chamadas.push_back({q.de, q.f, {q.a[0], q.a[1], q.a[2], q.a[3]}, R()[8], 1, false});
        }
    };
    for (uint32_t k = 0; k < l.passos; k++) andar(), base = std::min(base, nivel);
    nivel = 0, pilha.clear();
    for (uint32_t k = 0; k < l.passos && nivel > base; k++) andar();
    pilha.clear(), anotar_ = true;
    if (g) g->lidos.clear();
    for (uint32_t k = 0; k < l.passos; k++) andar();
    if (!l.corpo.empty()) l.ini = *l.corpo.begin(), l.fim = *l.corpo.rbegin();
    for (const auto& [pc, lado] : lados) {
        const uint32_t i = r32(pc), sai = op_de(i) & 1 ? pc + 8 : pc + 4 + ((uint32_t)(int32_t)(int16_t)i << 2);
        if (lado == (op_de(i) & 1 ? 1 : 2) && !l.corpo.count(sai & 0x7FFFFFFF)) l.desvio = pc;
    }
    return l;
}

// ---------------------------------------------------------------- a saída de segurança
void Ps2::proteger_isca(bool sim) {
    isca_ = sim;
    for (const uint32_t m : {0u, 0x20000000u, 0x30000000u, 0x40000000u}) ee.ligar(m + kIsca, 0x1000, ram_ + kIsca, sim ? nullptr : ram_ + kIsca);
}
void Ps2::isca_escrita(uint32_t e, uint32_t v, uint32_t larg) {
    if (isca_escritas_.size() < 32) isca_escritas_.push_back({0x80000000u | (e & 0x1FFFFFFF), v, ee.ctx.pc, R()[4 * 31], larg}), isca_nova_ = true;
}
void Ps2::isca_chamada() {   // um trecho do kernel que o jogo achou que estava ali: volta a quem chamou, com zero
    if (isca_chamadas_.size() < 32) isca_chamadas_.push_back({0x80000000u | (ee.ctx.pc - 4), R()[16], ee.ctx.pc - 4, R()[4 * 31], 0}), isca_nova_ = true;
    ret(0), ee.ctx.pc = R()[4 * 31] & 0x7FFFFFFF;
}
// O laço só acaba quando dois registradores ficam iguais, e eles vêm de uma busca na memória do kernel que nunca acha nada: aqui os dois
// viram o começo da página reservada, como se a busca tivesse achado. O valor volta também para os registradores (e as posições da pilha)
// de onde eles saíram por soma de constante, que é com o que o jogo continua.
bool Ps2::soltar(const Laco& l) {
    if (!l.fechado || !l.desvio || !l.busca()) return false;
    jit::Contexto& c = ee.ctx;
    const jit::FpDoConsole fp(true, c.fp_modo);
    Vigia b(ee.exec->barramento(), ram_);
    std::vector<std::pair<uint32_t, uint32_t>> feitas;   // as últimas do corpo: PC e instrução
    uint32_t n = 0;
    for (int voltas = 0; n < 2 * l.passos + 8; n++) {
        c.pc &= 0x7FFFFFFF;
        if (c.pc == l.desvio && !R()[ATRASO] && ++voltas == 2) break;
        if (l.corpo.count(c.pc)) feitas.push_back({c.pc, r32(c.pc)});
        if (feitas.size() > 512) feitas.erase(feitas.begin(), feitas.begin() + 256);
        if (passo_visto(b)) return false;
    }
    if (c.pc != l.desvio) return false;
    for (uint32_t k = 0; k < 0x1000; k += 4) w32(kIsca + k, kCheia);
    proteger_isca(true);
    const uint32_t i = r32(c.pc);
    for (uint32_t r : {rs_de(i), rt_de(i)}) {
        uint32_t v = 0x80000000u | kIsca;
        size_t k = feitas.size();
        for (int saltos = 0; saltos < 8; saltos++) {
            R()[4 * r] = v, R()[4 * r + 1] = ~0u;
            const auto muda = [&](size_t q, uint32_t x) {   // esta instrução (ou a função que ela chama) muda o registrador x?
                return destino(feitas[q].second) == x || (eh_chamada(feitas[q].second) && (x < 16 || x == 24 || x == 25 || x == 31));
            };
            const size_t de = k;
            while (k && !muda(k - 1, r)) k--;
            if (!k) break;
            const uint32_t j = feitas[--k].second, op = op_de(j), s = rs_de(j), imm = (uint32_t)(int32_t)(int16_t)j;
            const auto intacto = [&](uint32_t x) { for (size_t q = k + 1; q < feitas.size(); q++) if (muda(q, x)) return false; return x != 0; };
            if (destino(j) != r || de == k) break;
            if (op == 9 || op == 0x19) { if (s == r || !intacto(s)) break; r = s, v -= imm; }
            else if (op == 0 && (fn_de(j) == 0x21 || fn_de(j) == 0x25 || fn_de(j) == 0x2D) && !rt_de(j)) { if (s == r || !intacto(s)) break; r = s; }
            else if (op == 0 && (fn_de(j) == 0x21 || fn_de(j) == 0x25 || fn_de(j) == 0x2D) && !s) { if (rt_de(j) == r || !intacto(rt_de(j))) break; r = rt_de(j); }
            else if (op == 0x23 && intacto(s) && Vigia::na_ram(R()[4 * s] + imm)) { w32(R()[4 * s] + imm, v); break; }
            else break;
        }
    }
    saidas_++;
    return true;
}

// ---------------------------------------------------------------- o texto
void Ps2::anotar_syscall(ChamadaSys& s) {
    for (uint32_t k = 1; k <= 4 && k <= fila_sys_n_; k++) {
        ChamadaSys& v = fila_sys_[(fila_sys_n_ - k) % kFilaSys];
        if (v.n == s.n && v.ra == s.ra && v.pc == s.pc && v.ret == s.ret && !std::memcmp(v.a, s.a, sizeof s.a)) { v.vezes++, v.ultimo = s.quadro; return; }
    }
    s.vezes = 1, s.ultimo = s.quadro;
    fila_sys_[fila_sys_n_++ % kFilaSys] = s;
}
std::string descrever_elf(const std::vector<uint8_t>& d) {
    const auto w = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; };
    std::string s = "Programa: " + std::to_string(d.size()) + " bytes, xxh3 " + hex64(xxh3(d.data(), d.size())) + fmt(", ponto de entrada %08x\n", w(24));
    for (uint32_t k = 0, o = w(28); k < std::min(w(44) & 0xFFFF, 16u); k++, o += w(40) >> 16)
        s += fmt("  segmento %u: tipo %x, em %08x, %x bytes no arquivo, %x na memória, %c%c%c\n", k, w(o), w(o + 8), w(o + 16), w(o + 20), w(o + 24) & 4 ? 'r' : '-', w(o + 24) & 2 ? 'w' : '-', w(o + 24) & 1 ? 'x' : '-');
    const uint32_t sh = w(32), tam = w(44) >> 16, n = w(48) & 0xFFFF, nomes = w(48) >> 16;
    if (!sh || tam < 40 || nomes >= n) return s;
    const uint32_t txt = w(sh + nomes * tam + 16);
    for (uint32_t k = 1; k < std::min(n, 32u); k++) {
        const uint32_t o = sh + k * tam;
        std::string nome;
        for (size_t p = (size_t)txt + w(o); p < d.size() && d[p] >= 32 && d[p] < 127 && nome.size() < 24; p++) nome += (char)d[p];
        if (w(o + 12)) s += fmt("  seção %s: %08x, %x bytes\n", nome.c_str(), w(o + 12), w(o + 20));
    }
    return s;
}
std::string Ps2::texto_isca() const {
    std::string s;
    for (const Isca& e : isca_escritas_) s += fmt("  escreveu %08x em %08x (%u bits), por volta de %08x, chamado de %08x\n", e.v, e.e, e.larg, e.pc, e.ra);
    for (const Isca& e : isca_chamadas_) s += fmt("  chamou %08x com a0 %x, de %08x\n", e.e, e.v, e.ra);
    return s;
}
// ---------------------------------------------------------------- o que não volta (D-680, D-684)
// As primeiras leituras de chip pelo interpretador, com o PC certo: só na vez seguinte à de uma interrupção.
void Ps2::ler_passo_a_passo() {
    if (calado || !ee.exec || ee.exec->comparando()) return;
    const jit::FpDoConsole fp(true, ee.ctx.fp_modo);
    Vigia b(ee.exec->barramento(), ram_);
    lidas_certas_ = true;
    for (uint32_t n = 0; n < 200000 && lidas_.size() < 64 && !sys_ret_; n++) if (passo_visto(b, true)) break;
}
std::string Ps2::linhas(uint32_t de, uint32_t ate, uint32_t pc, const Laco& l) {
    std::string t;
    for (uint32_t a = de & ~3u; a <= ate && a < kRam; a += 4) t += fmt("%s%08x %08x  ", a == pc ? ">" : l.corpo.count(a) ? "*" : " ", a, r32(a)) + ee::desmontar(a, r32(a)) + "\n";
    return t;
}
// Anota onde ele gira e o que lê, conta a vez e, na terceira, o tira. Falso = ele voltou enquanto se olhava.
bool Ps2::interromper(const Preso& q, uint64_t ciclos) {
    Giro g;
    const uint32_t antes = ee.ctx.pc & 0x7FFFFFFF;
    const Laco l = procurar_laco(200000, &g);
    if (g.voltou || acabou_) return false;
    const uint32_t pc = ee.ctx.pc & 0x7FFFFFFF, sp = R()[4 * 29] & 0x1FFFFFFF, onde = l.fechado ? l.ini : g.vezes.empty() ? antes : g.onde();
    uint32_t& conta = contas_[q.chave()];
    const uint32_t vez = ++conta;
    const auto chip = [](const Lido& x) { return !Vigia::na_ram(x.e) && (x.e & 0x70000000) != 0x70000000; };
    const auto fora = [&](const Lido& x) { return chip(x) || (x.e & 0x1FFFFFFF) + 4096 < sp || (x.e & 0x1FFFFFFF) > sp + 4096; };   // não é da pilha dele
    auto r = std::find_if(g.lidos.begin(), g.lidos.end(), chip);
    if (r == g.lidos.end()) r = std::find_if(g.lidos.begin(), g.lidos.end(), fora);
    const std::string nome = nome_de(q), le = r == g.lidos.end() ? "sem ler nada" : fmt("lendo %08x = %08x", r->e, r->v);
    anotar("PS2: %s em %08x não voltou em %llu ciclos; gira em %08x %s; foi interrompid%s (vez %u de 3)", nome.c_str(), q.f, (unsigned long long)ciclos, onde, le.c_str(), q.tipo == 3 ? "a" : "o", vez);

    std::string s = "\n== " + std::string(1, (char)(nome[0] - 32)) + nome.substr(1) + fmt(" em %08x não voltou (vez %u de 3)\n", q.f, vez);
    s += fmt("Argumento %x, gp %08x, %llu ciclos do EE, no quadro %u. O maior tratador que voltou nesta partida levou %llu ciclos.\n", q.arg, q.gp, (unsigned long long)ciclos, quadros_, (unsigned long long)maior_trat_);
    if (l.fechado) s += fmt("Gira sem saída em %08x a %08x, a cada %u instruções.\n", l.ini, l.fim, l.passos);
    else s += fmt("Passa mais por %08x; não é um laço fechado: ", onde) + l.motivo + ".\n";
    s += g.lidos.empty() ? "Ali não lê nada.\n" : "O que lê ali (PC, endereço, valor):\n";
    for (const Lido& x : g.lidos) s += fmt("  %08x %08x = %08x\n", x.pc, x.e, x.v);
    s += "registradores:";
    for (int k = 1; k < 32; k++) s += fmt(" %s %x", ee::kNomesRegs[k], R()[4 * k]);
    s += "\n";
    if (q.tipo != 3) {
        s += lidas_.empty() ? "Não leu nenhum chip.\n" : fmt("As primeiras leituras de chip dentro dele (PC%s, endereço, valor, vezes seguidas):\n", lidas_certas_ ? "" : " por volta de");
        for (const Lido& x : lidas_) s += fmt("  %08x %08x = %08x x%u\n", x.pc & 0x7FFFFFFF, x.e, x.v, x.vezes);
    }
    const uint32_t f = q.f & 0x1FFFFFFC;
    uint32_t fim = f, longe = f;
    for (; fim < f + 4 * 128 && fim + 8 < kRam; fim += 4) {
        const uint32_t i = r32(fim), op = op_de(i);
        if ((op >= 4 && op <= 7) || (op >= 0x14 && op <= 0x17) || op == 1 || ((op == 0x11 || op == 0x12 || op == 0x10) && rs_de(i) == 8))
            if (const int32_t d = (int16_t)i; d > 0) longe = std::max(longe, fim + 4 + 4 * (uint32_t)d);
        if (i == 0x03E00008 && fim >= longe) break;
    }
    s += "A função, desde o começo (* = no laço, > = o PC de agora):\n" + linhas(f, fim + 4, pc, l);
    if (s.size() > kMaxInterrompido) s.resize(kMaxInterrompido), s += "\n";
    std::erase_if(interrompidos_, [&](const auto& x) { return x.first == q.chave(); });
    interrompidos_.insert(interrompidos_.begin(), {q.chave(), std::move(s)});
    if (interrompidos_.size() > 2) interrompidos_.pop_back();
    preso_novo_ = true;
    if (vez >= 3) contas_.erase(q.chave()), tirar(q);
    return true;
}
std::string Ps2::texto_interrompidos() const {
    std::string s;
    for (const auto& x : interrompidos_) s += x.second;
    return s;
}
std::string Ps2::texto_preso(const std::string& cabeca, const Laco& l, size_t cabe_) {
    std::string s = cabeca, f;
    const uint32_t* r = R();
    const uint32_t pc = ee.ctx.pc & 0x7FFFFFFF, meio = l.fechado ? l.ini : pc;
    const auto valido = [](uint32_t a) { return !(a & 0x1E000000) && (a & 0x7FFFFFFF) < 0x70000000; };
    if (l.fechado) {
        s += fmt("\n== O laço\nFecha em %08x a cada %u instruções; o corpo vai de %08x a %08x; sai se os registradores de %08x ficarem iguais (0 = não achei).\n", l.pc, l.passos, l.ini, l.fim, l.desvio);
        for (const Laco::Chamada& c : l.chamadas) s += fmt("  %08x chama %08x(%x, %x, %x, %x) %u vez(es), recebe %x%s\n", c.de, c.f, c.a[0], c.a[1], c.a[2], c.a[3], c.vezes, c.v0, c.varia ? " (varia)" : "");
    } else s += "\n== O laço\nNão é um laço sem saída: " + l.motivo + ".\n";
    s += "\n== Situação\n" + situacao() + "\n" + iop.situacao() + "\nregistradores:";
    for (int k = 1; k < 32; k++) s += fmt(" %s %x", ee::kNomesRegs[k], r[4 * k]);
    s += fmt("\nCOP0: Status %08x Cause %08x EPC %08x\n", r[C0 + C0Status], r[C0 + C0Cause], r[C0 + C0EPC]);
    if (!diario_.empty()) s += "O que o jogo pediu e falta:\n" + diario_.substr(0, 2000);

    s += "\n== Últimas chamadas do sistema (número, a0 a a3 = retorno, PC, quem chamou, quadro)\n";
    std::vector<std::string> ultimas;   // se não couberem todas, ficam as mais novas
    for (uint32_t k = fila_sys_n_, usa = 0; k > (fila_sys_n_ > kFilaSys ? fila_sys_n_ - kFilaSys : 0) && s.size() + usa < cabe_ / 2;) {
        const ChamadaSys& c = fila_sys_[--k % kFilaSys];
        std::string x = fmt("%d(%x %x %x %x)%s%x %x %x q%u", c.n, c.a[0], c.a[1], c.a[2], c.a[3], c.do_jogo ? " -> função do jogo " : " = ", c.ret, c.pc, c.ra, c.quadro);
        x += c.vezes > 1 ? fmt(" x%u até q%u\n", c.vezes, c.ultimo) : "\n";
        usa += (uint32_t)x.size(), ultimas.push_back(std::move(x));
    }
    for (size_t k = ultimas.size(); k--;) s += ultimas[k];
    for (int k = 4; k < 8; k++) {
        const uint32_t a = r[4 * k] & ~15u;
        if (!valido(a) || (a & (kRam - 1)) < 0x1000) continue;
        s += fmt("\n== Memória em a%d\n", k - 4);
        for (uint32_t o = 0; o < 256 && (a & (kRam - 1)) + o < kRam; o += 16) s += fmt("%08x: %08x %08x %08x %08x\n", a + o, r32(a + o), r32(a + o + 4), r32(a + o + 8), r32(a + o + 12));
    }
    if (const uint32_t sp = r[4 * 29] & ~15u; valido(sp)) {
        s += "\n== Pilha (* = parece um endereço de volta)\n";
        for (uint32_t o = 0; o < 512 && (sp & (kRam - 1)) + o < kRam; o += 16) {
            s += fmt("%08x:", sp + o);
            for (uint32_t q = 0; q < 16; q += 4) {
                const uint32_t v = r32(sp + o + q);
                s += fmt(" %08x%s", v, !(v & 3) && valido(v) && (v & (kRam - 1)) >= 0x100008 && eh_chamada(r32(v - 8)) ? "*" : "");
            }
            s += "\n";
        }
    }
    const auto listar = [&](uint32_t de, uint32_t ate) { return linhas(de, ate, pc, l); };
    for (const uint32_t a : l.funcoes) {
        if (!valido(a) || s.size() > cabe_ * 3 / 4) break;
        uint32_t fim = a;
        while (fim < a + 1024 && fim + 8 < kRam && r32(fim) != 0x03E00008) fim += 4;
        s += fmt("\n== Função %08x\n", a) + listar(a, fim + 4);
    }
    // O código em volta e a função do laço, desde o prólogo: por último, até onde couber.
    uint32_t ini = meio & ~3u;
    for (uint32_t k = 0; k < 1024 && ini >= 0x1000 && ini < kRam; k++, ini -= 4) if ((r32(ini) & 0xFFFF8000) == 0x27BD8000) break;
    if ((r32(ini) & 0xFFFF8000) != 0x27BD8000) ini = meio - 512;
    const uint32_t ate = std::max({l.fechado ? l.fim + 128 : pc + 512, pc + (l.fechado && (pc < l.ini || pc > l.fim) ? 0u : 512u)});
    if (l.fechado && (pc < ini || pc > ate)) s += fmt("\n== Código em volta de %08x\n", pc) + listar(pc - 128, pc + 128);
    const size_t cabe = s.size() + 200 < cabe_ ? (cabe_ - s.size() - 200) / 48 : 0;
    if ((ate - ini) / 4 > cabe) ini = std::max<uint32_t>(ini, meio > 2 * (uint32_t)cabe ? meio - 2 * (uint32_t)cabe : 0);
    s += fmt("\n== A função do laço, a partir de %08x (* = no laço, > = o PC de agora)\n", ini) + listar(ini, ate);
    if (s.size() > cabe_) s.resize(cabe_);
    return s;
}
}  // namespace rhemu::ps2
