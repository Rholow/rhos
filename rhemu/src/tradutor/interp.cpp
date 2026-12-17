#include "interp.h"

namespace rh::tr {

uint32_t interpretar(const Bloco& b, Contexto& ctx, std::vector<uint32_t>& v) {
    const size_t n = b.insts.size();
    if (v.size() < n) v.resize(n);
    for (size_t i = 0; i < n; i++) {
        const Inst& in = b.insts[i];
        const uint32_t x = in.a, y = in.b;
        switch (in.op) {
            case Op::Nop: break;
            case Op::Const: v[i] = x; break;
            case Op::LerReg: v[i] = ctx.regs[in.aux]; break;
            case Op::EscReg: ctx.regs[in.aux] = v[x]; break;
            case Op::Soma: v[i] = v[x] + v[y]; break;
            case Op::Sub: v[i] = v[x] - v[y]; break;
            case Op::E: v[i] = v[x] & v[y]; break;
            case Op::Ou: v[i] = v[x] | v[y]; break;
            case Op::Xou: v[i] = v[x] ^ v[y]; break;
            case Op::Shl: v[i] = v[x] << (v[y] & 31); break;
            case Op::Shr: v[i] = v[x] >> (v[y] & 31); break;
            case Op::Sar: v[i] = (uint32_t)((int32_t)v[x] >> (v[y] & 31)); break;
            case Op::Mul: v[i] = v[x] * v[y]; break;
            case Op::Nao: v[i] = ~v[x]; break;
            case Op::Igual: v[i] = v[x] == v[y]; break;
            case Op::Dif: v[i] = v[x] != v[y]; break;
            case Op::MenorU: v[i] = v[x] < v[y]; break;
            case Op::MenorS: v[i] = (int32_t)v[x] < (int32_t)v[y]; break;
            case Op::Sel: v[i] = v[x] ? v[y] : v[in.c]; break;
            case Op::Ext8s: v[i] = (uint32_t)(int32_t)(int8_t)v[x]; break;
            case Op::Ext16s: v[i] = (uint32_t)(int32_t)(int16_t)v[x]; break;
            case Op::Ler8: v[i] = ctx.ler8(ctx.usuario, v[x]); break;
            case Op::Ler16: v[i] = ctx.ler16(ctx.usuario, v[x]); break;
            case Op::Ler32: v[i] = ctx.ler32(ctx.usuario, v[x]); break;
            case Op::Esc8: ctx.esc8(ctx.usuario, v[x], v[y]); break;
            case Op::Esc16: ctx.esc16(ctx.usuario, v[x], v[y]); break;
            case Op::Esc32: ctx.esc32(ctx.usuario, v[x], v[y]); break;
            case Op::Ajuda: v[i] = ctx.ajudas[in.aux](&ctx, v[x], v[y]); break;
            case Op::SaiSe:
                if (v[x]) return v[y];
                break;
            case Op::Sai: return v[x];
            case Op::Total: break;
        }
    }
    return 0;  // validar() garante que não chega aqui
}

}  // namespace rh::tr
