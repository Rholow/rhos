#include "gerador_arm64.hpp"

#include <cstdio>
#include <algorithm>
#include <unordered_map>

#include "contexto.hpp"
#include "fp_host.hpp"

namespace rhemu::jit {

// ------------------------------------------------------------------ imediatos lógicos
namespace {
struct TabelaLogica {
    std::unordered_map<uint32_t, uint32_t> mapa;  // valor -> immr<<6 | imms (N = 0)
    TabelaLogica() {
        for (uint32_t imms = 0; imms < 64; imms++)
            for (uint32_t immr = 0; immr < 32; immr++) {
                const uint32_t comb = (~imms) & 0x3F;  // N = 0
                int len = -1;
                for (int k = 5; k >= 0; k--)
                    if (comb & (1u << k)) { len = k; break; }
                if (len < 1) continue;
                const uint32_t esize = 1u << len, niveis = esize - 1;
                const uint32_t s = imms & niveis, r = immr & niveis;
                if (s == niveis) continue;
                if (esize == 32 && (imms & 0x20)) continue;
                uint64_t elem = (s + 1 == 64) ? ~0ull : ((1ull << (s + 1)) - 1);
                // gira para a direita r bits dentro de esize
                const uint64_t me = esize == 64 ? ~0ull : ((1ull << esize) - 1);
                elem = ((elem >> r) | (elem << (esize - r))) & me;
                uint32_t v = 0;
                for (uint32_t p = 0; p < 32; p += esize) v |= (uint32_t)(elem << p);
                if (!mapa.count(v)) mapa[v] = (immr << 6) | imms;
            }
    }
};
const TabelaLogica& tabela_logica() {
    static const TabelaLogica t;
    return t;
}
}  // namespace

bool imediato_logico32(uint32_t valor, uint32_t& campos) {
    const auto& m = tabela_logica().mapa;
    auto it = m.find(valor);
    if (it == m.end()) return false;
    campos = it->second;
    return true;
}

uint32_t instrucao_b(uintptr_t de, uintptr_t para) {
    const int64_t d = ((int64_t)para - (int64_t)de) / 4;
    return 0x14000000u | ((uint32_t)d & 0x3FFFFFF);
}

namespace {

// ------------------------------------------------------------------ emissor
class Emissor {
public:
    explicit Emissor(std::vector<uint8_t>& c) : c_(c) {}
    void w(uint32_t x) { for (int i = 0; i < 4; i++) c_.push_back((uint8_t)(x >> (8 * i))); }
    size_t pos() const { return c_.size() / 4; }
    uint32_t ler(size_t p) const {
        uint32_t x = 0;
        for (int i = 0; i < 4; i++) x |= (uint32_t)c_[p * 4 + i] << (8 * i);
        return x;
    }
    void por(size_t p, uint32_t x) { for (int i = 0; i < 4; i++) c_[p * 4 + i] = (uint8_t)(x >> (8 * i)); }
    // Corrige o desvio na posição p (b, b.cond, cbz/cbnz) para a posição alvo.
    void ligar(size_t p, size_t alvo) {
        const int32_t d = (int32_t)alvo - (int32_t)p;
        uint32_t x = ler(p);
        if ((x & 0xFC000000u) == 0x14000000u) x = (x & 0xFC000000u) | ((uint32_t)d & 0x3FFFFFF);
        else x = (x & 0xFF00001Fu) | (((uint32_t)d & 0x7FFFF) << 5);
        por(p, x);
    }

    void ldr_w(int rt, int rn, uint32_t off) { w(0xB9400000u | ((off / 4) << 10) | (rn << 5) | rt); }
    void str_w(int rt, int rn, uint32_t off) { w(0xB9000000u | ((off / 4) << 10) | (rn << 5) | rt); }
    void ldr_x(int rt, int rn, uint32_t off) { w(0xF9400000u | ((off / 8) << 10) | (rn << 5) | rt); }
    void mov_imm(int rd, uint32_t v) {
        if (v <= 0xFFFF) w(0x52800000u | (v << 5) | rd);
        else if ((v & 0xFFFF0000u) == 0xFFFF0000u) w(0x12800000u | ((~v & 0xFFFF) << 5) | rd);
        else if ((v & 0xFFFF) == 0) w(0x52A00000u | ((v >> 16) << 5) | rd);
        else {
            w(0x52800000u | ((v & 0xFFFF) << 5) | rd);
            w(0x72A00000u | ((v >> 16) << 5) | rd);
        }
    }
    void mov(int rd, int rm) { if (rd != rm) w(0x2A0003E0u | (rm << 16) | rd); }
    void rrr(uint32_t base, int rd, int rn, int rm) { w(base | (rm << 16) | (rn << 5) | rd); }
    void add_imm(int rd, int rn, uint32_t imm) {  // imm < 2^24
        if (imm & 0xFFF || imm == 0) w(0x11000000u | ((imm & 0xFFF) << 10) | (rn << 5) | rd), rn = rd;
        if (imm >> 12) w(0x11400000u | (((imm >> 12) & 0xFFF) << 10) | (rn << 5) | rd);
    }
    void sub_imm(int rd, int rn, uint32_t imm) {
        if (imm & 0xFFF || imm == 0) w(0x51000000u | ((imm & 0xFFF) << 10) | (rn << 5) | rd), rn = rd;
        if (imm >> 12) w(0x51400000u | (((imm >> 12) & 0xFFF) << 10) | (rn << 5) | rd);
    }
    void cmp_imm(int rn, uint32_t imm) { w(0x7100001Fu | (imm << 10) | (rn << 5)); }
    void cmp(int rn, int rm) { w(0x6B00001Fu | (rm << 16) | (rn << 5)); }
    void cset(int rd, int cond) { w(0x1A9F07E0u | ((uint32_t)(cond ^ 1) << 12) | rd); }
    void ubfm(int rd, int rn, uint32_t immr, uint32_t imms) { w(0x53000000u | (immr << 16) | (imms << 10) | (rn << 5) | rd); }
    void sbfm(int rd, int rn, uint32_t immr, uint32_t imms) { w(0x13000000u | (immr << 16) | (imms << 10) | (rn << 5) | rd); }
    void ubfx(int rd, int rn, uint32_t lsb, uint32_t larg) { ubfm(rd, rn, lsb, lsb + larg - 1); }
    void logico_imm(uint32_t base, int rd, int rn, uint32_t campos) { w(base | (campos << 10) | (rn << 5) | rd); }
    // S5: ponto flutuante de 32 bits
    void ldr_s(int rt, int rn, uint32_t off) { w(0xBD400000u | ((off / 4) << 10) | (rn << 5) | rt); }
    void str_s(int rt, int rn, uint32_t off) { w(0xBD000000u | ((off / 4) << 10) | (rn << 5) | rt); }
    void fmov_sw(int sd, int wn) { w(0x1E270000u | (wn << 5) | sd); }
    void fmov_ws(int wd, int sn) { w(0x1E260000u | (sn << 5) | wd); }
    void fmov_ss(int sd, int sn) { if (sd != sn) w(0x1E204000u | (sn << 5) | sd); }
    // S6: vetores
    void ldr_q(int rt, int rn, uint32_t off) { w(0x3DC00000u | ((off / 16) << 10) | (rn << 5) | rt); }
    void str_q(int rt, int rn, uint32_t off) { w(0x3D800000u | ((off / 16) << 10) | (rn << 5) | rt); }
    void ldr_d(int rt, int rn, uint32_t off) { w(0xFD400000u | ((off / 8) << 10) | (rn << 5) | rt); }
    void str_d(int rt, int rn, uint32_t off) { w(0xFD000000u | ((off / 8) << 10) | (rn << 5) | rt); }
    void mov_v(int d, int n) { if (d != n) w(0x4EA01C00u | (n << 16) | (n << 5) | d); }
    void v3(uint32_t base, int d, int n, int m) { w(base | (m << 16) | (n << 5) | d); }
    void v2(uint32_t base, int d, int n) { w(base | (n << 5) | d); }
    void v_ins(int d, int kd, int n, int kn, int nb) { w(0x6E000400u | ((uint32_t)(kd * 2 + 1) * nb) << 16 | (uint32_t)(kn * nb) << 11 | (n << 5) | d); }
    void blr(int rn) { w(0xD63F0000u | (rn << 5)); }
    void br(int rn) { w(0xD61F0000u | (rn << 5)); }

private:
    std::vector<uint8_t>& c_;
};

enum Cond { EQ = 0, NE = 1, CS = 2, CC = 3, MI = 4, PL = 5, VS = 6, VC = 7, LS = 9, GE = 10, LT = 11 };

constexpr int kRegsCalleeSalvos[] = {23, 24, 25, 26, 27, 28};
constexpr int kRegsChamadorSalva[] = {9, 10, 11, 12, 13, 14, 15};
constexpr int kRegRam = 28;  // S6: com Mapa::ram, o começo da RAM do console
constexpr int kRascunhoDestino = 7;
// S5: valores de ponto flutuante moram em s8–s15 (sobrevivem a uma chamada) e s16–s31; s0–s3 são rascunho.
constexpr int kFpSalvos[] = {8, 9, 10, 11, 12, 13, 14, 15};
constexpr int kFpLivres[] = {16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};

enum class Loc : uint8_t { Nenhum, Reg, RegF, Pilha, Constante, RegV, PilhaV };
struct Val {
    Loc loc = Loc::Nenhum;
    int reg = -1;
    uint32_t k = 0;
};

struct Salvo {
    int reg;
    uint32_t valor;
    uint8_t fp = 0;  // 1 = float, 2 = vetor
};

struct Lento {  // caminho lento de Ler/Esc, gerado depois do corpo
    bool escrita;
    uint8_t larg;
    size_t pos_cbz, pos_volta;
    size_t pos_alinh;  // b.ne do endereço desalinhado (16/32 bits), ou SIZE_MAX
    std::vector<Salvo> salvos;
    Val destino;
    uint32_t indice;  // valor do destino (para a pilha)
    int reg_valor;    // escrita: registrador com o valor
    uint32_t pend;
    uint32_t end_k = 0;
    int reg_end = 1;  // -1 = constante, end_k; registrador com o endereço (o caminho lento mascara e põe em w1)
    bool local = false;      // D-416: memória local; o endereço já está em w17
    size_t pos_ram = SIZE_MAX;  // S6: desvio do endereço fora da RAM, para tentar a tabela de páginas antes da chamada
};

struct SaidaFora {  // SaiSeK: o desvio tomado fica fora do caminho principal
    size_t pos_cbnz;
    uint32_t alvo;
    uint32_t pend;
    bool espera = false;   // volta de um laço de espera
    bool limite = false;   // SaiLimite: a fatia acabou, sai direto
};

class Gerador {
public:
    Gerador(const Bloco& b, const ConfigGerador& cfg, CodigoGerado& s)
        : b_(b), cfg_(cfg), s_(s), e_(s.codigo) {}

    bool gerar(std::string* erro);

private:
    const Bloco& b_;
    const ConfigGerador& cfg_;
    CodigoGerado& s_;
    Emissor e_;
    std::vector<Val> val_;
    std::vector<int32_t> ultimo_uso_;
    std::vector<uint32_t> prox_chamada_;
    std::vector<std::vector<uint32_t>> morre_em_;
    int ocupante_[32], ocupante_f_[32];
    std::vector<uint8_t> classe_f_;  // S5: 1 = o valor mora em registrador de ponto flutuante
    uint32_t pend_ = 0;
    std::vector<Lento> lentos_;
    std::vector<SaidaFora> foras_;

