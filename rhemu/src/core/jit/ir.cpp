#include "ir.hpp"

#include <cstdio>

#include "contexto.hpp"

namespace rhemu::jit {

namespace {
constexpr InfoOp kInfo[(int)Op::Total] = {
    //  nome         ops tipo        efeito chama pseudo termina
    {"nop",          0, Tipo::Nada, false, false, false, false},
    {"const",        0, Tipo::I32,  false, false, false, false},
    {"lerreg",       0, Tipo::I32,  false, false, false, false},
    {"escreg",       1, Tipo::Nada, true,  false, false, false},
    {"soma",         2, Tipo::I32,  false, false, false, false},
    {"sub",          2, Tipo::I32,  false, false, false, false},
    {"e",            2, Tipo::I32,  false, false, false, false},
    {"ou",           2, Tipo::I32,  false, false, false, false},
    {"xou",          2, Tipo::I32,  false, false, false, false},
    {"shl",          2, Tipo::I32,  false, false, false, false},
    {"shr",          2, Tipo::I32,  false, false, false, false},
    {"sar",          2, Tipo::I32,  false, false, false, false},
    {"mul",          2, Tipo::I32,  false, false, false, false},
    {"nao",          1, Tipo::I32,  false, false, false, false},
    {"igual",        2, Tipo::I32,  false, false, false, false},
    {"dif",          2, Tipo::I32,  false, false, false, false},
    {"menoru",       2, Tipo::I32,  false, false, false, false},
    {"menors",       2, Tipo::I32,  false, false, false, false},
    {"sel",          3, Tipo::I32,  false, false, false, false},
    {"ext8s",        1, Tipo::I32,  false, false, false, false},
    {"ext16s",       1, Tipo::I32,  false, false, false, false},
    {"somaf",        3, Tipo::I32,  false, false, false, false},
    {"subf",         3, Tipo::I32,  false, false, false, false},
    {"carryde",      1, Tipo::I32,  false, false, true,  false},
    {"overflowde",   1, Tipo::I32,  false, false, true,  false},
    {"ler",          1, Tipo::I32,  true,  true,  false, false},  // ler um chip tem efeito
    {"esc",          2, Tipo::Nada, true,  true,  false, false},
    {"ciclos",       0, Tipo::Nada, true,  false, false, false},
    {"ciclosv",      1, Tipo::Nada, true,  false, false, false},
    {"ajuda",        2, Tipo::I32,  true,  true,  false, false},
    {"saisek",       1, Tipo::Nada, true,  false, false, false},
    {"saik",         0, Tipo::Nada, true,  false, false, true},
    {"sai",          1, Tipo::Nada, true,  false, false, true},
    {"mulaltou",     2, Tipo::I32,  false, false, false, false},
    {"mulaltos",     2, Tipo::I32,  false, false, false, false},
    {"ror",          2, Tipo::I32,  false, false, false, false},
    {"ciclostab",    1, Tipo::Nada, true,  false, false, false},
    {"fsoma",        2, Tipo::I32,  false, false, false, false},
    {"fsub",         2, Tipo::I32,  false, false, false, false},
    {"fmul",         2, Tipo::I32,  false, false, false, false},
    {"fdiv",         2, Tipo::I32,  false, false, false, false},
    {"fraiz",        1, Tipo::I32,  false, false, false, false},
    {"fmulsoma",     3, Tipo::I32,  false, false, false, false},
    {"fmenor",       2, Tipo::I32,  false, false, false, false},
    {"fmenorig",     2, Tipo::I32,  false, false, false, false},
    {"figual",       2, Tipo::I32,  false, false, false, false},
    {"fdeint",       1, Tipo::I32,  false, false, false, false},
    {"fparaint",     1, Tipo::I32,  false, false, false, false},
    {"fmodo",        1, Tipo::Nada, true,  false, false, false},
    {"fprende",      1, Tipo::I32,  false, false, false, false},
    {"esperaini",    0, Tipo::Nada, true,  false, false, false},
    {"sailimite",    0, Tipo::Nada, true,  false, false, false},
    {"lerciclos",    0, Tipo::I32,  false, false, false, false},
};
constexpr InfoOp kInfoV[(int)Op::VTotal - (int)Op::VetorPrimeira] = {
    {"vlerreg",      0, Tipo::V128, false, false, false, false},
    {"vescreg",      1, Tipo::Nada, true,  false, false, false},
    {"vler",         1, Tipo::V128, true,  true,  false, false},
    {"vesc",         2, Tipo::Nada, true,  true,  false, false},
    {"vsplat",       1, Tipo::V128, false, false, false, false},
    {"vtira",        1, Tipo::I32,  false, false, false, false},
    {"vpoe",         2, Tipo::V128, false, false, false, false},
    {"ve",           2, Tipo::V128, false, false, false, false},
    {"vou",          2, Tipo::V128, false, false, false, false},
    {"vxou",         2, Tipo::V128, false, false, false, false},
    {"vnao",         1, Tipo::V128, false, false, false, false},
    {"vsel",         3, Tipo::V128, false, false, false, false},
    {"vmescla",      2, Tipo::V128, false, false, false, false},
    {"vsoma",        2, Tipo::V128, false, false, false, false},
    {"vsub",         2, Tipo::V128, false, false, false, false},
    {"vsomass",      2, Tipo::V128, false, false, false, false},
    {"vsomasu",      2, Tipo::V128, false, false, false, false},
    {"vsubss",       2, Tipo::V128, false, false, false, false},
    {"vsubsu",       2, Tipo::V128, false, false, false, false},
    {"vigual",       2, Tipo::V128, false, false, false, false},
    {"vmaiors",      2, Tipo::V128, false, false, false, false},
    {"vmaxs",        2, Tipo::V128, false, false, false, false},
    {"vmins",        2, Tipo::V128, false, false, false, false},
    {"vabsss",       1, Tipo::V128, false, false, false, false},
    {"vshl",         1, Tipo::V128, false, false, false, false},
    {"vshr",         1, Tipo::V128, false, false, false, false},
    {"vsar",         1, Tipo::V128, false, false, false, false},
    {"vzip1",        2, Tipo::V128, false, false, false, false},
    {"vzip2",        2, Tipo::V128, false, false, false, false},
    {"vuzp1",        2, Tipo::V128, false, false, false, false},
    {"vuzp2",        2, Tipo::V128, false, false, false, false},
    {"vperm",        1, Tipo::V128, false, false, false, false},
    {"vpermh",       1, Tipo::V128, false, false, false, false},
    {"vfsoma",       2, Tipo::V128, false, false, false, false},
    {"vfsub",        2, Tipo::V128, false, false, false, false},
    {"vfmul",        2, Tipo::V128, false, false, false, false},
    {"vfprende",     1, Tipo::V128, false, false, false, false},
    {"vfmax",        2, Tipo::V128, false, false, false, false},
    {"vfmin",        2, Tipo::V128, false, false, false, false},
    {"vfdeint",      1, Tipo::V128, false, false, false, false},
    {"vfparaint",    1, Tipo::V128, false, false, false, false},
    {"vmascs",       1, Tipo::I32,  false, false, false, false},
    {"vmascz",       1, Tipo::I32,  false, false, false, false},
    {"vmul",          2, Tipo::V128, false, false, false, false},
    {"vmulls",        2, Tipo::V128, false, false, false, false},
    {"vmullu",        2, Tipo::V128, false, false, false, false},
    {"vmacls",        3, Tipo::V128, false, false, false, false},
    {"valargs",       1, Tipo::V128, false, false, false, false},
    {"valargu",       1, Tipo::V128, false, false, false, false},
    {"vsomalu",       2, Tipo::V128, false, false, false, false},
    {"vsubls",        2, Tipo::V128, false, false, false, false},
    {"vsomasar",      2, Tipo::V128, false, false, false, false},
    {"vsomashr",      2, Tipo::V128, false, false, false, false},
    {"vsararr",       1, Tipo::V128, false, false, false, false},
    {"vestreitass",   2, Tipo::V128, false, false, false, false},
    {"vtrocab",       1, Tipo::V128, false, false, false, false},
    {"vdup",          1, Tipo::V128, false, false, false, false},
    {"vtrn1",         2, Tipo::V128, false, false, false, false},
    {"vtrn2",         2, Tipo::V128, false, false, false, false},
    {"vmaioru",       2, Tipo::V128, false, false, false, false},
    {"vjunta",        3, Tipo::V128, false, false, false, false},
    {"vmasc16",      1, Tipo::I32,  false, false, false, false},
};
const InfoOp kInvalida = {"invalida", 0, Tipo::Nada, true, false, false, false};
}  // namespace

const InfoOp& info(Op op) {
    if (eh_vetor(op)) return kInfoV[(int)op - (int)Op::VetorPrimeira];
    return (int)op < (int)Op::Total ? kInfo[(int)op] : kInvalida;
}

Tipo tipo_operando(Op op, int k) {
    if (!eh_vetor(op) || op == Op::VLer || op == Op::VSplat) return Tipo::I32;
    if (op == Op::VEsc) return k == 0 ? Tipo::I32 : Tipo::V128;
    if (op == Op::VPoe) return k == 0 ? Tipo::V128 : Tipo::I32;
    if (op == Op::VJunta) return k < 2 ? Tipo::V128 : Tipo::I32;
    return Tipo::V128;
}

uint32_t Montador::emitir(Op op, uint32_t a, uint32_t b, uint32_t c, uint16_t aux, uint8_t larg) {
    Inst in;
    in.op = op;
    in.a = a;
    in.b = b;
    in.c = c;
    in.aux = aux;
    in.larg = larg;
    b_.insts.push_back(in);
    return (uint32_t)b_.insts.size() - 1;
}

void Montador::fim_instrucao(uint32_t prox_pc) {
    if (!escreveu_) return;
    escreveu_ = false;
    sai_se(ler(kRegCodigoEscrito), prox_pc);
}

bool validar(const Bloco& b, std::string* erro) {
    auto falha = [&](uint32_t i, const char* msg) {
        if (erro) {
            char t[160];
            std::snprintf(t, sizeof t, "instrução %u (%s): %s", i,
                          i < b.insts.size() ? info(b.insts[i].op).nome : "?", msg);
            *erro = t;
        }
        return false;
    };
    const uint32_t n = (uint32_t)b.insts.size();
    if (n == 0) return falha(0, "bloco vazio");
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = b.insts[i];
        if ((int)in.op >= (int)Op::Total && !eh_vetor(in.op)) return falha(i, "operação inválida");
        const InfoOp& f = info(in.op);
        const uint32_t ops[3] = {in.a, in.b, in.c};
        for (int k = 0; k < f.operandos; k++) {
            if (ops[k] >= i) return falha(i, "operando não é um valor anterior");
            if (info(b.insts[ops[k]].op).tipo != tipo_operando(in.op, k)) return falha(i, "operando do tipo errado");
        }
        if (f.pseudo) {
            Op mae = b.insts[in.a].op;
            if (mae != Op::SomaF && mae != Op::SubF) return falha(i, "pseudo-operação fora de SomaF/SubF");
        }
        if (in.op == Op::SomaF || in.op == Op::SubF || in.op == Op::Ler || in.op == Op::Esc)
            if (in.larg != 8 && in.larg != 16 && in.larg != 32) return falha(i, "largura inválida");
        if ((in.op == Op::LerReg || in.op == Op::EscReg) && in.aux >= kMaxRegs) return falha(i, "registrador fora do contexto");
        if ((in.op == Op::VLerReg || in.op == Op::VEscReg) && (in.aux % 4 || in.aux + 4 > kMaxRegs)) return falha(i, "vetor fora do contexto");
        if ((in.op == Op::VLer || in.op == Op::VEsc || in.op == Op::VEscReg) && in.larg != 64 && in.larg != 128) return falha(i, "largura inválida");
        if (in.op == Op::EsperaIni && i) return falha(i, "o laço de espera não começa no começo do bloco");
        if ((in.op == Op::SaiSeK || in.op == Op::SaiK) && in.aux && b.insts[0].op != Op::EsperaIni) return falha(i, "volta de um laço de espera sem o começo");
        if (in.op == Op::Ajuda && in.aux >= kMaxAjudas) return falha(i, "ajuda fora do contexto");
        if (in.op == Op::FParaInt && in.aux > 4) return falha(i, "arredondamento inválido");
        if (f.termina != (i + 1 == n)) return falha(i, f.termina ? "saída no meio do bloco" : "bloco não termina em SaiK/Sai");
    }
    return true;
}

