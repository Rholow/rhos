#include "ir.h"

#include <cstdio>

namespace rh::tr {

uint32_t Montador::emitir(Op op, uint32_t a, uint32_t b, uint32_t c, uint16_t aux) {
    Inst i;
    i.op = op;
    i.aux = aux;
    i.a = a;
    i.b = b;
    i.c = c;
    b_.insts.push_back(i);
    return (uint32_t)b_.insts.size() - 1;
}

bool op_tem_efeito(Op op) {
    switch (op) {
        case Op::EscReg:
        case Op::Ler8: case Op::Ler16: case Op::Ler32:  // leitura de E/S pode mudar o hardware
        case Op::Esc8: case Op::Esc16: case Op::Esc32:
        case Op::Ajuda:
        case Op::SaiSe:
        case Op::Sai:
            return true;
        default:
            return false;
    }
}

int op_operandos(Op op) {
    switch (op) {
        case Op::Nop: case Op::Const: case Op::LerReg: return 0;
        case Op::EscReg: case Op::Nao: case Op::Ext8s: case Op::Ext16s:
        case Op::Ler8: case Op::Ler16: case Op::Ler32: case Op::Sai: return 1;
        case Op::Sel: return 3;
        default: return 2;
    }
}

const char* op_nome(Op op) {
    static const char* nomes[] = {
        "nop", "const", "lerreg", "escreg", "soma", "sub", "e", "ou", "xou", "shl", "shr", "sar",
        "mul", "nao", "igual", "dif", "menoru", "menors", "sel", "ext8s", "ext16s", "ler8", "ler16",
        "ler32", "esc8", "esc16", "esc32", "ajuda", "saise", "sai"};
    static_assert(sizeof(nomes) / sizeof(nomes[0]) == (size_t)Op::Total, "faltou nome de Op");
    return (size_t)op < (size_t)Op::Total ? nomes[(size_t)op] : "?";
}

bool validar(const Bloco& b, std::string* erro) {
    auto falha = [&](size_t i, const char* m) {
        if (erro) {
            char t[96];
            std::snprintf(t, sizeof t, "inst %zu: %s", i, m);
            *erro = t;
        }
        return false;
    };
    if (b.insts.empty()) return falha(0, "bloco vazio");
    for (size_t i = 0; i < b.insts.size(); i++) {
        const Inst& in = b.insts[i];
        if ((size_t)in.op >= (size_t)Op::Total) return falha(i, "operação desconhecida");
        int n = op_operandos(in.op);
        const uint32_t ops[3] = {in.a, in.b, in.c};
        for (int k = 0; k < n; k++) {
            if (ops[k] >= i) return falha(i, "operando não vem antes");
            if (b.insts[ops[k]].op == Op::Nop) return falha(i, "operando é nop");
        }
        if ((in.op == Op::LerReg || in.op == Op::EscReg) && in.aux >= 64) return falha(i, "registrador >= 64");
        if (in.op == Op::Ajuda && in.aux >= 32) return falha(i, "ajuda >= 32");
    }
    if (b.insts.back().op != Op::Sai) return falha(b.insts.size() - 1, "bloco não termina em sai");
    return true;
}

std::string listar(const Bloco& b) {
    std::string s;
    char t[128];
    std::snprintf(t, sizeof t, "bloco pc=%08x bytes=%u nivel=%d\n", b.pc, b.bytes, (int)b.nivel);
    s += t;
    for (size_t i = 0; i < b.insts.size(); i++) {
        const Inst& in = b.insts[i];
        if (in.op == Op::Nop) continue;
        switch (in.op) {
            case Op::Const: std::snprintf(t, sizeof t, "  v%zu = const 0x%x\n", i, in.a); break;
            case Op::LerReg: std::snprintf(t, sizeof t, "  v%zu = r%u\n", i, in.aux); break;
            case Op::EscReg: std::snprintf(t, sizeof t, "  r%u = v%u\n", in.aux, in.a); break;
            case Op::Ajuda: std::snprintf(t, sizeof t, "  v%zu = ajuda%u v%u v%u\n", i, in.aux, in.a, in.b); break;
            default: {
                int n = op_operandos(in.op);
                if (n == 1) std::snprintf(t, sizeof t, "  v%zu = %s v%u\n", i, op_nome(in.op), in.a);
                else if (n == 2) std::snprintf(t, sizeof t, "  v%zu = %s v%u v%u\n", i, op_nome(in.op), in.a, in.b);
                else std::snprintf(t, sizeof t, "  v%zu = %s v%u v%u v%u\n", i, op_nome(in.op), in.a, in.b, in.c);
            }
        }
        s += t;
    }
    return s;
}

}  // namespace rh::tr