    // D-251 e D-253: conta que só existe dentro da instrução que a usa (comparação + desvio, deslocamento + soma): não gera nada
    // no lugar dela, e os operandos vivem até lá.
    std::vector<uint8_t> adiada_;
    // D-252: as flags da CPU ainda são as da conta (ou da comparação) `flags_de_`, desde a posição flags_pos_.
    int32_t flags_de_ = -1;
    size_t flags_pos_ = 0;
    int flags_cond_ = 0;   // da comparação: a condição que vale 1
    size_t pos_reg_ = SIZE_MAX;   // D-254: posição do último ldr/str de registrador do console, para juntar o próximo
    size_t fim_principal_ = 0;    // com cfg_.contar: onde acaba o que roda no fim do bloco

    static bool mexe_nas_flags(uint32_t x) {   // na dúvida, sim (os caminhos lentos voltam com as flags perdidas)
        const uint32_t c = x >> 24 & 0x1F;
        if (c == 0x11 || c == 0x0B) return x >> 29 & 1;
        if (c == 0x12 || c == 0x0A) return (x >> 29 & 3) == 3 && (c == 0x0A || !(x >> 23 & 1));
        if (c == 0x13 || c == 0x1B) return false;                                        // ubfm, extr, mul
        if (c == 0x1A) return (x & 0x1FE00000u) != 0x1A800000u && (x & 0x5FE00000u) != 0x1AC00000u;   // csel/cset e lslv
        if ((x & 0x3B000000u) == 0x39000000u) return false;                               // ldr/str com deslocamento fixo
        if ((x & 0x3F800000u) == 0x29000000u) return false;                               // ldp/stp
        if ((x & 0x7F000000u) == 0x35000000u || (x & 0x7F000000u) == 0x34000000u) return x >> 31;   // cbz/cbnz w: saída do bloco
        return true;
    }
    bool flags_vivas(uint32_t v) {
        if (flags_de_ != (int32_t)v || e_.pos() - flags_pos_ > 24) return false;
        for (size_t p = flags_pos_; p < e_.pos(); p++)
            if (mexe_nas_flags(e_.ler(p))) return false;
        return true;
    }
    void marcar_flags(uint32_t v, int cond = 0) { flags_de_ = (int32_t)v, flags_pos_ = e_.pos(), flags_cond_ = cond; }

    uint32_t slot(uint32_t v) const { return 4 * v; }
    std::vector<uint16_t> slot_v_;  // S6: ordem de cada valor V128, na segunda área de 16 KB da pilha
    uint32_t nvet_ = 0;
    uint32_t slotv(uint32_t v) const { return 16384 + 16u * slot_v_[v]; }
    int operando_v(uint32_t v, int rascunho) {
        const Val& x = val_[v];
        if (x.loc == Loc::RegV) return x.reg;
        e_.ldr_q(rascunho, 31, slotv(v));
        return rascunho;
    }
    int destino_v(uint32_t i) { return val_[i].loc == Loc::RegV ? val_[i].reg : 3; }
    void guardar_v(uint32_t i, int r) {
        if (val_[i].loc == Loc::PilhaV) e_.str_q(r, 31, slotv(i));
        else if (val_[i].loc == Loc::RegV) e_.mov_v(val_[i].reg, r);
    }
    bool chamador_salva(int r) const { return r >= 9 && r <= 15; }