std::string listar(const Bloco& b) {
    std::string s;
    char t[160];
    std::snprintf(t, sizeof t, "bloco pc=%X bytes=%u instr=%u\n", b.pc, b.bytes, b.instrucoes);
    s += t;
    for (uint32_t i = 0; i < b.insts.size(); i++) {
        const Inst& in = b.insts[i];
        const InfoOp& f = info(in.op);
        if (in.op == Op::Nop) continue;
        int k = std::snprintf(t, sizeof t, "  %3u = %-10s", i, f.nome);
        switch (in.op) {
            case Op::Const: k += std::snprintf(t + k, sizeof t - k, " #%X", in.a); break;
            case Op::LerReg: k += std::snprintf(t + k, sizeof t - k, " r%u", in.aux); break;
            case Op::EscReg: k += std::snprintf(t + k, sizeof t - k, " r%u, v%u", in.aux, in.a); break;
            case Op::Ciclos: k += std::snprintf(t + k, sizeof t - k, " +%u", in.a); break;
            case Op::SaiK: k += std::snprintf(t + k, sizeof t - k, " -> %X%s", in.a, in.aux ? " (espera)" : ""); break;
            case Op::SaiLimite: k += std::snprintf(t + k, sizeof t - k, " -> %X", in.a); break;
            case Op::SaiSeK: k += std::snprintf(t + k, sizeof t - k, " v%u -> %X%s", in.a, in.b, in.aux ? " (espera)" : ""); break;
            default: {
                const uint32_t ops[3] = {in.a, in.b, in.c};
                for (int j = 0; j < f.operandos; j++) k += std::snprintf(t + k, sizeof t - k, "%sv%u", j ? ", " : " ", ops[j]);
                if (in.op == Op::SomaF || in.op == Op::SubF || in.op == Op::Ler || in.op == Op::Esc)
                    k += std::snprintf(t + k, sizeof t - k, " (%u bits)", in.larg);
                if (eh_vetor(in.op)) k += std::snprintf(t + k, sizeof t - k, " (%u bits, aux %u)", in.larg, in.aux);
                if (in.op == Op::Ajuda) k += std::snprintf(t + k, sizeof t - k, " [ajuda %u]", in.aux);
            }
        }
        s += t;
        s += '\n';
    }
    return s;
}

}  // namespace rhemu::jit
