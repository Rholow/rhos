#include "otimizador.h"

#include <unordered_map>
#include <vector>

namespace rh::tr {

bool avaliar_puro(Op op, uint32_t x, uint32_t y, uint32_t z, uint32_t& r) {
    switch (op) {
        case Op::Soma: r = x + y; return true;
        case Op::Sub: r = x - y; return true;
        case Op::E: r = x & y; return true;
        case Op::Ou: r = x | y; return true;
        case Op::Xou: r = x ^ y; return true;
        case Op::Shl: r = x << (y & 31); return true;
        case Op::Shr: r = x >> (y & 31); return true;
        case Op::Sar: r = (uint32_t)((int32_t)x >> (y & 31)); return true;
        case Op::Mul: r = x * y; return true;
        case Op::Nao: r = ~x; return true;
        case Op::Igual: r = x == y; return true;
        case Op::Dif: r = x != y; return true;
        case Op::MenorU: r = x < y; return true;
        case Op::MenorS: r = (int32_t)x < (int32_t)y; return true;
        case Op::Sel: r = x ? y : z; return true;
        case Op::Ext8s: r = (uint32_t)(int32_t)(int8_t)x; return true;
        case Op::Ext16s: r = (uint32_t)(int32_t)(int16_t)x; return true;
        default: return false;
    }
}

namespace {

bool puro(Op op) {
    uint32_t r;
    return op == Op::Const || avaliar_puro(op, 0, 0, 0, r);
}

struct Chave {
    uint64_t a, b;
    bool operator==(const Chave& o) const { return a == o.a && b == o.b; }
};
struct HashChave {
    size_t operator()(const Chave& k) const { return (size_t)(k.a * 0x9E3779B97F4A7C15ull ^ (k.b + (k.b << 7))); }
};

class Passagens {
public:
    Passagens(Bloco& b, const OpcoesOtimizador& o) : b_(b), o_(o) {}

    // Encaminhamento + dobra + simplificação + CSE. Devolve se mudou algo.
    bool adiante() {
        auto& in = b_.insts;
        const size_t n = in.size();
        std::vector<uint32_t> rep(n);
        for (size_t i = 0; i < n; i++) rep[i] = (uint32_t)i;
        int64_t conhecido[kRegs];
        for (auto& c : conhecido) c = -1;
        std::unordered_map<Chave, uint32_t, HashChave> vistos;
        bool mudou = false, morto = false;

        auto ehk = [&](uint32_t v, uint32_t& val) {
            if (in[v].op != Op::Const) return false;
            val = in[v].a;
            return true;
        };
        auto vira = [&](size_t i, uint32_t outro) {  // valor i passa a ser o valor `outro`
            rep[i] = rep[outro];
            in[i] = Inst{};
            mudou = true;
        };
        auto vira_const = [&](size_t i, uint32_t val) {
            in[i] = Inst{};
            in[i].op = Op::Const;
            in[i].a = val;
            mudou = true;
        };

        for (size_t i = 0; i < n; i++) {
            Inst& x = in[i];
            if (morto) {
                if (x.op != Op::Nop) { x = Inst{}; mudou = true; }
                continue;
            }
            if (x.op == Op::Nop) continue;
            const int nops = op_operandos(x.op);
            if (nops >= 1) x.a = rep[x.a];
            if (nops >= 2) x.b = rep[x.b];
            if (nops >= 3) x.c = rep[x.c];

            switch (x.op) {
                case Op::LerReg:
                    if (conhecido[x.aux] >= 0) { vira(i, (uint32_t)conhecido[x.aux]); continue; }
                    conhecido[x.aux] = (int64_t)i;
                    continue;
                case Op::EscReg:
                    conhecido[x.aux] = x.a;
                    continue;
                case Op::Ajuda:  // a função pode ler e escrever qualquer registrador
                    for (auto& c : conhecido) c = -1;
                    continue;
                case Op::SaiSe: {
                    uint32_t c;
                    if (ehk(x.a, c)) {
                        if (c == 0) { x = Inst{}; mudou = true; }
                        else { uint32_t pc = x.b; x = Inst{}; x.op = Op::Sai; x.a = pc; morto = true; mudou = true; }
                    }
                    continue;
                }
                case Op::Sai:
                    morto = true;
                    continue;
                default: break;
            }
            if (!puro(x.op)) continue;

            // Dobra de constantes.
            uint32_t ka = 0, kb = 0, kc = 0, r = 0;
            const bool ca = nops >= 1 && ehk(x.a, ka), cb = nops >= 2 && ehk(x.b, kb), cc = nops >= 3 && ehk(x.c, kc);
            if (x.op != Op::Const && (nops == 1 ? ca : nops == 2 ? (ca && cb) : (ca && cb && cc))) {
                avaliar_puro(x.op, ca ? ka : 0, cb ? kb : 0, cc ? kc : 0, r);
                vira_const(i, r);
            } else if (simplificar(i, ca, ka, cb, kb, vira, vira_const)) {
                if (in[i].op == Op::Nop) continue;
            }
            // Eliminação de subexpressões comuns (operações puras, inclusive constantes).
            Inst& y = in[i];
            uint64_t ka2 = (uint64_t)y.op | ((uint64_t)y.aux << 8) | ((uint64_t)y.a << 32);
            if (y.op != Op::Const) {
                // operações comutativas: ordem canônica
                if ((y.op == Op::Soma || y.op == Op::E || y.op == Op::Ou || y.op == Op::Xou || y.op == Op::Mul ||
                     y.op == Op::Igual || y.op == Op::Dif) && y.a > y.b) {
                    std::swap(y.a, y.b);
                    ka2 = (uint64_t)y.op | ((uint64_t)y.aux << 8) | ((uint64_t)y.a << 32);
                }
            }
            Chave k{ka2, (uint64_t)y.b | ((uint64_t)y.c << 32)};
            auto it = vistos.find(k);
            if (it != vistos.end()) vira(i, it->second);
            else vistos.emplace(k, (uint32_t)i);
        }
        return mudou;
    }