    int operando(uint32_t v, int rascunho) {
        const Val& x = val_[v];
        switch (x.loc) {
            case Loc::Reg: return x.reg;
            case Loc::RegF: e_.fmov_ws(rascunho, x.reg); return rascunho;
            case Loc::Constante:
                if (x.k == 0) return 31;  // wzr (só vale como registrador de origem)
                e_.mov_imm(rascunho, x.k);
                return rascunho;
            case Loc::Pilha: e_.ldr_w(rascunho, 31, slot(v)); return rascunho;
            default: return rascunho;
        }
    }
    int operando_f(uint32_t v, int rascunho) {
        const Val& x = val_[v];
        switch (x.loc) {
            case Loc::RegF: return x.reg;
            case Loc::Pilha: e_.ldr_s(rascunho, 31, slot(v)); return rascunho;
            default: e_.fmov_sw(rascunho, operando(v, 2)); return rascunho;
        }
    }
    // Operando que precisa ser registrador de verdade (não wzr: ex. base de lsr/ubfm aceita wzr? sim;
    // mas em instruções com Rn=31 = sp, como add imediato, não).
    int operando_rn(uint32_t v, int rascunho) {
        int r = operando(v, rascunho);
        if (r == 31) {
            e_.mov_imm(rascunho, 0);
            return rascunho;
        }
        return r;
    }
    int destino(uint32_t i) { return val_[i].loc == Loc::Reg ? val_[i].reg : kRascunhoDestino; }
    void guardar(uint32_t i, int r) {
        if (val_[i].loc == Loc::Pilha) e_.str_w(r, 31, slot(i));
        else if (val_[i].loc == Loc::Reg && val_[i].reg != r) e_.mov(val_[i].reg, r);
        else if (val_[i].loc == Loc::RegF) e_.fmov_sw(val_[i].reg, r);
    }
    int destino_f(uint32_t i) { return val_[i].loc == Loc::RegF ? val_[i].reg : 3; }
    void guardar_f(uint32_t i, int s) {
        if (val_[i].loc == Loc::Pilha) e_.str_s(s, 31, slot(i));
        else if (val_[i].loc == Loc::RegF) e_.fmov_ss(val_[i].reg, s);
        else if (val_[i].loc == Loc::Reg) e_.fmov_ws(val_[i].reg, s);
    }
    void alocar(uint32_t i) {
        if (ultimo_uso_[i] < 0) { val_[i].loc = Loc::Nenhum; return; }
        const bool cruza = prox_chamada_[i] < (uint32_t)ultimo_uso_[i];
        if (info(b_.insts[i].op).tipo == Tipo::V128) {
            // v8–v15 só guardam a metade de baixo numa chamada: o que cruza uma vai para v16–v31 e é salvo inteiro.
            auto tenta_v = [&](const auto& lista) {
                for (int r : lista)
                    if (ocupante_f_[r] < 0) {
                        ocupante_f_[r] = (int)i;
                        val_[i].loc = Loc::RegV;
                        val_[i].reg = r;
                        return true;
                    }
                return false;
            };
            // Quem acumula fica no mesmo registrador, se o valor de antes morre aqui (poupa um mov).
            const Inst& in = b_.insts[i];
            const uint32_t de = in.op == Op::VMacLS ? in.c : in.op == Op::VSomaSar || in.op == Op::VSomaShr || in.op == Op::VPoe ? in.a : UINT32_MAX;
            if (de != UINT32_MAX && val_[de].loc == Loc::RegV && ocupante_f_[val_[de].reg] < 0 && (!cruza || val_[de].reg >= 16)) {
                ocupante_f_[val_[de].reg] = (int)i;
                val_[i].loc = Loc::RegV, val_[i].reg = val_[de].reg;
                return;
            }
            if (!tenta_v(kFpLivres) && !(!cruza && tenta_v(kFpSalvos))) val_[i].loc = Loc::PilhaV;
            return;
        }
        if (classe_f_[i]) {
            auto tenta_f = [&](const auto& lista) {
                for (int r : lista)
                    if (ocupante_f_[r] < 0) {
                        ocupante_f_[r] = (int)i;
                        val_[i].loc = Loc::RegF;
                        val_[i].reg = r;
                        return true;
                    }
                return false;
            };
            if (!(cruza ? (tenta_f(kFpSalvos) || tenta_f(kFpLivres)) : (tenta_f(kFpLivres) || tenta_f(kFpSalvos))))
                val_[i].loc = Loc::Pilha;
            return;
        }
        auto tenta = [&](const int* lista, size_t n) {
            for (size_t k = 0; k < n; k++)
                if (ocupante_[lista[k]] < 0 && !((cfg_.fora_da_ram || cfg_.local) && lista[k] == kRegRam)) {
                    ocupante_[lista[k]] = (int)i;
                    val_[i].loc = Loc::Reg;
                    val_[i].reg = lista[k];
                    return true;
                }
            return false;
        };
        const size_t nc = sizeof kRegsCalleeSalvos / sizeof(int), nk = sizeof kRegsChamadorSalva / sizeof(int);
        if (cruza ? (tenta(kRegsCalleeSalvos, nc) || tenta(kRegsChamadorSalva, nk))
                  : (tenta(kRegsChamadorSalva, nk) || tenta(kRegsCalleeSalvos, nc)))
            return;
        val_[i].loc = Loc::Pilha;
    }
    std::vector<Salvo> vivos_chamador(uint32_t exceto) {
        std::vector<Salvo> v;
        for (int r : kRegsChamadorSalva)
            if (ocupante_[r] >= 0 && (uint32_t)ocupante_[r] != exceto) v.push_back({r, (uint32_t)ocupante_[r]});
        if (cfg_.fp)
            for (int r : kFpLivres)
                if (ocupante_f_[r] >= 0 && (uint32_t)ocupante_f_[r] != exceto) v.push_back({r, (uint32_t)ocupante_f_[r], (uint8_t)(val_[ocupante_f_[r]].loc == Loc::RegV ? 2 : 1)});
        return v;
    }
    void salvar(const std::vector<Salvo>& s) { for (auto& x : s) x.fp == 2 ? e_.str_q(x.reg, 31, slotv(x.valor)) : x.fp ? e_.str_s(x.reg, 31, slot(x.valor)) : e_.str_w(x.reg, 31, slot(x.valor)); }
    void restaurar(const std::vector<Salvo>& s) { for (auto& x : s) x.fp == 2 ? e_.ldr_q(x.reg, 31, slotv(x.valor)) : x.fp ? e_.ldr_s(x.reg, 31, slot(x.valor)) : e_.ldr_w(x.reg, 31, slot(x.valor)); }
    void gravar_ciclos(uint32_t pend) {
        if (pend) {
            e_.add_imm(16, 21, pend);
            e_.str_w(16, 19, kOffCiclos);
        } else {
            e_.str_w(21, 19, kOffCiclos);
        }
    }
    void reler_ciclos(uint32_t pend) {
        e_.ldr_w(21, 19, kOffCiclos);
        if (pend) e_.sub_imm(21, 21, pend);
    }
    void flush_ciclos() {
        if (pend_) e_.add_imm(21, 21, pend_);
        pend_ = 0;
    }
    void ponto_de_ligacao(uint32_t alvo) {
        e_.ldr_w(16, 19, kOffLimite);
        e_.cmp(21, 16);
        e_.w(0x54000000u | (2u << 5) | PL);  // b.pl +2 (pula o site)
        fim_principal_ = e_.pos() + 1;
        s_.sites.push_back({alvo, (uint32_t)(e_.pos() * 4)});
        e_.w(0x14000001u);  // b +1 (o executor remenda para o bloco de destino)
        e_.mov_imm(0, alvo);
        e_.ldr_x(16, 19, kOffSaida);
        e_.br(16);
    }
    // Volta de um laço de espera: com a volta limpa, os ciclos pulam para o fim da fatia. Nenhum valor do bloco vive depois.
    void pular() {
        e_.ldr_w(16, 19, kOffEsperaViva);
        const size_t p = e_.pos();
        e_.w(0x34000000u | 16u);  // cbz w16, sem salto
        e_.str_w(21, 19, kOffCiclos);
        e_.w(0xAA1303E0u);  // mov x0, x19
        e_.ldr_x(16, 19, kOffPular);
        e_.blr(16);
        e_.ldr_w(21, 19, kOffCiclos);
        e_.ligar(p, e_.pos());
    }
    // D-255: quantos bits de baixo do valor são zero com certeza.
    int zeros(uint32_t v, int prof = 4) const {
        const Inst& in = b_.insts[v];
        if (in.op == Op::Const) return in.a ? __builtin_ctz(in.a) : 32;
        if (!prof) return 0;
        switch (in.op) {
            case Op::E: return std::max(zeros(in.a, prof - 1), zeros(in.b, prof - 1));
            case Op::Soma: case Op::Sub: case Op::Ou: case Op::Xou: return std::min(zeros(in.a, prof - 1), zeros(in.b, prof - 1));
            case Op::Shl: return b_.insts[in.b].op == Op::Const ? std::min(32, zeros(in.a, prof - 1) + (int)(b_.insts[in.b].a & 31)) : 0;
            default: return 0;
        }
    }
    bool mascara_baixa() const { return !(cfg_.mascara_end & (cfg_.mascara_end + 1)); }
    // D-256. Registrador com o endereço: ele mesmo quando a máscara são só os bits de baixo (a página, o alinhamento e o deslocamento
    // saem direto dele, e o caminho lento mascara), ou w1 já mascarado.
    int endereco(uint32_t v) {
        if (mascara_baixa()) return operando_rn(v, 1);
        endereco_mascarado(v);
        return 1;
    }
    void mascarar(int r) {   // w1 = r & mascara_end
        uint32_t campos;
        if (cfg_.mascara_end == 0xFFFFFFFFu) e_.mov(1, r);
        else if (imediato_logico32(cfg_.mascara_end, campos)) e_.logico_imm(0x12000000u, 1, r, campos);
        else if (r != 1) e_.mov(1, r);   // (veio de endereco_mascarado)
    }
    void indice_da_pagina(int r) {
        const uint32_t bits = 32 - (uint32_t)__builtin_clz(cfg_.mascara_end);
        if (mascara_baixa()) e_.ubfx(16, r, cfg_.bits_pagina, bits - cfg_.bits_pagina);
        else e_.ubfm(16, r, cfg_.bits_pagina, 31);
    }
    void marcar_adiadas();
    void flags_da_conta(const Inst& mae, int d);
    int condicao(uint32_t v);
    void reg_console(bool escrita, int r, uint32_t idx, size_t antes);
    bool acesso_constante(uint32_t i, const Inst& in);
    void endereco_mascarado(uint32_t v) {  // w1 = v & mascara_end
        const Val& x = val_[v];
        if (x.loc == Loc::Constante) {
            e_.mov_imm(1, x.k & cfg_.mascara_end);
            return;
        }
        const int r = operando(v, 1);
        uint32_t campos;
        if (cfg_.mascara_end == 0xFFFFFFFFu) e_.mov(1, r);
        else if (imediato_logico32(cfg_.mascara_end, campos)) e_.logico_imm(0x12000000u, 1, r, campos);
        else {
            e_.mov_imm(16, cfg_.mascara_end);
            e_.rrr(0x0A000000u, 1, r, 16);
        }
    }
    void chamada(uint32_t off_fn, uint32_t i, int nargs, uint32_t a, uint32_t b, uint32_t c_imm, bool tem_c);
    bool alu(uint32_t i, const Inst& in);
    bool fpu(uint32_t i, const Inst& in);
    void prender_v(int d, int a, bool q);
    void vetor_mem(uint32_t i, const Inst& in);
    void memoria_local(uint32_t i, const Inst& in);
    bool acumular(uint32_t i, const Inst& in, uint32_t acc, uint32_t x, uint32_t y, uint32_t base);
    bool vetor(uint32_t i, const Inst& in);
    void classificar();
};

void Gerador::chamada(uint32_t off_fn, uint32_t i, int nargs, uint32_t a, uint32_t b, uint32_t c_imm, bool tem_c) {
    // x0 = ctx; w1 = a (valor); w2 = b (valor) se nargs >= 2; w3 = c_imm (ou w2 = c_imm se nargs == 1).
    const auto salvos = vivos_chamador(i);
    if (nargs >= 1) { int r = operando(a, 1); e_.mov(1, r == 31 ? 31 : r); if (r == 31) e_.mov_imm(1, 0); }
    if (nargs >= 2) { int r = operando(b, 2); if (r == 31) e_.mov_imm(2, 0); else e_.mov(2, r); }
    if (tem_c) e_.mov_imm(nargs >= 2 ? 3 : 2, c_imm);
    const Op op = b_.insts[i].op;
    if ((op == Op::Ler || op == Op::Esc) && cfg_.mascara_end != 0xFFFFFFFFu) {  // o endereço, como no interpretador
        uint32_t campos = 0;
        if (imediato_logico32(cfg_.mascara_end, campos)) {
            e_.logico_imm(0x12000000u, 1, 1, campos);
        } else {
            e_.mov_imm(16, cfg_.mascara_end);
            e_.rrr(0x0A000000u, 1, 1, 16);  // and w1, w1, w16
        }
    }
    if (b_.insts[i].op == Op::Esc && b_.insts[i].larg < 32) {  // o valor vai na largura da escrita
        uint32_t campos = 0;
        imediato_logico32((1u << b_.insts[i].larg) - 1, campos);
        e_.logico_imm(0x12000000u, 2, 2, campos);
    }
    salvar(salvos);
    gravar_ciclos(pend_);
    e_.w(0xAA1303E0u);  // mov x0, x19
    e_.ldr_x(16, 19, off_fn);
    e_.blr(16);
    reler_ciclos(pend_);
    if (val_[i].loc != Loc::Nenhum && info(b_.insts[i].op).tipo == Tipo::I32) guardar(i, 0);
    restaurar(salvos);
}

bool eh_fp(Op op) { return (op >= Op::FSoma && op <= Op::FParaInt && op != Op::FDeInt) || op == Op::FPrende; }  // operandos em float

// O que fica em registrador de ponto flutuante: resultado de conta e registrador do console só usado em conta.
void Gerador::classificar() {
    const uint32_t n = (uint32_t)b_.insts.size();
    classe_f_.assign(n, 0);
    if (!cfg_.fp) return;
    std::vector<uint8_t> uso(n, 0);  // 1 = usado numa conta, 2 = usado fora dela
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = b_.insts[i];
        const uint32_t ops[3] = {in.a, in.b, in.c};
        const uint8_t u = eh_fp(in.op) ? 1 : in.op == Op::EscReg ? 0 : 2;
        for (int k = 0; k < info(in.op).operandos; k++) uso[ops[k]] |= u;
    }
    for (uint32_t i = 0; i < n; i++) {
        const Op op = b_.insts[i].op;
        if ((op >= Op::FSoma && op <= Op::FMulSoma) || op == Op::FDeInt || op == Op::FPrende) classe_f_[i] = 1;
        else if (op == Op::LerReg && uso[i] == 1) classe_f_[i] = 1;
    }
}

bool Gerador::fpu(uint32_t i, const Inst& in) {
    switch (in.op) {
        case Op::FSoma: case Op::FSub: case Op::FMul: case Op::FDiv: {
            const uint32_t base = in.op == Op::FSoma ? 0x1E202800u : in.op == Op::FSub ? 0x1E203800u
                                  : in.op == Op::FMul ? 0x1E200800u : 0x1E201800u;
            const int a = operando_f(in.a, 0), b = operando_f(in.b, 1), d = destino_f(i);
            e_.rrr(base, d, a, b);
            guardar_f(i, d);
            return true;
        }
        case Op::FRaiz: {
            const int a = operando_f(in.a, 0), d = destino_f(i);
            e_.w(0x1E21C000u | (a << 5) | d);
            guardar_f(i, d);
            return true;
        }
        case Op::FMulSoma: {
            const int a = operando_f(in.a, 0), b = operando_f(in.b, 1), c = operando_f(in.c, 2), d = destino_f(i);
            e_.w(0x1F000000u | (b << 16) | (c << 10) | (a << 5) | d);  // fmadd
            guardar_f(i, d);
            return true;
        }
        case Op::FMenor: case Op::FMenorIg: case Op::FIgual: {
            const int a = operando_f(in.a, 0), b = operando_f(in.b, 1), d = destino(i);
            e_.w(0x1E202000u | (b << 16) | (a << 5));  // fcmp
            e_.cset(d, in.op == Op::FMenor ? MI : in.op == Op::FMenorIg ? LS : EQ);
            guardar(i, d);
            return true;
        }
        case Op::FDeInt: {
            const int a = operando(in.a, 2), d = destino_f(i);
            e_.w(0x1E220000u | (a << 5) | d);  // scvtf
            guardar_f(i, d);
            return true;
        }
        case Op::FParaInt: {
            int a = operando_f(in.a, 0);
            const int d = destino(i);
            if (in.aux == 4) e_.w(0x1E27C000u | (a << 5) | 0), a = 0;  // frinti: o modo de agora
            static constexpr uint32_t base[5] = {0x1E200000u, 0x1E380000u, 0x1E280000u, 0x1E300000u, 0x1E380000u};
            e_.w(base[in.aux] | (a << 5) | d);  // fcvt{n,z,p,m,z}s
            guardar(i, d);
            return true;
        }
        case Op::FModo: {
            const int r = operando(in.a, 2);
            e_.str_w(r, 19, kOffFpModo);
            if (val_[in.a].loc == Loc::Constante) {
                e_.mov_imm(16, fpcr_do_modo(val_[in.a].k));
            } else {  // como fpcr_do_modo: RMode sai da tabela {0, 3, 1, 2} (0x9C, 2 bits cada)
                e_.w(0x53000000u | (31u << 16) | (1u << 10) | ((uint32_t)r << 5) | 16u);   // ubfiz w16, wr, #1, #2
                e_.mov_imm(17, 0x9C);
                e_.rrr(0x1AC02400u, 16, 17, 16);                                          // lsr w16, w17, w16
                e_.ubfm(16, 16, 0, 1);                                                    // and #3
                e_.ubfx(17, r, 2, 1);
                e_.w(0x2A000000u | (17u << 16) | (2u << 10) | (16u << 5) | 16u);          // orr w16, w16, w17, lsl #2
                e_.ubfm(16, 16, 10, 9);                                                   // lsl w16, w16, #22
                e_.w(0x32000000u | (7u << 16) | (16u << 5) | 16u);                        // orr w16, w16, #1<<25
            }
            e_.w(0xD51B4410u);  // msr fpcr, x16
            return true;
        }
        case Op::FPrende: {
            const int a = operando_f(in.a, 0), d = destino_f(i);
            prender_v(d, a, false);
            guardar_f(i, d);
            return true;
        }
        default: return false;
    }
}

// Expoente 255 vira o maior finito, com o sinal: min sem sinal com FF7FFFFF e min com sinal com 7F7FFFFF.
void Gerador::prender_v(int d, int a, bool q) {
    const uint32_t c = q ? 0 : 0x40000000u;  // Q
    e_.w(0x6F044400u - c + 2);                      // mvni v2, #0x80, lsl 16
    e_.v3(0x6EA06C00u - c, d, a, 2);                // umin
    e_.w(0x6F047400u - c + 2);                      // bic v2, #0x80, lsl 24
    e_.v3(0x4EA06C00u - c, d, d, 2);                // smin
}

// Memória local (D-416): endereço & máscara, e a leitura ou escrita direta de qualquer alinhamento; só o acesso que passa do fim
// (ou a escrita, no modo de comparação) vai pelo caminho lento.
void Gerador::memoria_local(uint32_t i, const Inst& in) {
    const bool vet = eh_vetor(in.op), esc = in.op == Op::Esc || in.op == Op::VEsc;
    const uint32_t nb = in.larg / 8u;
    const Val& ve = val_[in.a];
    const bool fixo = ve.loc == Loc::Constante;
    const uint32_t k = fixo ? ve.k & cfg_.mascara_ram : 0;
    const bool cabe = fixo ? k + nb <= cfg_.mascara_ram + 1 : zeros(in.a) >= __builtin_ctz(nb);
    int rv;
    if (vet) rv = esc ? operando_v(in.b, 1) : destino_v(i);
    else rv = esc ? operando(in.b, 3) : destino(i);
    uint32_t campos = 0;
    imediato_logico32(cfg_.mascara_ram, campos);
    if (fixo) e_.mov_imm(17, k);
    else e_.logico_imm(0x12000000u, 17, operando(in.a, 2), campos);
    Lento l;
    l.pos_cbz = SIZE_MAX;
    const bool direto = !esc || cfg_.local_livre, sempre = direto && cabe;
    if (!direto || (fixo && !cabe)) l.pos_cbz = e_.pos(), e_.w(0x14000000u);
    else if (!cabe) {
        const uint32_t lim = cfg_.mascara_ram + 1 - nb;
        if (lim < 4096) e_.cmp_imm(17, lim);
        else e_.mov_imm(16, lim), e_.cmp(17, 16);
        l.pos_cbz = e_.pos();
        e_.w(0x54000000u | 8u);   // b.hi
    }
    if (direto && !(fixo && !cabe)) {
        const uint32_t reg = (17u << 16) | ((uint32_t)kRegRam << 5);
        if (vet) e_.w((esc ? (nb == 16 ? 0x3CA06800u : 0xFC206800u) : (nb == 16 ? 0x3CE06800u : 0xFC606800u)) | reg | (uint32_t)rv);
        else {
            const uint32_t tam = nb == 1 ? 0x38000000u : nb == 2 ? 0x78000000u : 0xB8000000u, vira = nb == 2 ? 0x5AC00400u : 0x5AC00800u;
            int r = rv;
            if (esc && cfg_.grande_endian && nb > 1 && r != 31) e_.w(vira | ((uint32_t)r << 5) | 5u), r = 5;
            e_.w(tam | (esc ? 0x00206800u : 0x00606800u) | reg | (uint32_t)r);
            if (!esc && cfg_.grande_endian && nb > 1) e_.w(vira | ((uint32_t)r << 5) | (uint32_t)r);
        }
        if (!esc) {
            if (vet) guardar_v(i, rv);
            else if (val_[i].loc != Loc::Reg) guardar(i, rv);
        }
    }
    if (sempre) return;
    l.local = true;
    l.escrita = esc, l.larg = in.larg, l.pos_alinh = SIZE_MAX;
    l.pos_volta = e_.pos();
    l.salvos = vivos_chamador(i);
    l.destino = val_[i];
    l.indice = i;
    l.reg_valor = rv;
    l.pend = pend_;
    lentos_.push_back(std::move(l));
}

// d = acc com a conta `base` (que soma no próprio destino) de x e y.
bool Gerador::acumular(uint32_t i, const Inst&, uint32_t acc, uint32_t x, uint32_t y, uint32_t base) {
    const int a = operando_v(acc, 3), n = operando_v(x, 0), m = y == UINT32_MAX ? 0 : operando_v(y, 1), d = destino_v(i);
    const int r = d == a || (d != n && d != m) ? d : 3;
    e_.mov_v(r, a);
    if (y == UINT32_MAX) e_.v2(base, r, n);
    else e_.v3(base, r, n, m);
    if (r != d) e_.mov_v(d, r);
    guardar_v(i, d);
    return true;
}

void Gerador::vetor_mem(uint32_t i, const Inst& in) {
    if (in.aux) return memoria_local(i, in);
    const bool esc = in.op == Op::VEsc, q = in.larg == 128;
    endereco_mascarado(in.a);
    const int rv = esc ? operando_v(in.b, 1) : destino_v(i);
    Lento l;
    l.escrita = esc, l.larg = in.larg, l.pos_alinh = SIZE_MAX;
    uint32_t campos = 0;
    if (cfg_.fora_da_ram && !esc) {
        imediato_logico32(cfg_.fora_da_ram, campos);
        e_.w(0x7200001Fu | (campos << 10) | (1u << 5));  // tst w1, #fora
        l.pos_ram = e_.pos();
        e_.w(0x54000000u | NE);
        imediato_logico32(cfg_.mascara_ram & ~(in.larg / 8u - 1), campos);
        e_.logico_imm(0x12000000u, 17, 1, campos);
        e_.w((q ? 0x3CE06800u : 0xFC606800u) | (17u << 16) | ((uint32_t)kRegRam << 5) | (uint32_t)rv);
        l.pos_cbz = SIZE_MAX;
    } else {
        e_.ubfm(16, 1, cfg_.bits_pagina, 31);
        e_.w(0xF8607800u | (16u << 16) | ((esc ? 22u : 20u) << 5) | 16u);
        l.pos_cbz = e_.pos();
        e_.w(0xB4000000u | 16u);
        imediato_logico32(((1u << cfg_.bits_pagina) - 1) & ~(in.larg / 8u - 1), campos);
        e_.logico_imm(0x12000000u, 17, 1, campos);
        e_.w((esc ? (q ? 0x3CA06800u : 0xFC206800u) : (q ? 0x3CE06800u : 0xFC606800u)) | (17u << 16) | (16u << 5) | (uint32_t)rv);
    }
    if (!esc) guardar_v(i, rv);
    l.pos_volta = e_.pos();
    l.salvos = vivos_chamador(i);
    l.destino = val_[i];
    l.indice = i;
    l.reg_valor = rv;
    l.pend = pend_;
    lentos_.push_back(std::move(l));
}

bool Gerador::vetor(uint32_t i, const Inst& in) {
    if (!cfg_.fp) return false;
    const uint32_t t = in.larg == 8 ? 0 : in.larg == 16 ? 1 : in.larg == 32 ? 2 : 3, sz = t << 22;
    const auto tres = [&](uint32_t base) {
        const int a = operando_v(in.a, 0), b = operando_v(in.b, 1), d = destino_v(i);
        e_.v3(base, d, a, b);
        guardar_v(i, d);
        return true;
    };
    const auto dois = [&](uint32_t base) {
        const int a = operando_v(in.a, 0), d = destino_v(i);
        e_.v2(base, d, a);
        guardar_v(i, d);
        return true;
    };
    switch (in.op) {
        case Op::VLerReg: { const int d = destino_v(i); e_.ldr_q(d, 19, 4u * in.aux); guardar_v(i, d); return true; }
        case Op::VEscReg: { const int a = operando_v(in.a, 0); in.larg == 128 ? e_.str_q(a, 19, 4u * in.aux) : e_.str_d(a, 19, 4u * in.aux); return true; }
        case Op::VLer: case Op::VEsc: vetor_mem(i, in); return true;
        case Op::VSplat: {
            const int d = destino_v(i);
            if (val_[in.a].loc == Loc::Constante && val_[in.a].k == 0) e_.w(0x6F00E400u | (uint32_t)d);
            else e_.v2(0x4E000C00u | (1u << t) << 16, d, operando(in.a, 2));
            guardar_v(i, d);
            return true;
        }
        case Op::VTira: {
            const int a = operando_v(in.a, 0), d = destino(i);
            e_.v2(0x0E003C00u | ((in.aux * 2u + 1) << t) << 16, d, a);
            guardar(i, d);
            return true;
        }
        case Op::VPoe: {
            const int a = operando_v(in.a, 3), b = operando(in.b, 2), d = destino_v(i);   // (o destino pode ser o próprio a)
            e_.mov_v(d, a);
            e_.v2(0x4E001C00u | (in.larg == 16 ? in.aux * 4u + 2 : in.aux * 8u + 4) << 16, d, b);
            guardar_v(i, d);
            return true;
        }
        case Op::VE: return tres(0x4E201C00u);
        case Op::VOu: return tres(0x4EA01C00u);
        case Op::VXou: return tres(0x6E201C00u);
        case Op::VNao: return dois(0x6E205800u);
        case Op::VSel: {
            const int m = operando_v(in.a, 0), b = operando_v(in.b, 1), c = operando_v(in.c, 2), d = destino_v(i);
            if (d == c) e_.v3(0x6EA01C00u, d, b, m);        // bit
            else if (d == b) e_.v3(0x6EE01C00u, d, c, m);   // bif
            else {
                const int r = d == m || (d != b && d != c) ? d : 3;
                e_.mov_v(r, m);
                e_.v3(0x6E601C00u, r, b, c);  // bsl
                e_.mov_v(d, r);
            }
            guardar_v(i, d);
            return true;
        }
        case Op::VMescla: {
            const int a = operando_v(in.a, 0), b = operando_v(in.b, 1), d = destino_v(i);
            const int n = (in.aux & 1) + (in.aux >> 1 & 1) + (in.aux >> 2 & 1) + (in.aux >> 3 & 1);
            const bool de_b = n > 2;
            e_.mov_v(3, de_b ? b : a);
            for (int k = 0; k < 4; k++)
                if ((in.aux >> k & 1) != (unsigned)de_b) e_.v_ins(3, k, de_b ? a : b, k, 4);
            e_.mov_v(d, 3);
            guardar_v(i, d);
            return true;
        }
        case Op::VSoma: return tres(0x4E208400u | sz);
        case Op::VSub: return tres(0x6E208400u | sz);
        case Op::VSomaSS: return tres(0x4E200C00u | sz);
        case Op::VSomaSU: return tres(0x6E200C00u | sz);
        case Op::VSubSS: return tres(0x4E202C00u | sz);
        case Op::VSubSU: return tres(0x6E202C00u | sz);
        case Op::VIgual: return tres(0x6E208C00u | sz);
        case Op::VMaiorS: return tres(0x4E203400u | sz);
        case Op::VMaxS: return tres(0x4E206400u | sz);
        case Op::VMinS: return tres(0x4E206C00u | sz);
        case Op::VAbsSS: return dois(0x4E207800u | sz);
        case Op::VShl: return dois(0x4F005400u | (in.larg + in.aux) << 16);
        case Op::VShr: case Op::VSar:
            if (!in.aux) return dois(0x4EA01C00u | (uint32_t)operando_v(in.a, 0) << 16);  // mov
            return dois((in.op == Op::VShr ? 0x6F000400u : 0x4F000400u) | (2u * in.larg - in.aux) << 16);
        case Op::VZip1: return tres(0x4E003800u | sz);
        case Op::VZip2: return tres(0x4E007800u | sz);
        case Op::VUzp1: return tres(0x4E001800u | sz);
        case Op::VUzp2: return tres(0x4E005800u | sz);
        case Op::VPerm: {
            const int a = operando_v(in.a, 0), d = destino_v(i);
            const uint32_t p = in.aux & 255, k0 = p & 3;
            if (p == k0 * 0x55) e_.v2(0x4E000400u | (k0 * 8 + 4) << 16, d, a);  // dup
            else if (p == 0xB1) e_.v2(0x4EA00800u, d, a);                       // rev64 .4s
            else if (p == 0x4E) e_.v3(0x6E004000u, d, a, a);                    // ext #8
            else {
                e_.mov_v(3, a);
                for (int k = 0; k < 4; k++)
                    if ((int)(p >> 2 * k & 3) != k) e_.v_ins(3, k, a, (int)(p >> 2 * k & 3), 4);
                e_.mov_v(d, 3);
            }
            guardar_v(i, d);
            return true;
        }
        case Op::VPermH: {
            const int a = operando_v(in.a, 0), d = destino_v(i);
            if ((in.aux & 255) == 0x1B) e_.v2(0x4E600800u, d, a);  // rev64 .8h
            else {
                e_.mov_v(3, a);
                for (int k = 0; k < 8; k++) {
                    const int o = (k & 4) + (in.aux >> 2 * (k & 3) & 3);
                    if (o != k) e_.v_ins(3, k, a, o, 2);
                }
                e_.mov_v(d, 3);
            }
            guardar_v(i, d);
            return true;
        }
        case Op::VFSoma: return tres(0x4E20D400u);
        case Op::VFSub: return tres(0x4EA0D400u);
        case Op::VFMul: return tres(0x6E20DC00u);
        case Op::VFPrende: {
            const int a = operando_v(in.a, 0), d = destino_v(i);
            prender_v(d, a, true);
            guardar_v(i, d);
            return true;
        }
        case Op::VFMax: case Op::VFMin: {
            const int a = operando_v(in.a, 0), b = operando_v(in.b, 1), d = destino_v(i);
            const uint32_t smax = 0x4EA06400u, smin = 0x4EA06C00u;
            const bool mx = in.op == Op::VFMax;
            e_.v3(0x4E201C00u, 3, a, b);          // and v3: os dois negativos
            e_.v2(0x4F210400u, 3, 3);             // sshr v3, #31
            e_.v3(mx ? smin : smax, 2, a, b);
            e_.v3(mx ? smax : smin, 0, a, b);     // (a já foi lido; se estava em v0, não faz mais falta)
            e_.v3(0x6E601C00u, 3, 2, 0);          // bsl
            e_.mov_v(d, 3);
            guardar_v(i, d);
            return true;
        }
        case Op::VFDeInt: return dois(0x4E21D800u);
        case Op::VFParaInt: return dois(0x4EA1B800u);
        // RSP (D-416). Metade de cima: o bit Q (a forma "2" da instrução).
        case Op::VMul: return tres(0x4E209C00u | sz);
        case Op::VMulLS: return tres(0x0E60C000u | (uint32_t)in.aux << 30);
        case Op::VMulLU: return tres(0x2E60C000u | (uint32_t)in.aux << 30);
        case Op::VMacLS: return acumular(i, in, in.c, in.a, in.b, 0x0E608000u | (uint32_t)in.aux << 30);
        case Op::VAlargS: return dois(0x0F10A400u | (uint32_t)in.aux << 30);
        case Op::VAlargU: return dois(0x2F10A400u | (uint32_t)in.aux << 30);
        case Op::VSomaLU: return tres(0x2E601000u | (uint32_t)in.aux << 30);   // uaddw
        case Op::VSubLS: return tres(0x0E603000u | (uint32_t)in.aux << 30);    // ssubw
        case Op::VSomaSar: return acumular(i, in, in.a, in.b, UINT32_MAX, 0x4F001400u | (64u - in.aux) << 16);   // ssra
        case Op::VSomaShr: return acumular(i, in, in.a, in.b, UINT32_MAX, 0x6F001400u | (64u - in.aux) << 16);   // usra
        case Op::VSarArr: return dois(0x4F002400u | (64u - in.aux) << 16);     // srshr
        case Op::VEstreitaSS: {
            const int a = operando_v(in.a, 0), b = operando_v(in.b, 1), d = destino_v(i), r = d == b ? 3 : d;
            e_.v2(0x0E614800u, r, a);      // sqxtn
            e_.v2(0x4E614800u, r, b);      // sqxtn2
            e_.mov_v(d, r);
            guardar_v(i, d);
            return true;
        }
        case Op::VTrocaB: return dois(0x4E201800u);                            // rev16
        case Op::VDup: return dois(0x4E000400u | (in.aux * 4u + 2) << 16);
        case Op::VTrn1: return tres(0x4E002800u | sz);
        case Op::VTrn2: return tres(0x4E006800u | sz);
        case Op::VMaiorU: return tres(0x6E203400u | sz);
        case Op::VJunta: {
            const int d = destino_v(i);
            e_.v2(0x4E010C00u, 2, operando_rn(in.c, 2));   // dup v2.16b
            e_.ldr_q(0, 19, kOffIota);
            e_.v3(0x4E208400u, 2, 2, 0);                   // add: de onde vem cada byte
            const int a = operando_v(in.a, 3), b = operando_v(in.b, 1), r = d == b ? 3 : d;
            e_.mov_v(r, a);
            e_.v3(0x4E001000u, r, b, 2);                   // tbx: fora de 0 a 15 fica o de antes
            e_.mov_v(d, r);
            guardar_v(i, d);
            return true;
        }
        case Op::VMasc16: {
            const int a = operando_v(in.a, 0), d = destino(i);
            e_.ldr_q(3, 19, kOffPesos);
            e_.v3(0x4E201C00u, 3, 3, a);
            e_.v2(0x4E71B800u, 3, 3);                      // addv h3
            e_.v2(0x0E023C00u, d, 3);                      // umov
            guardar(i, d);
            return true;
        }
        case Op::VMascS: case Op::VMascZ: {
            const int a = operando_v(in.a, 0), d = destino(i);
            int s = a;
            if (in.op == Op::VMascZ) {
                e_.v2(0x4F215400u, 3, a);         // shl v3, #1 (sem o sinal)
                e_.v2(0x4EA09800u, 3, 3);         // cmeq v3, #0
                s = 3;
            }
            e_.v2(0x6F210400u, 3, s);             // ushr v3, #31
            e_.v2(0x0E612800u, 3, 3);             // xtn v3.4h
            e_.w(0x9E660000u | (3u << 5) | 16u);  // fmov x16, d3
            // 4 bits em 0, 16, 32 e 48; o produto junta eles em 51, 50, 49 e 48.
            e_.w(0xD2800000u | (1u << 5) | 17u), e_.w(0xF2A00000u | (2u << 5) | 17u), e_.w(0xF2C00000u | (4u << 5) | 17u), e_.w(0xF2E00000u | (8u << 5) | 17u);
            e_.w(0x9B007C00u | (17u << 16) | (16u << 5) | 16u);
            e_.w(0xD370FC00u | (16u << 5) | 16u);  // lsr x16, #48
            e_.w(0x12000C00u | (16u << 5) | (uint32_t)d);            // and #15
            guardar(i, d);
            return true;
        }
        default: return false;
    }
}

void Gerador::marcar_adiadas() {
    const uint32_t n = (uint32_t)b_.insts.size();
    adiada_.assign(n, 0);
    std::vector<uint16_t> usos(n, 0);
    std::vector<uint32_t> quem(n, 0);
    const auto usa = [&](uint32_t v, uint32_t i) { if (usos[v] < 9) usos[v]++; quem[v] = i; };
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = b_.insts[i];
        const uint32_t ops[3] = {in.a, in.b, in.c};
        for (int k = 0; k < info(in.op).operandos; k++) usa(ops[k], i);
        if (info(in.op).pseudo) {
            const Inst& mae = b_.insts[in.a];
            usa(mae.a, i), usa(mae.b, i), usa(mae.c, i);
        }
    }
    const auto eh_k = [&](uint32_t v) { return b_.insts[v].op == Op::Const; };
    std::vector<uint8_t> tem(n, 0);   // quem já recebeu uma conta adiada
    for (uint32_t v = 0; v < n; v++) {
        const Inst& in = b_.insts[v];
        if (usos[v] != 1 || classe_f_[v] || tem[v]) continue;
        const uint32_t j = quem[v];
        const Inst& c = b_.insts[j];
        if (tem[j]) continue;
        bool serve = false;
        uint32_t campos;
        switch (in.op) {
            case Op::Igual: case Op::Dif: case Op::MenorU: case Op::MenorS:
                serve = (c.op == Op::SaiSeK || (c.op == Op::Sel && c.a == v)) && !(eh_k(in.a) && eh_k(in.b));
                break;
            case Op::E:
                serve = c.op == Op::Sel && c.a == v && eh_k(in.b) && !eh_k(in.a) && imediato_logico32(b_.insts[in.b].a, campos);
                break;
            case Op::Shl: case Op::Shr: case Op::Sar: case Op::Ror: case Op::Nao: {
                if (in.op != Op::Nao && (!eh_k(in.b) || !(b_.insts[in.b].a & 31))) break;
                if (eh_k(in.a)) break;
                const bool logica = c.op == Op::E || c.op == Op::Ou || c.op == Op::Xou;
                if (!logica && !((c.op == Op::Soma || c.op == Op::Sub) && in.op != Op::Ror && in.op != Op::Nao)) break;
                if (c.op == Op::Sub && c.b != v) break;
                const uint32_t outro = c.a == v ? c.b : c.a;
                if (!eh_k(outro)) serve = true;
                else if (c.op == Op::E && in.op == Op::Shr) {   // campo de bits
                    const uint32_t m = b_.insts[outro].a;
                    serve = m && !(m & (m + 1));
                }
                break;
            }
            default: break;
        }
        if (serve) adiada_[v] = 1, tem[j] = 1;
    }
}

