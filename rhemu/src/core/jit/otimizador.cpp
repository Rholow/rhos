#include "otimizador.hpp"

#include <algorithm>
#include <unordered_map>

#include "contexto.hpp"

namespace rhemu::jit {

namespace {
inline uint32_t mascara(uint8_t larg) { return larg >= 32 ? 0xFFFFFFFFu : ((1u << larg) - 1); }
inline uint8_t bits_de(uint32_t v) {
    uint8_t n = 0;
    while (v) {
        n++;
        v >>= 1;
    }
    return n;
}
constexpr uint32_t kNenhum = UINT32_MAX;
}  // namespace

uint32_t avaliar(const Inst& in, uint32_t a, uint32_t b, uint32_t c) {
    switch (in.op) {
        case Op::Const: return in.a;
        case Op::Soma: return a + b;
        case Op::Sub: return a - b;
        case Op::E: return a & b;
        case Op::Ou: return a | b;
        case Op::Xou: return a ^ b;
        case Op::Shl: return a << (b & 31);
        case Op::Shr: return a >> (b & 31);
        case Op::Sar: return (uint32_t)((int32_t)a >> (b & 31));
        case Op::Mul: return a * b;
        case Op::Nao: return ~a;
        case Op::Igual: return a == b;
        case Op::Dif: return a != b;
        case Op::MenorU: return a < b;
        case Op::MenorS: return (int32_t)a < (int32_t)b;
        case Op::Sel: return a ? b : c;
        case Op::Ext8s: return (uint32_t)(int32_t)(int8_t)a;
        case Op::Ext16s: return (uint32_t)(int32_t)(int16_t)a;
        case Op::SomaF: return (a + b + c) & mascara(in.larg);
        case Op::SubF: return (a - b - c) & mascara(in.larg);
        case Op::MulAltoU: return (uint32_t)(((uint64_t)a * b) >> 32);
        case Op::MulAltoS: return (uint32_t)((uint64_t)((int64_t)(int32_t)a * (int32_t)b) >> 32);
        case Op::Ror: { const uint32_t s = b & 31; return s ? (a >> s) | (a << (32 - s)) : a; }
        default: return 0;
    }
}

uint32_t carry_de(const Inst& mae, uint32_t a, uint32_t b, uint32_t c) {
    const uint64_t m = mascara(mae.larg);
    const uint64_t x = a & m, y = b & m, z = c & 1;
    if (mae.op == Op::SomaF) return (uint32_t)(((x + y + z) >> mae.larg) & 1);
    return x >= y + z ? 1 : 0;  // SubF: 1 = sem empréstimo
}

uint32_t overflow_de(const Inst& mae, uint32_t a, uint32_t b, uint32_t c) {
    const uint32_t r = avaliar(mae, a, b, c);
    const uint32_t s = mae.larg - 1;
    if (mae.op == Op::SomaF) return (((a ^ r) & (b ^ r)) >> s) & 1;
    return (((a ^ b) & (a ^ r)) >> s) & 1;
}

EstatisticaOtimizador otimizar(Bloco& bl) {
    EstatisticaOtimizador est;
    est.antes = (uint32_t)bl.insts.size();
    const std::vector<Inst>& ent = bl.insts;
    std::vector<Inst> out;
    out.reserve(ent.size());
    std::vector<uint32_t> novo(ent.size(), kNenhum);
    std::vector<uint8_t> eh_k, bits;
    std::vector<uint32_t> kval;
    std::unordered_map<uint32_t, uint32_t> consts;
    uint32_t regval[kMaxRegs];
    std::fill(std::begin(regval), std::end(regval), kNenhum);
    std::vector<uint16_t> sabidos;  // registradores com regval válido (esquecer só estes)
    auto sabe = [&](uint16_t r, uint32_t v) {
        if (regval[r] == kNenhum) sabidos.push_back(r);
        regval[r] = v;
    };
    uint32_t vetval[kMaxRegs / 4];  // S6: vetor inteiro já conhecido em regs[4k .. 4k+3]
    std::fill(std::begin(vetval), std::end(vetval), kNenhum);
    std::vector<uint16_t> vets;

    // S6: floats que com certeza não têm expoente 255: o que já foi preso, e as contas entre eles (quem usa
    // FPrende corta para o zero, e aí a conta para no maior finito em vez do infinito).
    std::vector<uint8_t> limpa;
    auto eh_limpa = [&](const Inst& in, bool k, uint32_t kv) -> bool {
        switch (in.op) {
            case Op::FPrende: case Op::VFPrende: case Op::FDeInt: case Op::VFDeInt: return true;
            case Op::Const: return k && (kv >> 23 & 255) != 255;
            case Op::FSoma: case Op::FSub: case Op::FMul: case Op::VFSoma: case Op::VFSub: case Op::VFMul:
            case Op::VFMax: case Op::VFMin: case Op::VMescla: return limpa[in.a] && limpa[in.b];
            case Op::VPerm: return limpa[in.a];
            case Op::VSplat: return in.larg == 32 && limpa[in.a];
            case Op::VTira: return in.larg == 32 && limpa[in.a];
            case Op::VPoe: return limpa[in.a] && limpa[in.b];
            case Op::Sel: case Op::VSel: return in.op == Op::Sel && limpa[in.b] && limpa[in.c];
            default: return false;
        }
    };
    auto emitir = [&](const Inst& in, uint8_t nbits, bool k = false, uint32_t kv = 0) {
        limpa.push_back(eh_limpa(in, k, kv));
        out.push_back(in);
        eh_k.push_back(k);
        kval.push_back(kv);
        bits.push_back(nbits);
        return (uint32_t)out.size() - 1;
    };
    auto constante = [&](uint32_t v) {
        auto it = consts.find(v);
        if (it != consts.end()) return it->second;
        Inst in;
        in.op = Op::Const;
        in.a = v;
        const uint32_t i = emitir(in, bits_de(v), true, v);
        consts[v] = i;
        return i;
    };

    // --- 1. para a frente ---
    bool terminou = false;
    for (uint32_t i = 0; i < ent.size() && !terminou; i++) {
        Inst in = ent[i];
        const InfoOp& f = info(in.op);
        uint32_t* ops[3] = {&in.a, &in.b, &in.c};
        for (int k = 0; k < f.operandos; k++) *ops[k] = novo[*ops[k]];
        auto ek = [&](int k) { return eh_k[*ops[k]] != 0; };
        auto kv = [&](int k) { return kval[*ops[k]]; };
        auto bt = [&](int k) { return bits[*ops[k]]; };

        switch (in.op) {
            case Op::Nop: break;
            case Op::Const: novo[i] = constante(in.a); break;
            case Op::LerReg:
                if (in.aux == kRegCodigoEscrito) novo[i] = emitir(in, 32);  // muda pelas escritas: sempre lê
                else if (regval[in.aux] != kNenhum) novo[i] = regval[in.aux];
                else sabe(in.aux, novo[i] = emitir(in, 32));
                break;
            case Op::EscReg:
                emitir(in, 0);
                sabe(in.aux, in.a);
                vetval[in.aux / 4] = kNenhum;
                break;
            case Op::VLerReg:
                if (vetval[in.aux / 4] != kNenhum) novo[i] = vetval[in.aux / 4];
                else vetval[in.aux / 4] = novo[i] = emitir(in, 32), vets.push_back(in.aux / 4);
                break;
            case Op::VEscReg:
                emitir(in, 0);
                for (int k = 0; k < in.larg / 32; k++) regval[in.aux + k] = kNenhum;
                vetval[in.aux / 4] = in.larg == 128 ? in.a : kNenhum;
                if (in.larg == 128) vets.push_back(in.aux / 4);
                break;
            case Op::FPrende: case Op::VFPrende:
                novo[i] = limpa[in.a] ? in.a : emitir(in, 32);
                break;
            case Op::VEsc: emitir(in, 0); break;
            case Op::Ajuda:
                novo[i] = emitir(in, 32);
                for (uint16_t r : vets) vetval[r] = kNenhum;
                vets.clear();
                for (uint16_t r : sabidos) regval[r] = kNenhum;
                sabidos.clear();
                break;
            case Op::CarryDe: case Op::OverflowDe: {
                const Inst& mae_orig = ent[ent[i].a];
                if (eh_k[in.a]) {  // a mãe virou constante: os operandos dela também eram
                    const uint32_t a = kval[novo[mae_orig.a]], b = kval[novo[mae_orig.b]], c = kval[novo[mae_orig.c]];
                    novo[i] = constante(in.op == Op::CarryDe ? carry_de(mae_orig, a, b, c) : overflow_de(mae_orig, a, b, c));
                } else {
                    novo[i] = emitir(in, 1);
                }
                break;
            }
            case Op::Ler: novo[i] = emitir(in, in.larg); break;
            case Op::LerCiclos: novo[i] = emitir(in, 32); break;   // muda a cada soma de ciclos: sempre lê
            case Op::FSoma: case Op::FSub: case Op::FMul: case Op::FDiv: case Op::FRaiz: case Op::FMulSoma: case Op::FDeInt:
            case Op::FParaInt:
                novo[i] = emitir(in, 32);
                break;
            case Op::FMenor: case Op::FMenorIg: case Op::FIgual: novo[i] = emitir(in, 1); break;
            case Op::Esc: case Op::Ciclos: case Op::CiclosV: case Op::CiclosTab: case Op::FModo: case Op::SaiK:
            case Op::EsperaIni: case Op::SaiLimite:
                emitir(in, 0);
                if (f.termina) terminou = true;
                break;
            case Op::Sai:
                if (ek(0)) in.op = Op::SaiK, in.a = kv(0), in.aux = 0;   // destino conhecido: liga direto, sem o despacho (D-249)
                emitir(in, 0);
                terminou = true;
                break;
            case Op::SaiSeK:
                if (ek(0)) {
                    if (kv(0)) {
                        Inst s;
                        s.op = Op::SaiK;
                        s.a = in.b;
                        s.aux = in.aux;
                        emitir(s, 0);
                        terminou = true;
                    }
                } else {
                    emitir(in, 0);
                }
                break;
            default: {
                if (eh_vetor(in.op)) {
                    if (in.op == Op::VMescla && in.a == in.b) novo[i] = in.a;
                    else novo[i] = emitir(in, in.op == Op::VTira ? in.larg : in.op == Op::VMascS || in.op == Op::VMascZ ? 4 : 32);
                    break;
                }
                // operação pura
                bool todos_k = true;
                for (int k = 0; k < f.operandos; k++) todos_k = todos_k && ek(k);
                if (todos_k) {
                    novo[i] = constante(avaliar(in, f.operandos > 0 ? kv(0) : 0, f.operandos > 1 ? kv(1) : 0,
                                                f.operandos > 2 ? kv(2) : 0));
                    break;
                }
                uint32_t igual_a = kNenhum;  // identidade: o resultado é um operando
                switch (in.op) {
                    case Op::Soma: case Op::Ou: case Op::Xou:
                        if (ek(1) && kv(1) == 0) igual_a = in.a;
                        else if (ek(0) && kv(0) == 0) igual_a = in.b;
                        break;
                    case Op::Sub: case Op::Shl: case Op::Shr: case Op::Sar: case Op::Ror:
                        if (ek(1) && (in.op == Op::Sub ? kv(1) : (kv(1) & 31)) == 0) igual_a = in.a;
                        else if (in.op == Op::Shr && ek(1) && (kv(1) & 31) >= bt(0)) { novo[i] = constante(0); continue; }
                        break;
                    case Op::E:
                        for (int k = 0; k < 2 && igual_a == kNenhum; k++) {
                            const int o = 1 - k;
                            if (ek(k)) {
                                if (kv(k) == 0) { igual_a = constante(0); break; }
                                if (bt(o) < 32 && (kv(k) & mascara(bt(o))) == mascara(bt(o))) igual_a = *ops[o];
                            }
                        }
                        break;
                    case Op::Sel:
                        if (ek(0)) igual_a = kv(0) ? in.b : in.c;
                        else if (in.b == in.c) igual_a = in.b;
                        break;
                    default: break;
                }
                if (igual_a != kNenhum) {
                    novo[i] = igual_a;
                    break;
                }
                uint8_t nb = 32;
                switch (in.op) {
                    case Op::Igual: case Op::Dif: case Op::MenorU: case Op::MenorS: nb = 1; break;
                    case Op::SomaF: case Op::SubF: nb = in.larg; break;
                    case Op::E: nb = std::min(bt(0), bt(1)); break;
                    case Op::Ou: case Op::Xou: nb = std::max(bt(0), bt(1)); break;
                    case Op::Soma: nb = (uint8_t)std::min(32, std::max(bt(0), bt(1)) + 1); break;
                    case Op::Shr: nb = ek(1) ? (uint8_t)std::max(0, (int)bt(0) - (int)(kv(1) & 31)) : bt(0); break;
                    case Op::Shl: nb = ek(1) ? (uint8_t)std::min(32u, bt(0) + (kv(1) & 31)) : 32; break;
                    case Op::Sel: nb = std::max(bt(1), bt(2)); break;
                    default: nb = 32; break;
                }
                novo[i] = emitir(in, nb);
                break;
            }
        }
    }

    // --- 2. escritas de registrador sobrescritas ---
    // coberto[r] == geracao: r ainda vai ser escrito antes de alguém ler ou o bloco sair.
    uint32_t coberto[kMaxRegs] = {}, geracao = 1;
    for (size_t j = out.size(); j-- > 0;) {
        Inst& in = out[j];
        switch (in.op) {
            case Op::Sai: case Op::SaiK: case Op::SaiSeK: case Op::SaiLimite: case Op::Ajuda: geracao++; break;
            case Op::EscReg:
                if (coberto[in.aux] == geracao) in.op = Op::Nop;
                else coberto[in.aux] = geracao;
                break;
            case Op::LerReg: coberto[in.aux] = 0; break;
            case Op::VEscReg: {
                bool todos = true;
                for (int k = 0; k < in.larg / 32; k++) todos = todos && coberto[in.aux + k] == geracao;
                if (todos) { in.op = Op::Nop; break; }
                for (int k = 0; k < in.larg / 32; k++) coberto[in.aux + k] = geracao;
                break;
            }
            case Op::VLerReg: for (int k = 0; k < 4; k++) coberto[in.aux + k] = 0; break;
            default: break;
        }
    }

    // --- 3. código morto ---
    std::vector<uint8_t> vivo(out.size(), 0);
    for (size_t j = out.size(); j-- > 0;) {
        const Inst& in = out[j];
        const InfoOp& f = info(in.op);
        if (in.op == Op::Nop) continue;
        if (f.efeito) vivo[j] = 1;
        if (!vivo[j]) continue;
        const uint32_t ops[3] = {in.a, in.b, in.c};
        for (int k = 0; k < f.operandos; k++) vivo[ops[k]] = 1;
    }

    // --- compactação ---
    std::vector<uint32_t> ren(out.size(), kNenhum);
    std::vector<Inst> fim;
    fim.reserve(out.size());
    for (size_t j = 0; j < out.size(); j++) {
        if (!vivo[j] || out[j].op == Op::Nop) continue;
        Inst in = out[j];
        const InfoOp& f = info(in.op);
        uint32_t* ops[3] = {&in.a, &in.b, &in.c};
        for (int k = 0; k < f.operandos; k++) *ops[k] = ren[*ops[k]];
        ren[j] = (uint32_t)fim.size();
        fim.push_back(in);
    }
    bl.insts.swap(fim);
    est.depois = (uint32_t)bl.insts.size();
    return est;
}

}  // namespace rhemu::jit
