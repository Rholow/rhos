#include "interp.hpp"

#include "fp_host.hpp"
#include "otimizador.hpp"

namespace rhemu::jit {

uint32_t interpretar(const Bloco& b, Contexto& ctx, std::vector<uint32_t>& v) {
    const uint32_t n = (uint32_t)b.insts.size();
    if (v.size() < n) v.resize(n);
    const uint32_t pm = (1u << ctx.bits_pagina) - 1;
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = b.insts[i];
        switch (in.op) {
            case Op::Nop: break;
            case Op::Const: v[i] = in.a; break;
            case Op::LerReg: v[i] = ctx.regs[in.aux]; break;
            case Op::EscReg: ctx.regs[in.aux] = v[in.a]; break;
            case Op::CarryDe: case Op::OverflowDe: {
                const Inst& mae = b.insts[in.a];
                v[i] = in.op == Op::CarryDe ? carry_de(mae, v[mae.a], v[mae.b], v[mae.c])
                                            : overflow_de(mae, v[mae.a], v[mae.b], v[mae.c]);
                break;
            }
            case Op::Ler: {
                const uint32_t end = v[in.a] & ctx.mascara_end;
                const uint32_t nb = in.larg >> 3;
                const uint8_t* p = (end & (nb - 1)) == 0 ? ctx.ler_pag[end >> ctx.bits_pagina] : nullptr;
                v[i] = p ? ler_direto(p + (end & pm), nb, ctx.grande_endian) : ctx.ler_lento(&ctx, end, in.larg);
                break;
            }
            case Op::Esc: {
                const uint32_t end = v[in.a] & ctx.mascara_end;
                const uint32_t val = in.larg == 32 ? v[in.b] : v[in.b] & ((1u << in.larg) - 1);
                const uint32_t nb = in.larg >> 3;
                uint8_t* p = (end & (nb - 1)) == 0 ? ctx.esc_pag[end >> ctx.bits_pagina] : nullptr;
                if (p) esc_direto(p + (end & pm), nb, val, ctx.grande_endian);
                else ctx.esc_lento(&ctx, end, val, in.larg);
                break;
            }
            case Op::Ciclos: ctx.ciclos += in.a; break;
            case Op::CiclosV: ctx.ciclos += v[in.a]; break;
            case Op::CiclosTab: ctx.ciclos += in.b * (uint32_t)ctx.espera[in.aux][(v[in.a] >> 24) & 15]; break;
            case Op::Ajuda: v[i] = ctx.ajudas[in.aux](&ctx, v[in.a], v[in.b]); break;
            case Op::FModo: ctx.fp_modo = v[in.a]; fp_aplicar(ctx.fp_modo); break;
            case Op::FSoma: case Op::FSub: case Op::FMul: case Op::FDiv: case Op::FRaiz: case Op::FMulSoma: case Op::FMenor:
            case Op::FMenorIg: case Op::FIgual: case Op::FDeInt: case Op::FParaInt:
                v[i] = fp_avaliar(in, v[in.a], v[in.b], v[in.c]);
                break;
            case Op::SaiSeK: if (v[in.a]) return in.b; break;
            case Op::SaiK: return in.a;
            case Op::Sai: return v[in.a];
            default: v[i] = avaliar(in, v[in.a], v[in.b], v[in.c]); break;
        }
    }
    return 0;  // validar() garante que não chega aqui
}

}  // namespace rhemu::jit