// SomaF/SubF de 32 bits numa instrução que também deixa C e V certos (d = 31: só as flags).
void Gerador::flags_da_conta(const Inst& mae, int d) {
    const bool soma = mae.op == Op::SomaF;
    const Val& c = val_[mae.c];
    if (c.loc == Loc::Constante && c.k == 0) {
        const Val& b = val_[mae.b];
        if (b.loc == Loc::Constante && b.k < 4096) {
            e_.w((soma ? 0x31000000u : 0x71000000u) | (b.k << 10) | ((uint32_t)operando_rn(mae.a, 2) << 5) | (uint32_t)d);
            return;
        }
        const int ra = operando(mae.a, 2), rb = operando(mae.b, 3);
        e_.rrr(soma ? 0x2B000000u : 0x6B000000u, d, ra, rb);
        return;
    }
    const int ra = operando(mae.a, 2), rb = operando(mae.b, 3), rc = operando_rn(mae.c, 4);
    if (soma) e_.cmp_imm(rc, 1);            // C = carry de entrada
    else e_.cmp(31, rc);                    // C = sem empréstimo de entrada
    e_.rrr(soma ? 0x3A000000u : 0x7A000000u, d, ra, rb);   // adcs / sbcs
}

// Faz a comparação v e devolve a condição que vale 1.
int Gerador::condicao(uint32_t v) {
    const Inst& in = b_.insts[v];
    uint32_t campos;
    if (in.op == Op::E) {
        imediato_logico32(val_[in.b].k, campos);
        e_.w(0x7200001Fu | (campos << 10) | ((uint32_t)operando(in.a, 2) << 5));   // tst
        return NE;
    }
    const bool k = val_[in.b].loc == Loc::Constante;
    if (k && val_[in.b].k == 0 && in.op != Op::MenorU && flags_vivas(in.a)) {
        const Op m = b_.insts[in.a].op;
        if (m == Op::SomaF || m == Op::SubF) return in.op == Op::Igual ? EQ : in.op == Op::Dif ? NE : MI;
    }
    if (k && val_[in.b].k < 4096) e_.cmp_imm(operando_rn(in.a, 2), val_[in.b].k);
    else if (k && (uint32_t)-val_[in.b].k < 4096 && (in.op == Op::Igual || in.op == Op::Dif))
        e_.w(0x3100001Fu | ((uint32_t)-val_[in.b].k << 10) | ((uint32_t)operando_rn(in.a, 2) << 5));   // cmn
    else {
        const int ra = operando(in.a, 2);
        e_.cmp(ra, operando(in.b, 3));
    }
    return in.op == Op::Igual ? EQ : in.op == Op::Dif ? NE : in.op == Op::MenorU ? CC : LT;
}

