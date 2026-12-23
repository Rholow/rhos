#include "tradutor.hpp"

namespace rhemu::mips {
using namespace rhemu::jit;

namespace {

enum class Tipo { Normal, Desvio, Salto, SaltoReg, Excecao, FimBloco, Invalida };

// Classifica para saber se é desvio (o delay slot de um desvio não pode ser outro desvio).
bool eh_desvio(uint32_t i) {
    const uint32_t op = op_de(i);
    if (op == 0) return fn_de(i) == 0x08 || fn_de(i) == 0x09;
    return op == 0x01 || (op >= 0x02 && op <= 0x07);
}

class Montagem {
public:
    explicit Montagem(Bloco& b) : m(b) {}
    Montador m;

    // Load pendente (atraso de load) dentro do bloco.
    uint32_t pend_reg = 0, pend_val = 0;
    bool cancelado = false;

    uint32_t R(uint32_t x) { return x ? m.ler((uint16_t)x) : m.k(0); }
    void W(uint32_t d, uint32_t v) {
        if (!d) return;
        m.esc((uint16_t)d, v);
        if (d == pend_reg) cancelado = true;
    }
    // Fim da instrução: o load da instrução anterior entra (se a instrução não escreveu o mesmo registrador).
    void fechar_pendente() {
        if (pend_reg && !cancelado) m.esc((uint16_t)pend_reg, pend_val);
        pend_reg = 0;
        cancelado = false;
    }
};

}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1, mask_end = mapa.mascara_end();
    Montagem g(b);
    Montador& m = g.m;

    if (pc0 & 3) {  // busca desalinhada: o bloco é a própria exceção
        m.ciclos(1);
        m.esc(BADV, m.k(pc0));
        m.sai(m.ajuda(AjExcecao, m.k(ExcAdEL), m.k(pc0)));
        b.instrucoes = 1;
        return true;
    }

    auto buscar = [&](uint32_t pc, uint32_t& inst) -> bool {
        const uint32_t fis = pc & mask_end, pg = fis >> bits;
        const uint8_t* p = mapa.de_codigo()[pg];
        if (!p) return false;
        const uint32_t off = fis & mask_pag;
        if (off + 4 > (1u << bits)) return false;
        inst = (uint32_t)p[off] | (uint32_t)p[off + 1] << 8 | (uint32_t)p[off + 2] << 16 | (uint32_t)p[off + 3] << 24;
        for (auto& t : b.trechos)
            if (t.pagina == pg) {
                if (off < t.ini) t.ini = off;
                if (off + 4 > t.fim) t.fim = off + 4;
                return true;
            }
        b.trechos.push_back(Trecho{pg, p, off, off + 4});
        return true;
    };

    // Valor do próximo PC depois do delay slot (desvio): constante ou valor da IR.
    bool tem_desvio = false, desvio_cond = false, desvio_reg = false;
    uint32_t alvo_k = 0, cond_v = 0, alvo_v = 0, pc_desvio = 0;
    uint32_t ov_v = 0, vec_v = 0;  // estouro do ADD/ADDI/SUB: termina com saída calculada
    bool tem_ov = false;