    // Escrita de registrador que é sobrescrita antes de qualquer leitura ou saída: apaga.
    bool escritas_mortas() {
        auto& in = b_.insts;
        bool mudou = false;
        uint64_t vivo = ~0ull;
        for (size_t j = in.size(); j-- > 0;) {
            Inst& x = in[j];
            switch (x.op) {
                case Op::Sai: case Op::SaiSe: case Op::Ajuda: vivo = ~0ull; break;
                case Op::Ler8: case Op::Ler16: case Op::Ler32:
                case Op::Esc8: case Op::Esc16: case Op::Esc32: vivo |= o_.regs_vistos_pela_memoria; break;
                case Op::LerReg: vivo |= 1ull << x.aux; break;
                case Op::EscReg:
                    if (!(vivo >> x.aux & 1)) { x = Inst{}; mudou = true; }
                    else vivo &= ~(1ull << x.aux);
                    break;
                default: break;
            }
        }
        return mudou;
    }

    bool codigo_morto() {
        auto& in = b_.insts;
        std::vector<uint8_t> usado(in.size(), 0);
        bool mudou = false;
        for (size_t j = in.size(); j-- > 0;) {
            Inst& x = in[j];
            if (x.op == Op::Nop) continue;
            if (!op_tem_efeito(x.op) && !usado[j]) { x = Inst{}; mudou = true; continue; }
            int nops = op_operandos(x.op);
            if (nops >= 1) usado[x.a] = 1;
            if (nops >= 2) usado[x.b] = 1;
            if (nops >= 3) usado[x.c] = 1;
        }
        return mudou;
    }

    void compactar() {
        auto& in = b_.insts;
        std::vector<uint32_t> novo(in.size(), 0);
        size_t w = 0;
        for (size_t i = 0; i < in.size(); i++) {
            if (in[i].op == Op::Nop) continue;
            Inst x = in[i];
            int nops = op_operandos(x.op);
            if (nops >= 1) x.a = novo[x.a];
            if (nops >= 2) x.b = novo[x.b];
            if (nops >= 3) x.c = novo[x.c];
            novo[i] = (uint32_t)w;
            in[w++] = x;
        }
        in.resize(w);
    }

private:
    static constexpr int kRegs = 64;

    template <class FV, class FK>
    bool simplificar(size_t i, bool ca, uint32_t ka, bool cb, uint32_t kb, FV vira, FK vira_const) {
        Inst& x = b_.insts[i];
        const uint32_t a = x.a, b = x.b;
        switch (x.op) {
            case Op::Soma: case Op::Ou: case Op::Xou:
                if (cb && kb == 0) { vira(i, a); return true; }
                if (ca && ka == 0) { vira(i, b); return true; }
                if (a == b && x.op == Op::Xou) { vira_const(i, 0); return true; }
                if (a == b && x.op == Op::Ou) { vira(i, a); return true; }
                break;
            case Op::Sub:
                if (cb && kb == 0) { vira(i, a); return true; }
                if (a == b) { vira_const(i, 0); return true; }
                break;
            case Op::E:
                if ((cb && kb == 0) || (ca && ka == 0)) { vira_const(i, 0); return true; }
                if (cb && kb == 0xFFFFFFFFu) { vira(i, a); return true; }
                if (ca && ka == 0xFFFFFFFFu) { vira(i, b); return true; }
                if (a == b) { vira(i, a); return true; }
                break;
            case Op::Shl: case Op::Shr: case Op::Sar:
                if (cb && (kb & 31) == 0) { vira(i, a); return true; }
                if (ca && ka == 0) { vira_const(i, 0); return true; }
                break;
            case Op::Mul:
                if ((cb && kb == 0) || (ca && ka == 0)) { vira_const(i, 0); return true; }
                if (cb && kb == 1) { vira(i, a); return true; }
                if (ca && ka == 1) { vira(i, b); return true; }
                break;
            case Op::Igual: if (a == b) { vira_const(i, 1); return true; } break;
            case Op::Dif: case Op::MenorU: case Op::MenorS: if (a == b) { vira_const(i, 0); return true; } break;
            case Op::Sel:
                if (ca) { vira(i, ka ? b : x.c); return true; }
                if (b == x.c) { vira(i, b); return true; }
                break;
            default: break;
        }
        return false;
    }

    Bloco& b_;
    const OpcoesOtimizador& o_;
};

}  // namespace

EstatisticaOtimizador otimizar(Bloco& b, const OpcoesOtimizador& o) {
    EstatisticaOtimizador e;
    e.antes = (uint32_t)b.insts.size();
    Passagens p(b, o);
    const int max = o.nivel == Nivel::Otimizado ? 8 : 1;
    for (int k = 0; k < max; k++) {
        bool m = p.adiante();
        m |= p.escritas_mortas();
        m |= p.codigo_morto();
        p.compactar();
        e.passadas++;
        if (!m) break;
    }
    b.nivel = o.nivel;
    e.depois = (uint32_t)b.insts.size();
    return e;
}

}  // namespace rh::tr