// ldr/str de um registrador do console; o vizinho lido ou escrito logo antes vira um ldp/stp só. `antes` = a posição antes de
// buscar o operando (a constante ou a pilha), que passa para a frente do par.
void Gerador::reg_console(bool escrita, int r, uint32_t idx, size_t antes) {
    const uint32_t base = escrita ? 0xB9000000u : 0xB9400000u;
    if (pos_reg_ != SIZE_MAX && pos_reg_ + 1 == antes) {
        const uint32_t x = e_.ler(pos_reg_), ant = x >> 10 & 0xFFF;
        const int ra = (int)(x & 31);
        if ((x & 0xFFC003E0u) == (base | 19u << 5) && (ant + 1 == idx || idx + 1 == ant) && std::min(ant, idx) < 64 && (escrita || ra != r)) {
            for (size_t p = antes; p < e_.pos(); p++) e_.por(p - 1, e_.ler(p));
            const int r1 = ant < idx ? ra : r, r2 = ant < idx ? r : ra;
            e_.por(e_.pos() - 1, (escrita ? 0x29000000u : 0x29400000u) | std::min(ant, idx) << 15 | (uint32_t)r2 << 10 | 19u << 5 | (uint32_t)r1);
            pos_reg_ = SIZE_MAX;
            return;
        }
    }
    e_.w(base | idx << 10 | 19u << 5 | (uint32_t)r);
    pos_reg_ = e_.pos() - 1;
}