    uint32_t pc = pc0;
    bool fim = false;
    while (!fim) {
        uint32_t i = 0;
        if (!buscar(pc, i)) break;
        const bool no_slot = tem_desvio;
        if (!no_slot) {
            if (b.instrucoes >= max_instrucoes && !g.pend_reg) break;
            if (eh_desvio(i)) {
                uint32_t prox = 0;
                if (!buscar(pc + 4, prox)) break;  // o delay slot fora da memória direta: o interpretador faz
                if (eh_desvio(prox)) {             // desvio no delay slot de outro desvio: só o interpretador
                    if (b.instrucoes == 0) return false;
                    break;
                }
            }
        }
        b.instrucoes++;
        b.bytes += 4;
        m.ciclos(1 + custo_extra(i, pc));
        const uint32_t rs = rs_de(i), rt = rt_de(i), rd = rd_de(i);
        auto vs = [&]() { return g.R(rs); };
        auto vt = [&]() { return g.R(rt); };
        auto ea = [&]() {
            const uint32_t e = m.somak(g.R(rs), imm_s(i));
            if (eh_carga(i)) m.ciclos_tab(EspCarga, e);
            return e;
        };
        uint32_t novo_reg = 0, novo_val = 0;
        bool terminar = false;  // o bloco acaba depois desta instrução (fora de delay slot)
        bool exc = false;       // a instrução gerou uma exceção (saída calculada)
        uint32_t exc_vec = 0;
        auto excecao = [&](uint32_t codigo, uint32_t cop = 0) {
            exc = true;
            exc_vec = m.ajuda(AjExcecao, m.k(codigo | (no_slot ? 0x100u : 0) | (cop << 9)), m.k(pc));
        };
        auto desvio = [&](uint32_t cond, uint32_t alvo) {  // cond = valor da IR (0/1) ou UINT32_MAX = sempre
            tem_desvio = true;
            pc_desvio = pc;
            desvio_reg = false;
            desvio_cond = cond != UINT32_MAX;
            cond_v = cond;
            alvo_k = alvo;
        };
        auto overflow = [&](uint32_t d, uint32_t a, uint32_t bb, bool soma) {
            const uint32_t s = soma ? m.soma(a, bb) : m.sub(a, bb);
            const uint32_t x = soma ? m.e(m.nao(m.xou(a, bb)), m.xou(a, s)) : m.e(m.xou(a, bb), m.xou(a, s));
            const uint32_t ov = m.shrk(x, 31);
            if (d) {
                const uint32_t antigo = d == g.pend_reg && !g.cancelado ? g.pend_val : g.R(d);
                g.W(d, m.sel(ov, antigo, s));
            }
            ov_v = ov;
            vec_v = m.ajuda(AjOverflow, ov, m.k(pc | (no_slot ? 1u : 0)));
            tem_ov = true;
            terminar = true;
        };
        switch (op_de(i)) {
            case 0x00:
                switch (fn_de(i)) {
                    case 0x00: g.W(rd, m.shlk(vt(), sa_de(i))); break;
                    case 0x02: g.W(rd, m.shrk(vt(), sa_de(i))); break;
                    case 0x03: g.W(rd, m.sark(vt(), sa_de(i))); break;
                    case 0x04: g.W(rd, m.shl(vt(), vs())); break;  // a IR usa só os 5 bits de baixo
                    case 0x06: g.W(rd, m.shr(vt(), vs())); break;
                    case 0x07: g.W(rd, m.sar(vt(), vs())); break;
                    case 0x08: case 0x09: {
                        const uint32_t alvo = vs();
                        if (fn_de(i) == 0x09) g.W(rd, m.k(pc + 8));
                        tem_desvio = true;
                        pc_desvio = pc;
                        desvio_reg = true;
                        desvio_cond = false;
                        alvo_v = alvo;
                        break;
                    }
                    case 0x0C: excecao(ExcSyscall); break;
                    case 0x0D: excecao(ExcBreak); break;
                    case 0x10: g.W(rd, m.ler(HI)); break;
                    case 0x11: m.esc(HI, vs()); break;
                    case 0x12: g.W(rd, m.ler(LO)); break;
                    case 0x13: m.esc(LO, vs()); break;
                    case 0x18: case 0x19: {
                        const uint32_t a = vs(), bb = vt();
                        m.esc(LO, m.mul(a, bb));
                        m.esc(HI, m.emitir(fn_de(i) == 0x18 ? Op::MulAltoS : Op::MulAltoU, a, bb));
                        break;
                    }
                    case 0x1A: m.ajuda(AjDiv, vs(), vt()); break;
                    case 0x1B: m.ajuda(AjDivu, vs(), vt()); break;
                    case 0x20: overflow(rd, vs(), vt(), true); break;
                    case 0x21: g.W(rd, m.soma(vs(), vt())); break;
                    case 0x22: overflow(rd, vs(), vt(), false); break;
                    case 0x23: g.W(rd, m.sub(vs(), vt())); break;
                    case 0x24: g.W(rd, m.e(vs(), vt())); break;
                    case 0x25: g.W(rd, m.ou(vs(), vt())); break;
                    case 0x26: g.W(rd, m.xou(vs(), vt())); break;
                    case 0x27: g.W(rd, m.nao(m.ou(vs(), vt()))); break;
                    case 0x2A: g.W(rd, m.menor_s(vs(), vt())); break;
                    case 0x2B: g.W(rd, m.menor_u(vs(), vt())); break;
                    default: excecao(ExcRI); break;
                }
                break;
            case 0x01: {
                const uint32_t v = vs();
                const uint32_t neg = m.shrk(v, 31);
                const uint32_t c = (rt & 1) ? m.xouk(neg, 1) : neg;
                if ((rt & 0x1E) == 0x10) g.W(31, m.k(pc + 8));
                desvio(c, pc + 4 + (imm_s(i) << 2));
                break;
            }
            case 0x02: desvio(UINT32_MAX, ((pc + 4) & 0xF0000000u) | ((i & 0x03FFFFFF) << 2)); break;
            case 0x03:
                g.W(31, m.k(pc + 8));
                desvio(UINT32_MAX, ((pc + 4) & 0xF0000000u) | ((i & 0x03FFFFFF) << 2));
                b.retorno = pc + 8;
                break;
            case 0x04: case 0x05: {
                if (rs == rt) {  // beq r,r = sempre; bne r,r = nunca
                    desvio(op_de(i) == 0x04 ? UINT32_MAX : m.k(0), pc + 4 + (imm_s(i) << 2));
                    break;
                }
                const uint32_t c = op_de(i) == 0x04 ? m.igual(vs(), vt()) : m.dif(vs(), vt());
                desvio(c, pc + 4 + (imm_s(i) << 2));
                break;
            }
            case 0x06: case 0x07: {
                const uint32_t le = m.menor_s(vs(), m.k(1));  // <= 0
                desvio(op_de(i) == 0x06 ? le : m.xouk(le, 1), pc + 4 + (imm_s(i) << 2));
                break;
            }
            case 0x08: overflow(rt, vs(), m.k(imm_s(i)), true); break;
            case 0x09: g.W(rt, m.somak(vs(), imm_s(i))); break;
            case 0x0A: g.W(rt, m.menor_s(vs(), m.k(imm_s(i)))); break;
            case 0x0B: g.W(rt, m.menor_u(vs(), m.k(imm_s(i)))); break;
            case 0x0C: g.W(rt, m.ek(vs(), imm_u(i))); break;
            case 0x0D: g.W(rt, m.ouk(vs(), imm_u(i))); break;
            case 0x0E: g.W(rt, m.xouk(vs(), imm_u(i))); break;
            case 0x0F: g.W(rt, m.k(imm_u(i) << 16)); break;
            case 0x10:
                if (rs == 0x00) {
                    novo_reg = rt;
                    novo_val = m.ajuda(AjMfc0, m.k(rd), m.k(0));
                } else if (rs == 0x04) {
                    m.ajuda(AjMtc0, m.k(rd), vt());
                    terminar = true;
                } else if (rs == 0x10 && fn_de(i) == 0x10) {
                    m.ajuda(AjRfe, m.k(0), m.k(0));
                    terminar = true;
                } else {
                    excecao(ExcRI);
                }
                break;
            case 0x12:
                if (rs & 0x10) m.ajuda(AjCop2, m.k(i & 0x1FFFFFF), m.k(0));
                else if (rs == 0x00) { novo_reg = rt; novo_val = m.ajuda(AjMfc2, m.k(rd), m.k(0)); }
                else if (rs == 0x02) { novo_reg = rt; novo_val = m.ajuda(AjCfc2, m.k(rd), m.k(0)); }
                else if (rs == 0x04) m.ajuda(AjMtc2, m.k(rd), vt());
                else if (rs == 0x06) m.ajuda(AjCtc2, m.k(rd), vt());
                else excecao(ExcRI);
                break;
            case 0x11: case 0x13: excecao(ExcCpU, op_de(i) & 3); break;
            case 0x20: novo_reg = rt; novo_val = m.ext8(m.ler8(ea())); break;
            case 0x21: novo_reg = rt; novo_val = m.ext16(m.ler16(ea())); break;
            case 0x23: novo_reg = rt; novo_val = m.ler32(ea()); break;
            case 0x24: novo_reg = rt; novo_val = m.ler8(ea()); break;
            case 0x25: novo_reg = rt; novo_val = m.ler16(ea()); break;
            case 0x22: case 0x26: {  // LWL / LWR
                const uint32_t e = ea();
                const uint32_t sh = m.shlk(m.ek(e, 3), 3);
                const uint32_t w = m.ler32(m.ek(e, ~3u));
                const uint32_t atual = rt && rt == g.pend_reg && !g.cancelado ? g.pend_val : g.R(rt);
                novo_reg = rt;
                if (op_de(i) == 0x22)
                    novo_val = m.ou(m.e(atual, m.shr(m.k(0x00FFFFFFu), sh)), m.shl(w, m.sub(m.k(24), sh)));
                else
                    novo_val = m.ou(m.e(atual, m.shl(m.k(0xFFFFFF00u), m.sub(m.k(24), sh))), m.shr(w, sh));
                break;
            }
            case 0x28: m.esc8(ea(), vt()); break;
            case 0x29: m.esc16(ea(), vt()); break;
            case 0x2B: m.esc32(ea(), vt()); break;
            case 0x2A: case 0x2E: {  // SWL / SWR
                const uint32_t e = ea();
                const uint32_t sh = m.shlk(m.ek(e, 3), 3);
                const uint32_t al = m.ek(e, ~3u);
                const uint32_t w = m.ler32(al);
                const uint32_t v = vt();
                uint32_t r;
                if (op_de(i) == 0x2A) r = m.ou(m.e(w, m.shl(m.k(0xFFFFFF00u), sh)), m.shr(v, m.sub(m.k(24), sh)));
                else r = m.ou(m.e(w, m.shr(m.k(0x00FFFFFFu), m.sub(m.k(24), sh))), m.shl(v, sh));
                m.esc32(al, r);
                break;
            }
            case 0x32: m.ajuda(AjMtc2, m.k(rt), m.ler32(ea())); break;
            case 0x3A: { const uint32_t e = ea(); m.esc32(e, m.ajuda(AjMfc2, m.k(rt), m.k(0))); break; }
            default: excecao(ExcRI); break;
        }

        g.fechar_pendente();
        if (novo_reg) {
            if (no_slot) m.esc((uint16_t)novo_reg, novo_val);  // load no delay slot: entra no fim do slot (D-71)
            else {
                g.pend_reg = novo_reg;
                g.pend_val = novo_val;
            }
        }
        if (exc) {
            m.sai(exc_vec);
            return true;
        }
        pc += 4;
        if (no_slot) {  // fim do desvio: sai para o destino
            uint32_t destino;
            if (desvio_reg) destino = alvo_v;
            else if (desvio_cond) destino = m.sel(cond_v, m.k(alvo_k), m.k(pc_desvio + 8));
            else destino = m.k(alvo_k);
            if (tem_ov) {
                m.sai(m.sel(ov_v, vec_v, destino));
                return true;
            }
            if (desvio_reg) m.sai(alvo_v);
            else if (desvio_cond) {
                m.sai_se(cond_v, alvo_k);
                m.sai_k(pc_desvio + 8);
            } else {
                m.sai_k(alvo_k);
            }
            return true;
        }
        if (tem_ov) {
            g.fechar_pendente();
            m.sai(m.sel(ov_v, vec_v, m.k(pc)));
            return true;
        }
        if (terminar) fim = true;
    }
    if (b.instrucoes == 0) return false;
    g.fechar_pendente();
    m.sai_k(pc);
    return true;
}

}  // namespace rhemu::mips
