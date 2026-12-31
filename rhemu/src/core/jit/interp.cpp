#include "interp.hpp"

#include <cstring>

#include "fp_host.hpp"
#include "otimizador.hpp"
#include "vetor.hpp"

namespace rhemu::jit {

uint32_t interpretar(const Bloco& b, Contexto& ctx, std::vector<uint32_t>& v) {
    const uint32_t n = (uint32_t)b.insts.size();
    if (v.size() < n) v.resize(n);
    const uint32_t pm = (1u << ctx.bits_pagina) - 1;
    static thread_local std::vector<Vet> vv;  // S6: os valores V128 (um interpretador por thread)
    if (vv.size() < v.size()) vv.resize(v.size());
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
                if (in.aux) {
                    const uint32_t end = v[in.a] & ctx.local_masc, nb = in.larg >> 3;
                    v[i] = end + nb <= ctx.local_masc + 1 ? ler_direto(ctx.ram + end, nb, ctx.grande_endian) : ctx.ler_lento(&ctx, end, in.larg | kLargLocal);
                    break;
                }
                const uint32_t end = v[in.a] & ctx.mascara_end;
                const uint32_t nb = in.larg >> 3;
                const uint8_t* p = (end & (nb - 1)) == 0 ? ctx.ler_pag[end >> ctx.bits_pagina] : nullptr;
                v[i] = p ? ler_direto(p + (end & pm), nb, ctx.grande_endian) : ctx.ler_lento(&ctx, end, in.larg);
                break;
            }
            case Op::Esc: {
                if (in.aux) {
                    const uint32_t end = v[in.a] & ctx.local_masc, nb = in.larg >> 3;
                    const uint32_t val = in.larg == 32 ? v[in.b] : v[in.b] & ((1u << in.larg) - 1);
                    if (ctx.local_livre && end + nb <= ctx.local_masc + 1) esc_direto(ctx.ram + end, nb, val, ctx.grande_endian);
                    else ctx.esc_lento(&ctx, end, val, in.larg | kLargLocal);
                    break;
                }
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
            case Op::LerCiclos: v[i] = ctx.ciclos; break;
            case Op::CiclosTab: ctx.ciclos += in.b * (uint32_t)ctx.espera[in.aux][(v[in.a] >> 24) & 15]; break;
            case Op::Ajuda: v[i] = ctx.ajudas[in.aux](&ctx, v[in.a], v[in.b]); break;
            case Op::FModo: ctx.fp_modo = v[in.a]; fp_aplicar(ctx.fp_modo); break;
            case Op::FSoma: case Op::FSub: case Op::FMul: case Op::FDiv: case Op::FRaiz: case Op::FMulSoma: case Op::FMenor:
            case Op::FMenorIg: case Op::FIgual: case Op::FDeInt: case Op::FParaInt: case Op::FPrende:
                v[i] = fp_avaliar(in, v[in.a], v[in.b], v[in.c]);
                break;
            case Op::VLerReg: std::memcpy(&vv[i], ctx.regs + in.aux, 16); break;
            case Op::VEscReg: std::memcpy(ctx.regs + in.aux, &vv[in.a], in.larg / 8); break;
            case Op::VLer: case Op::VEsc: {
                if (in.aux) {
                    const uint32_t end = v[in.a] & ctx.local_masc, nb = in.larg >> 3;
                    const bool cabe = end + nb <= ctx.local_masc + 1;
                    if (in.op == Op::VLer) {
                        vv[i] = Vet{};
                        if (cabe) std::memcpy(&vv[i], ctx.ram + end, nb);
                        else ctx.vler_lento(&ctx, end, in.larg | kLargLocal), std::memcpy(&vv[i], ctx.vet, nb);
                    } else if (cabe && ctx.local_livre) std::memcpy(ctx.ram + end, &vv[in.b], nb);
                    else std::memcpy(ctx.vet, &vv[in.b], 16), ctx.vesc_lento(&ctx, end, in.larg | kLargLocal);
                    break;
                }
                const uint32_t nb = in.larg >> 3, end = v[in.a] & ctx.mascara_end & ~(nb - 1);
                if (in.op == Op::VLer) {
                    vv[i] = Vet{};
                    if (const uint8_t* p = ctx.ler_pag[end >> ctx.bits_pagina]) std::memcpy(&vv[i], p + (end & pm), nb);
                    else ctx.vler_lento(&ctx, end, in.larg), std::memcpy(&vv[i], ctx.vet, nb);
                } else {
                    if (uint8_t* p = ctx.esc_pag[end >> ctx.bits_pagina]) std::memcpy(p + (end & pm), &vv[in.b], nb);
                    else std::memcpy(ctx.vet, &vv[in.b], 16), ctx.vesc_lento(&ctx, end, in.larg);
                }
                break;
            }
            case Op::EsperaIni: ctx.espera_ini = ctx.ciclos, ctx.espera_viva = ctx.espera_liga; break;
            case Op::SaiLimite: if (passou(ctx.ciclos, ctx.limite)) return in.a; break;
            case Op::SaiSeK:
                if (!v[in.a]) break;
                if (in.aux && ctx.espera_viva) ctx.pular(&ctx);
                return in.b;
            case Op::SaiK:
                if (in.aux && ctx.espera_viva) ctx.pular(&ctx);
                return in.a;
            case Op::Sai: return v[in.a];
            default:
                if (eh_vetor(in.op)) {
                    static const Vet zero{};
                    const int n = info(in.op).operandos;
                    const auto w = [&](int k, uint32_t o) -> const Vet& { return k < n && tipo_operando(in.op, k) == Tipo::V128 ? vv[o] : zero; };
                    const Vet r = vetor_avaliar(in, w(0, in.a), w(1, in.b), w(2, in.c), in.op == Op::VSplat ? v[in.a] : in.op == Op::VPoe ? v[in.b] : in.op == Op::VJunta ? v[in.c] : 0);
                    if (info(in.op).tipo == Tipo::I32) v[i] = r.w[0];
                    else vv[i] = r;
                    break;
                }
                v[i] = avaliar(in, v[in.a], v[in.b], v[in.c]); break;
        }
    }
    return 0;  // validar() garante que não chega aqui
}

}  // namespace rhemu::jit