// D-255: endereço que já se sabe na tradução (as constantes do código e a página zero): a página e o deslocamento saem prontos.
bool Gerador::acesso_constante(uint32_t i, const Inst& in) {
    if (val_[in.a].loc != Loc::Constante) return false;
    const uint32_t nb = in.larg / 8u, k = val_[in.a].k & cfg_.mascara_end, off = k & ((1u << cfg_.bits_pagina) - 1), pag = k >> cfg_.bits_pagina;
    const bool esc = in.op == Op::Esc;
    if (k & (nb - 1)) return false;
    Lento l;
    l.escrita = esc, l.larg = in.larg, l.pos_alinh = SIZE_MAX;
    int r = esc ? operando(in.b, 3) : destino(i);   // antes do desvio: o caminho lento usa o valor
    int base = 16;
    uint32_t desl = off;
    if (cfg_.fora_da_ram && !esc && !cfg_.grande_endian) {
        if (k & cfg_.fora_da_ram) return false;
        base = kRegRam, desl = k & cfg_.mascara_ram, l.pos_cbz = SIZE_MAX;
    } else {
        if (pag < 4096) e_.ldr_x(16, esc ? 22 : 20, pag * 8);
        else {
            e_.mov_imm(16, pag);
            e_.w(0xF8607800u | (16u << 16) | ((esc ? 22u : 20u) << 5) | 16u);
        }
        l.pos_cbz = e_.pos();
        e_.w(0xB4000000u | 16u);
    }
    l.reg_valor = r;
    if (esc && cfg_.grande_endian && nb > 1 && r != 31) {
        e_.w((nb == 2 ? 0x5AC00400u : 0x5AC00800u) | ((uint32_t)r << 5) | 5u);
        r = 5;
    }
    const uint32_t tam = nb == 1 ? 0x38000000u : nb == 2 ? 0x78000000u : 0xB8000000u;
    if (desl / nb < 4096) e_.w(tam | (esc ? 0x01000000u : 0x01400000u) | (desl / nb) << 10 | (uint32_t)base << 5 | (uint32_t)r);
    else {
        e_.mov_imm(17, desl);
        e_.w(tam | (esc ? 0x00206800u : 0x00606800u) | (17u << 16) | (uint32_t)base << 5 | (uint32_t)r);
    }
    if (!esc) {
        if (cfg_.grande_endian && nb > 1) e_.w((nb == 2 ? 0x5AC00400u : 0x5AC00800u) | ((uint32_t)r << 5) | (uint32_t)r);
        if (val_[i].loc != Loc::Reg) guardar(i, r);
    }
    if (l.pos_cbz == SIZE_MAX) return true;
    l.pos_volta = e_.pos();
    l.salvos = vivos_chamador(i);
    l.destino = val_[i];
    l.indice = i;
    l.pend = pend_;
    l.reg_end = -1, l.end_k = k;
    lentos_.push_back(std::move(l));
    return true;
}

bool Gerador::alu(uint32_t i, const Inst& in) {
    const int d = destino(i);
    auto kdo = [&](uint32_t v, uint32_t& k) {
        if (val_[v].loc != Loc::Constante) return false;
        k = val_[v].k;
        return true;
    };
    uint32_t k = 0, campos = 0;
    // O operando que é um deslocamento adiado entra na própria conta.
    if (in.op == Op::Soma || in.op == Op::Sub || in.op == Op::E || in.op == Op::Ou || in.op == Op::Xou) {
        const bool pa = adiada_[in.a] != 0;
        if (pa || adiada_[in.b]) {
            const Inst& m = b_.insts[pa ? in.a : in.b];
            const uint32_t outro = pa ? in.b : in.a;
            const uint32_t s = m.op == Op::Nao ? 0 : val_[m.b].k & 31;
            if (kdo(outro, k)) {   // (x >> s) & (2^n - 1)
                const uint32_t larg = std::min<uint32_t>(32 - (uint32_t)__builtin_clz(k), 32 - s);
                e_.ubfx(d, operando(m.a, 2), s, larg);
            } else {
                const uint32_t base = in.op == Op::Soma ? 0x0B000000u : in.op == Op::Sub ? 0x4B000000u : in.op == Op::E ? 0x0A000000u
                                      : in.op == Op::Ou ? 0x2A000000u : 0x4A000000u;
                const uint32_t tipo = m.op == Op::Shr ? 1u << 22 : m.op == Op::Sar ? 2u << 22 : m.op == Op::Ror ? 3u << 22 : m.op == Op::Nao ? 1u << 21 : 0;
                const int ra = operando(outro, 2);
                e_.rrr(base | tipo | s << 10, d, ra, operando(m.a, 3));
            }
            guardar(i, d);
            return true;
        }
    }
    switch (in.op) {
        case Op::Soma: case Op::Sub: {
            uint32_t a = in.a, b = in.b;
            if (in.op == Op::Soma && val_[a].loc == Loc::Constante) std::swap(a, b);
            if (kdo(b, k)) {
                const int ra = operando_rn(a, 2);
                const bool soma = in.op == Op::Soma;
                if (k < 4096) { soma ? e_.add_imm(d, ra, k) : e_.sub_imm(d, ra, k); break; }
                if ((uint32_t)-k < 4096) { soma ? e_.sub_imm(d, ra, (uint32_t)-k) : e_.add_imm(d, ra, (uint32_t)-k); break; }
            }
            const int ra = operando(a, 2), rb = operando(b, 3);
            e_.rrr(in.op == Op::Soma ? 0x0B000000u : 0x4B000000u, d, ra, rb);
            break;
        }
        case Op::E: case Op::Ou: case Op::Xou: {
            uint32_t a = in.a, b = in.b;
            if (val_[a].loc == Loc::Constante) std::swap(a, b);
            const uint32_t base_imm = in.op == Op::E ? 0x12000000u : in.op == Op::Ou ? 0x32000000u : 0x52000000u;
            const uint32_t base_reg = in.op == Op::E ? 0x0A000000u : in.op == Op::Ou ? 0x2A000000u : 0x4A000000u;
            if (kdo(b, k) && imediato_logico32(k, campos)) {
                e_.logico_imm(base_imm, d, operando(a, 2), campos);
                break;
            }
            e_.rrr(base_reg, d, operando(a, 2), operando(b, 3));
            break;
        }
        case Op::Shl: case Op::Shr: case Op::Sar: {
            if (kdo(in.b, k)) {
                const uint32_t s = k & 31;
                const int ra = operando(in.a, 2);
                if (s == 0) e_.mov(d, ra);
                else if (in.op == Op::Shl) e_.ubfm(d, ra, (32 - s) & 31, 31 - s);
                else if (in.op == Op::Shr) e_.ubfm(d, ra, s, 31);
                else e_.sbfm(d, ra, s, 31);
                break;
            }
            const uint32_t base = in.op == Op::Shl ? 0x1AC02000u : in.op == Op::Shr ? 0x1AC02400u : 0x1AC02800u;
            e_.rrr(base, d, operando(in.a, 2), operando(in.b, 3));
            break;
        }
        case Op::Mul: e_.w(0x1B007C00u | (operando(in.b, 3) << 16) | (operando(in.a, 2) << 5) | d); break;
        case Op::MulAltoU: case Op::MulAltoS: {
            const uint32_t base = in.op == Op::MulAltoU ? 0x9BA07C00u : 0x9B207C00u;  // umull/smull x
            e_.w(base | (operando(in.b, 3) << 16) | (operando(in.a, 2) << 5) | (uint32_t)d);
            e_.w(0xD360FC00u | ((uint32_t)d << 5) | (uint32_t)d);  // lsr x, x, #32
            break;
        }
        case Op::Ror: {
            if (kdo(in.b, k)) {
                const int ra = operando(in.a, 2);
                const uint32_t s = k & 31;
                if (s == 0) e_.mov(d, ra);
                else e_.w(0x13800000u | ((uint32_t)ra << 16) | (s << 10) | ((uint32_t)ra << 5) | (uint32_t)d);  // extr
                break;
            }
            e_.rrr(0x1AC02C00u, d, operando(in.a, 2), operando(in.b, 3));  // rorv
            break;
        }
        case Op::Nao: e_.w(0x2A2003E0u | (operando(in.a, 2) << 16) | d); break;
        case Op::Igual: case Op::Dif: case Op::MenorU: case Op::MenorS: {
            const int c = condicao(i);
            marcar_flags(i, c);
            e_.cset(d, c);
            break;
        }
        case Op::Sel: {
            int c = NE;
            if (adiada_[in.a]) c = condicao(in.a);
            else if (b_.insts[in.a].op >= Op::Igual && b_.insts[in.a].op <= Op::MenorS && flags_vivas(in.a)) c = flags_cond_;
            else e_.cmp_imm(operando_rn(in.a, 2), 0);
            const int rb = operando(in.b, 3), rcc = operando(in.c, 4);
            e_.w(0x1A800000u | (rcc << 16) | ((uint32_t)c << 12) | (rb << 5) | d);  // csel d, b, c, cond
            break;
        }
        case Op::Ext8s: e_.sbfm(d, operando(in.a, 2), 0, 7); break;
        case Op::Ext16s: e_.sbfm(d, operando(in.a, 2), 0, 15); break;
        case Op::SomaF: case Op::SubF: {
            if (in.larg == 32) {
                flags_da_conta(in, d);
                marcar_flags(i);
                break;
            }
            const int ra = operando(in.a, 2), rb = operando(in.b, 3), rc = operando(in.c, 4);
            const uint32_t base = in.op == Op::SomaF ? 0x0B000000u : 0x4B000000u;
            e_.rrr(base, 5, ra, rb);
            if (rc != 31) e_.rrr(base, 5, 5, rc);
            imediato_logico32((1u << in.larg) - 1, campos);
            e_.logico_imm(0x12000000u, d, 5, campos);
            break;
        }
        case Op::CarryDe: case Op::OverflowDe: {
            const Inst& mae = b_.insts[in.a];
            if (mae.larg == 32) {
                if (!flags_vivas(in.a)) flags_da_conta(mae, 31), marcar_flags(in.a);
                e_.cset(d, in.op == Op::CarryDe ? CS : VS);
                break;
            }
            const int ra = operando(mae.a, 2), rb = operando(mae.b, 3), rc = operando(mae.c, 4);
            const bool soma = mae.op == Op::SomaF;
            if (in.op == Op::CarryDe) {
                const uint32_t base = soma ? 0x0B000000u : 0x4B000000u;
                e_.rrr(base, 5, ra, rb);
                if (rc != 31) e_.rrr(base, 5, 5, rc);
                if (soma) e_.ubfx(d, 5, mae.larg, 1);
                else {
                    e_.ubfm(5, 5, 31, 31);                     // lsr w5, w5, #31
                    e_.logico_imm(0x52000000u, d, 5, 0);       // eor d, w5, #1
                }
            } else {
                const int rr = operando(in.a, 6);
                if (soma) {
                    e_.rrr(0x4A000000u, 5, ra, rr);
                    e_.rrr(0x4A000000u, 6, rb, rr);
                } else {
                    e_.rrr(0x4A000000u, 5, ra, rb);
                    e_.rrr(0x4A000000u, 6, ra, rr);
                }
                e_.rrr(0x0A000000u, 5, 5, 6);
                e_.ubfx(d, 5, mae.larg - 1, 1);
            }
            break;
        }
        default: return false;
    }
    guardar(i, d);
    return true;
}

bool Gerador::gerar(std::string* erro) {
    const uint32_t n = (uint32_t)b_.insts.size();
    if (n == 0 || n > kMaxValoresArm64) {
        if (erro) *erro = "bloco vazio ou grande demais";
        return false;
    }
    s_.codigo.clear();
    s_.sites.clear();
    val_.assign(n, Val{});
    ultimo_uso_.assign(n, -1);
    morre_em_.assign(n, {});
    for (int& o : ocupante_) o = -1;
    for (int& o : ocupante_f_) o = -1;
    classificar();
    slot_v_.assign(n, 0);
    for (uint32_t i = 0; i < n; i++)
        if (info(b_.insts[i].op).tipo == Tipo::V128) slot_v_[i] = (uint16_t)nvet_++;
    if (nvet_ > kMaxVetoresArm64) {
        if (erro) *erro = "vetores demais no bloco";
        return false;
    }

    marcar_adiadas();
    // Último uso de cada valor (a pseudo-operação usa também os operandos da mãe).
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = b_.insts[i];
        const InfoOp& f = info(in.op);
        const uint32_t ops[3] = {in.a, in.b, in.c};
        for (int k = 0; k < f.operandos; k++) ultimo_uso_[ops[k]] = (int32_t)i;
        if (f.pseudo) {
            const Inst& mae = b_.insts[in.a];
            const uint32_t mo[3] = {mae.a, mae.b, mae.c};
            for (int k = 0; k < info(mae.op).operandos; k++) ultimo_uso_[mo[k]] = (int32_t)i;
        }
    }
    for (uint32_t v = 0; v < n; v++) {   // a conta adiada usa os operandos dela onde ela é usada
        if (!adiada_[v]) continue;
        const Inst& in = b_.insts[v];
        const uint32_t ops[2] = {in.a, in.b};
        for (int k = 0; k < info(in.op).operandos; k++) ultimo_uso_[ops[k]] = std::max(ultimo_uso_[ops[k]], ultimo_uso_[v]);
    }
    for (uint32_t v = 0; v < n; v++)
        if (ultimo_uso_[v] >= 0) morre_em_[ultimo_uso_[v]].push_back(v);
    prox_chamada_.assign(n, n);
    for (uint32_t i = n, prox = n; i-- > 0;) {
        prox_chamada_[i] = prox;
        if (info(b_.insts[i].op).chama) prox = i;
    }

    s_.por_inst.clear();
    size_t antes = 0;
    const auto contar = [&] {
        if (cfg_.contar) s_.por_inst.push_back((uint16_t)(e_.pos() - antes)), antes = e_.pos();
    };
    for (uint32_t i = 0; i < n; i++) {
        if (i) contar();
        const Inst& in = b_.insts[i];
        const InfoOp& f = info(in.op);
        // Libera os valores que morrem aqui e aloca o destino (pode reaproveitar o registrador).
        for (uint32_t v : morre_em_[i])
            if (val_[v].loc == Loc::Reg && ocupante_[val_[v].reg] == (int)v) ocupante_[val_[v].reg] = -1;
            else if ((val_[v].loc == Loc::RegF || val_[v].loc == Loc::RegV) && ocupante_f_[val_[v].reg] == (int)v) ocupante_f_[val_[v].reg] = -1;
        if (in.op == Op::Const) {
            val_[i].loc = Loc::Constante;
            val_[i].k = in.a;
            continue;
        }
        if (adiada_[i]) continue;
        if (f.tipo != Tipo::Nada) alocar(i);

        switch (in.op) {
            case Op::Nop: break;
            case Op::LerReg: {
                if (classe_f_[i] && val_[i].loc != Loc::Nenhum) {
                    const int d = destino_f(i);
                    e_.ldr_s(d, 19, 4u * in.aux);
                    guardar_f(i, d);
                    break;
                }
                const int d = destino(i);
                if (val_[i].loc != Loc::Nenhum) {
                    reg_console(false, d, in.aux, e_.pos());
                    guardar(i, d);
                }
                break;
            }
            case Op::EscReg:
                if (val_[in.a].loc == Loc::RegF) { e_.str_s(val_[in.a].reg, 19, 4u * in.aux); break; }
                {
                    const size_t antes_op = e_.pos();
                    const bool ocupa_w2 = pos_reg_ != SIZE_MAX && pos_reg_ + 1 == antes_op && (e_.ler(pos_reg_) & 31) == 2;
                    const int r = operando(in.a, ocupa_w2 ? 3 : 2);
                    reg_console(true, r, in.aux, antes_op);
                }
                break;
            case Op::Ciclos: pend_ += in.a; break;
            case Op::CiclosV: {
                const Val& x = val_[in.a];
                if (x.loc == Loc::Constante) pend_ += x.k;
                else e_.rrr(0x0B000000u, 21, 21, operando(in.a, 2));
                break;
            }
            case Op::CiclosTab: {
                const Val& x = val_[in.a];
                uint32_t off = kOffEspera + 16u * in.aux;
                if (x.loc == Loc::Constante) {
                    off += (x.k >> 24) & 15;
                    e_.w(0x39C00000u | off << 10 | 19u << 5 | 16);  // ldrsb w16, [x19, #off]
                } else {
                    const int r = operando(in.a, 2);
                    e_.w(0x53000000u | 24u << 16 | 27u << 10 | (uint32_t)r << 5 | 16);  // ubfx w16, wr, #24, #4
                    e_.w(0x8B000000u | 16u << 16 | 19u << 5 | 17);                      // add x17, x19, x16
                    e_.w(0x39C00000u | off << 10 | 17u << 5 | 16);                      // ldrsb w16, [x17, #off]
                }
                if (!(in.b & (in.b - 1))) {
                    e_.rrr(0x0B000000u | (uint32_t)__builtin_ctz(in.b) << 10, 21, 21, 16);   // add w21, w21, w16, lsl #n
                } else {
                    e_.mov_imm(17, in.b);
                    e_.w(0x1B000000u | 17u << 16 | 21u << 10 | 16u << 5 | 21);  // madd w21, w16, w17, w21
                }
                break;
            }
            case Op::Ler: case Op::Esc: {
                const bool esc = in.op == Op::Esc;
                const uint32_t nb = in.larg / 8;
                if (in.aux) { memoria_local(i, in); break; }
                if (acesso_constante(i, in)) break;
                const int re = endereco(in.a);
                int rv = 31;
                if (esc) rv = operando(in.b, 3);
                Lento l;
                l.reg_end = re;
                l.escrita = esc;
                l.larg = in.larg;
                l.pos_alinh = SIZE_MAX;
                uint32_t campos = 0;
                if (cfg_.fora_da_ram && !esc && !cfg_.grande_endian) {
                    imediato_logico32(cfg_.fora_da_ram, campos);
                    e_.w(0x7200001Fu | (campos << 10) | ((uint32_t)re << 5));  // tst w, #fora
                    l.pos_ram = e_.pos();
                    e_.w(0x54000000u | NE);
                    imediato_logico32(cfg_.mascara_ram, campos);
                    e_.logico_imm(0x12000000u, 17, re, campos);
                    const int d = destino(i);
                    e_.w((nb == 1 ? 0x38606800u : nb == 2 ? 0x78606800u : 0xB8606800u) | (17u << 16) | ((uint32_t)kRegRam << 5) | (uint32_t)d);
                    if (val_[i].loc == Loc::Pilha) e_.str_w(d, 31, slot(i));
                    l.pos_cbz = SIZE_MAX;
                    l.pos_volta = e_.pos();
                    l.salvos = vivos_chamador(i);
                    l.destino = val_[i];
                    l.indice = i;
                    l.reg_valor = d;
                    l.pend = pend_;
                    lentos_.push_back(std::move(l));
                    break;
                }
                if (nb > 1 && zeros(in.a) < (nb == 2 ? 1 : 2)) {  // desalinhado: caminho lento (pode cruzar a página)
                    imediato_logico32(nb - 1, campos);
                    e_.w(0x7200001Fu | (campos << 10) | ((uint32_t)re << 5));  // tst w, #nb-1
                    l.pos_alinh = e_.pos();
                    e_.w(0x54000000u | NE);                           // b.ne lento
                }
                indice_da_pagina(re);
                e_.w(0xF8607800u | (16u << 16) | ((esc ? 22u : 20u) << 5) | 16u);   // ldr x16, [tab, x16, lsl #3]
                l.pos_cbz = e_.pos();
                e_.w(0xB4000000u | 16u);  // cbz x16, lento
                imediato_logico32((1u << cfg_.bits_pagina) - 1, campos);
                e_.logico_imm(0x12000000u, 17, re, campos);                           // and w17, w1, #pagina-1
                const uint32_t tam = nb == 1 ? 0x38000000u : nb == 2 ? 0x78000000u : 0xB8000000u;
                const int d = esc ? 0 : destino(i);
                if (esc) {
                    int r = rv;
                    if (cfg_.grande_endian && nb > 1 && r != 31) {
                        e_.w((nb == 2 ? 0x5AC00400u : 0x5AC00800u) | ((uint32_t)r << 5) | 5u);  // rev16/rev w5
                        r = 5;
                    }
                    e_.w(tam | 0x00206800u | (17u << 16) | (16u << 5) | (uint32_t)r);  // strb/strh/str
                } else {
                    e_.w(tam | 0x00606800u | (17u << 16) | (16u << 5) | (uint32_t)d);  // ldrb/ldrh/ldr
                    if (cfg_.grande_endian && nb > 1)
                        e_.w((nb == 2 ? 0x5AC00400u : 0x5AC00800u) | ((uint32_t)d << 5) | (uint32_t)d);
                    if (val_[i].loc == Loc::Pilha) e_.str_w(d, 31, slot(i));
                }
                l.pos_volta = e_.pos();
                l.salvos = vivos_chamador(i);
                l.destino = val_[i];
                l.indice = i;
                l.reg_valor = rv;
                l.pend = pend_;
                lentos_.push_back(std::move(l));
                break;
            }
            case Op::Ajuda: chamada(kOffAjudas + 8u * in.aux, i, 2, in.a, in.b, 0, false); break;
            case Op::SaiSeK: {
                if (adiada_[in.a]) {
                    const Inst& c = b_.insts[in.a];
                    if ((c.op == Op::Igual || c.op == Op::Dif) && val_[c.b].loc == Loc::Constante && val_[c.b].k == 0) {
                        const int r = operando_rn(c.a, 2);
                        foras_.push_back({e_.pos(), in.b, pend_, in.aux != 0});
                        e_.w((c.op == Op::Igual ? 0x34000000u : 0x35000000u) | (uint32_t)r);  // cbz/cbnz direto no valor
                    } else {
                        const int cond = condicao(in.a);
                        foras_.push_back({e_.pos(), in.b, pend_, in.aux != 0});
                        e_.w(0x54000000u | (uint32_t)cond);
                    }
                    break;
                }
                const int rc = operando_rn(in.a, 2);
                foras_.push_back({e_.pos(), in.b, pend_, in.aux != 0});
                e_.w(0x35000000u | (uint32_t)rc);  // cbnz wc, fora
                break;
            }
            case Op::LerCiclos: {
                const int d = destino(i);
                if (pend_) e_.add_imm(d, 21, pend_);
                else e_.mov(d, 21);
                guardar(i, d);
                break;
            }
            case Op::EsperaIni:  // (a primeira do bloco: sem ciclos pendentes)
                e_.str_w(21, 19, kOffEsperaIni);
                e_.ldr_w(16, 19, kOffEsperaLiga);
                e_.str_w(16, 19, kOffEsperaViva);
                break;
            case Op::SaiLimite:
                flush_ciclos();
                e_.ldr_w(16, 19, kOffLimite);
                e_.cmp(21, 16);
                foras_.push_back({e_.pos(), in.a, 0, false, true});
                e_.w(0x54000000u | PL);
                break;
            case Op::SaiK:
                flush_ciclos();
                if (in.aux) pular();
                ponto_de_ligacao(in.a);
                break;
            case Op::Sai: {
                flush_ciclos();
                const int r = operando(in.a, 2);
                if (r == 31) e_.mov_imm(0, 0); else e_.mov(0, r);
                e_.ldr_w(16, 19, kOffLimite);
                e_.cmp(21, 16);
                const size_t p_pl = e_.pos();
                e_.w(0x54000000u | PL);
                size_t p_cbz = 0;
                size_t p_cbz1 = 0;
                if (cfg_.despacho_rapido) {
                    if (cfg_.mascara_pc != 0xFFFFFFFFu) {
                        uint32_t campos = 0;
                        if (imediato_logico32(cfg_.mascara_pc, campos)) e_.logico_imm(0x12000000u, 0, 0, campos);
                        else {
                            e_.mov_imm(17, cfg_.mascara_pc);
                            e_.rrr(0x0A000000u, 0, 0, 17);
                        }
                    }
                    e_.ldr_x(16, 19, kOffDespacho);
                    e_.ubfm(17, 0, 16, 31);                              // lsr w17, w0, #16
                    e_.w(0xF8607800u | (17u << 16) | (16u << 5) | 16u);  // ldr x16, [x16, x17, lsl #3]  (folha)
                    p_cbz1 = e_.pos();
                    e_.w(0xB4000000u | 16u);                             // cbz x16, saida
                    e_.ubfx(17, 0, cfg_.desloc_pc, 16 - cfg_.desloc_pc);
                    e_.w(0xF8607800u | (17u << 16) | (16u << 5) | 16u);  // ldr x16, [x16, x17, lsl #3]
                    p_cbz = e_.pos();
                    e_.w(0xB4000000u | 16u);  // cbz x16, saida
                    e_.br(16);
                    fim_principal_ = e_.pos();
                }
                const size_t saida = e_.pos();
                e_.ligar(p_pl, saida);
                if (cfg_.despacho_rapido) {
                    e_.ligar(p_cbz, saida);
                    e_.ligar(p_cbz1, saida);
                }
                e_.ldr_x(16, 19, kOffSaida);
                e_.br(16);
                break;
            }
            default:
                if (!(eh_vetor(in.op) ? vetor(i, in) : (cfg_.fp && fpu(i, in)) || alu(i, in))) {
                    if (erro) {
                        char t[96];
                        std::snprintf(t, sizeof t, "operação sem gerador: %s", info(in.op).nome);
                        *erro = t;
                    }
                    return false;
                }
                break;
        }
    }

    contar();
    if (cfg_.contar && fim_principal_) s_.por_inst.back() -= (uint16_t)(e_.pos() - fim_principal_);   // o que só roda sem ligação

    // Caminhos fora da linha principal.
    for (const SaidaFora& f : foras_) {
        e_.ligar(f.pos_cbnz, e_.pos());
        if (f.pend) e_.add_imm(21, 21, f.pend);
        if (f.espera) pular();
        if (f.limite) {
            e_.mov_imm(0, f.alvo);
            e_.ldr_x(16, 19, kOffSaida);
            e_.br(16);
            continue;
        }
        ponto_de_ligacao(f.alvo);
    }
    for (const Lento& l : lentos_) {
        const bool vet = l.larg > 32;
        size_t p_cbz = l.pos_cbz, p_alinh = SIZE_MAX, p_volta = SIZE_MAX;
        if (l.pos_ram != SIZE_MAX) {  // fora da RAM: a tabela de páginas (a memória rápida, a da VU), e só depois a chamada
            const uint32_t nb = l.larg / 8u;
            uint32_t campos = 0;
            e_.ligar(l.pos_ram, e_.pos());
            mascarar(l.reg_end);
            if (!vet && nb > 1) {
                imediato_logico32(nb - 1, campos);
                e_.w(0x7200001Fu | (campos << 10) | (1u << 5));
                p_alinh = e_.pos();
                e_.w(0x54000000u | NE);
            }
            e_.ubfm(16, 1, cfg_.bits_pagina, 31);
            e_.w(0xF8607800u | (16u << 16) | (20u << 5) | 16u);
            p_cbz = e_.pos();
            e_.w(0xB4000000u | 16u);
            imediato_logico32(((1u << cfg_.bits_pagina) - 1) & (vet ? ~(nb - 1) : ~0u), campos);
            e_.logico_imm(0x12000000u, 17, 1, campos);
            const uint32_t base = l.larg == 8 ? 0x38606800u : l.larg == 16 ? 0x78606800u : l.larg == 32 ? 0xB8606800u : l.larg == 64 ? 0xFC606800u : 0x3CE06800u;
            e_.w(base | (17u << 16) | (16u << 5) | (uint32_t)l.reg_valor);
            if (l.destino.loc == Loc::Pilha) e_.str_w(l.reg_valor, 31, slot(l.indice));
            else if (l.destino.loc == Loc::PilhaV) e_.str_q(l.reg_valor, 31, slotv(l.indice));
            p_volta = e_.pos();
            e_.w(0x14000000u);
            e_.ligar(p_volta, l.pos_volta);
            e_.ligar(p_alinh == SIZE_MAX ? p_cbz : p_alinh, e_.pos());
        }
        e_.ligar(p_cbz, e_.pos());
        if (vet) {
            if (l.escrita) e_.str_q(l.reg_valor, 19, kOffVet);
            if (l.local) e_.mov(1, 17);
            salvar(l.salvos);
            gravar_ciclos(l.pend);
            if (!l.local) {
                uint32_t campos = 0;
                imediato_logico32(~(l.larg / 8u - 1), campos);
                e_.logico_imm(0x12000000u, 1, 1, campos);
            }
            e_.mov_imm(2, l.larg | (l.local ? kLargLocal : 0));
            e_.w(0xAA1303E0u);
            e_.ldr_x(16, 19, l.escrita ? kOffVescLento : kOffVlerLento);
            e_.blr(16);
            reler_ciclos(l.pend);
            restaurar(l.salvos);
            if (!l.escrita) {
                const int d = l.destino.loc == Loc::RegV ? l.destino.reg : 3;
                if (l.larg == 128) e_.ldr_q(d, 19, kOffVet); else e_.ldr_d(d, 19, kOffVet);
                if (l.destino.loc == Loc::PilhaV) e_.str_q(d, 31, slotv(l.indice));
            }
            const size_t p = e_.pos();
            e_.w(0x14000000u);
            e_.ligar(p, l.pos_volta);
            continue;
        }
        if (l.pos_alinh != SIZE_MAX) e_.ligar(l.pos_alinh, e_.pos());
        if (l.local) e_.mov(1, 17);
        else if (l.reg_end < 0) e_.mov_imm(1, l.end_k);
        else if (l.pos_ram == SIZE_MAX) mascarar(l.reg_end);
        salvar(l.salvos);
        gravar_ciclos(l.pend);
        if (l.escrita) {
            if (l.reg_valor == 31) e_.mov_imm(2, 0);
            else if (l.larg == 32) e_.mov(2, l.reg_valor);
            else e_.logico_imm(0x12000000u, 2, l.reg_valor, l.larg - 1);  // and w2, valor, #(2^larg - 1)
            e_.mov_imm(3, l.larg | (l.local ? kLargLocal : 0));
        } else {
            e_.mov_imm(2, l.larg | (l.local ? kLargLocal : 0));
        }
        e_.w(0xAA1303E0u);  // mov x0, x19   (w1 = endereço)
        e_.ldr_x(16, 19, l.escrita ? kOffEscLento : kOffLerLento);
        e_.blr(16);
        reler_ciclos(l.pend);
        if (!l.escrita) {
            if (l.destino.loc == Loc::Reg) e_.mov(l.destino.reg, 0);
            else if (l.destino.loc == Loc::Pilha) e_.str_w(0, 31, slot(l.indice));
        }
        restaurar(l.salvos);
        const size_t p = e_.pos();
        e_.w(0x14000000u);
        e_.ligar(p, l.pos_volta);
    }
    return true;
}

}  // namespace

bool gerar_arm64(const Bloco& b, const ConfigGerador& cfg, CodigoGerado& saida, std::string* erro) {
    Gerador g(b, cfg, saida);
    return g.gerar(erro);
}

void gerar_trampolim_arm64(std::vector<uint8_t>& codigo, uint32_t& off_saida, bool fp) {
    codigo.clear();
    Emissor e(codigo);
    auto stp = [&](int a, int b, int imm) { e.w(0xA9000000u | ((uint32_t)(imm / 8) << 15) | (b << 10) | (31u << 5) | a); };
    auto ldp = [&](int a, int b, int imm) { e.w(0xA9400000u | ((uint32_t)(imm / 8) << 15) | (b << 10) | (31u << 5) | a); };
    e.w(0xA9800000u | (((uint32_t)(-96 / 8) & 0x7F) << 15) | (30u << 10) | (31u << 5) | 29u);  // stp x29, x30, [sp, #-96]!
    stp(19, 20, 16);
    stp(21, 22, 32);
    stp(23, 24, 48);
    stp(25, 26, 64);
    stp(27, 28, 80);
    if (fp) for (int k = 0; k < 4; k++)  // stp d8, d9 ... d14, d15, [sp, #-16]!
        e.w(0x6D800000u | (0x7Eu << 15) | ((9u + 2 * k) << 10) | (31u << 5) | (8u + 2 * k));
    e.w(0x910003FDu);  // mov x29, sp
    e.w(0xD14023FFu);  // sub sp, sp, #32768
    e.w(0xAA0003F3u);  // mov x19, x0
    e.ldr_x(20, 19, kOffLerPag);
    e.ldr_x(22, 19, kOffEscPag);
    e.ldr_x(28, 19, kOffRam);  // S6: só os blocos com Mapa::ram contam com isto
    e.ldr_w(21, 19, kOffCiclos);
    e.br(1);
    off_saida = (uint32_t)(e.pos() * 4);
    e.str_w(21, 19, kOffCiclos);
    e.str_w(0, 19, kOffPc);
    e.w(0x910003BFu);  // mov sp, x29
    if (fp) for (int k = 3; k >= 0; k--)  // ldp d8, d9 ..., [sp], #16
        e.w(0x6CC00000u | (2u << 15) | ((9u + 2 * k) << 10) | (31u << 5) | (8u + 2 * k));
    ldp(27, 28, 80);
    ldp(25, 26, 64);
    ldp(23, 24, 48);
    ldp(21, 22, 32);
    ldp(19, 20, 16);
    e.w(0xA8C00000u | (12u << 15) | (30u << 10) | (31u << 5) | 29u);  // ldp x29, x30, [sp], #96
    e.w(0xD65F03C0u);  // ret
}

}  // namespace rhemu::jit
