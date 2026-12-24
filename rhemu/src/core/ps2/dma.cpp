// RH-Emu — PS2 (S6): DMAC, VIF0/VIF1, as duas VUs vistas de fora e os relógios do EE.
#include "ps2.hpp"

namespace rhemu::ps2 {
namespace {
constexpr uint64_t kNunca = ~0ull;
constexpr uint32_t kLinha = 18743;   // ciclos do EE por linha da tela
}

// ---------------------------------------------------------------- canais
uint32_t Ps2::ler_canal(int k, uint32_t r) {
    const Canal& c = can_[k];
    switch (r) {
        case 0x00: return c.chcr;
        case 0x10: return c.madr;
        case 0x20: return c.qwc;
        case 0x30: return c.tadr;
        case 0x40: return c.asr[0];
        case 0x50: return c.asr[1];
        case 0x80: return c.sadr;
        default: return 0;
    }
}
void Ps2::esc_canal(int k, uint32_t r, uint32_t v) {
    Canal& c = can_[k];
    const uint32_t m = k == 8 || k == 9 ? 0x1FFFFFF0u : 0xFFFFFFF0u;   // os do SPR não têm o bit "é o SPR"
    switch (r) {
        case 0x00:
            // Com o canal andando, só dá para pará-lo.
            if (c.ativo && (v & 0x100)) return;
            c.chcr = v;
            if (!(v & 0x100)) { c.ativo = c.pendente = false; return; }
            if (k == 5) return;   // SIF0: quem manda é o IOP
            c.ativo = c.pendente = true, c.tag_fim = c.pela_fila = false, c.gasto = 0;
            if (k == 1) {
                if (usou_fio_ && olho_certo_) juntar();   // o jogo parou o canal e o ligou de novo
                gasto_vu_ = 0;
            }
            // Encadeado com QWC cheio: a etiqueta de antes já está no CHCR e diz se esta é a última.
            if ((v >> 2 & 3) == 1 && c.qwc) {
                const uint32_t id = v >> 28 & 7;
                c.tag_fim = id == 0 || id == 7 || (v >> 31 && (v & 0x80));
            }
            parar();
            return;
        case 0x10: c.madr = v & m; return;
        case 0x20: c.qwc = v & 0xFFFF; return;
        case 0x30: c.tadr = v & ~15u; return;
        case 0x40: c.asr[0] = v & ~15u; return;
        case 0x50: c.asr[1] = v & ~15u; return;
        case 0x80: c.sadr = v & 0x3FF0; return;
        default: return;
    }
}
void Ps2::ligar_dma() {
    if (!fifo_ee_.empty()) {
        std::vector<std::pair<int, std::array<uint32_t, 4>>> f;
        f.swap(fifo_ee_);
        juntar();
        for (const auto& [q, d] : f) {
            if (q == 2) gs.gif(3, reinterpret_cast<const uint8_t*>(d.data()), 1);
            else vif(q, d.data(), 4);
        }
    }
    if (!(d_ctrl_ & 1) || (d_enable_ & 0x10000)) return;
    static const int ordem[10] = {0, 8, 9, 1, 2, 3, 4, 6, 7, 5};
    for (const int k : ordem)
        if (can_[k].pendente) rodar_canal(k);
    alimentar_ipu();
}
void Ps2::alimentar_ipu() {
    if (!(d_ctrl_ & 1) || (d_enable_ & 0x10000)) return;
    for (uint64_t antes = ~0ull; antes != ipu_.passos && (ipu_.ocupada() || can_[3].pendente || can_[4].pendente);) {
        antes = ipu_.passos;
        const uint64_t mb = ipu_.macroblocos;
        ipu_.rodar();
        can_[3].gasto += (uint32_t)(ipu_.macroblocos - mb) * 800;   // a IPU leva uns 400 ciclos do barramento por macrobloco
        for (const int k : {3, 4}) if (can_[k].pendente) rodar_canal(k);
    }
}
uint32_t Ps2::mover(int k, uint32_t& madr, uint32_t qwc) {
    // MFIFO: o canal que esvazia lê de um anel na memória.
    const bool anel = (k == 1 && (d_ctrl_ >> 2 & 3) == 2) || (k == 2 && (d_ctrl_ >> 2 & 3) == 3);
    const auto end = [&](uint32_t a) { return a >> 31 ? 0x70000000u | (a & 0x3FF0) : a & 0x1FFFFF0; };
    uint32_t feitos = 0;
    while (feitos < qwc) {
        if (anel && !(madr >> 31) && (madr & ~d_rbsr_ & 0x1FFFFF0) == (d_rbor_ & ~d_rbsr_ & 0x1FFFFF0)) madr = d_rbor_ | (madr & d_rbsr_);
        const uint32_t a = end(madr);
        uint32_t n = qwc - feitos;
        const uint32_t ate = a >= 0x70000000 ? (0x4000 - (a & 0x3FFF)) >> 4 : (kRam - a) >> 4;
        n = std::min(n, ate);
        if (anel && !(madr >> 31)) n = std::min(n, ((d_rbor_ | d_rbsr_) + 16 - madr) >> 4);
        uint8_t* m = p(a);
        switch (k) {
            case 0: case 1: {
                Vif& v = vif_[k];
                if (k == 1 && (can_[1].chcr & 1) && mandar(1, reinterpret_cast<const uint32_t*>(m), n * 4)) break;
                if (k == 1 && !(can_[1].chcr & 1)) {   // do GS para a memória
                    juntar();
                    gs.descarregar(m, n);
                    mudou(a, n * 16);
                    break;
                }
                if (v.parado) {
                    // Cabem 8 ou 16 blocos no FIFO; depois disso o DMA espera.
                    const uint32_t cabe = (k ? 16u : 8u) - std::min<uint32_t>(k ? 16 : 8, (uint32_t)v.fifo.size() / 4);
                    n = std::min(n, cabe);
                    if (!n) return feitos;
                }
                // Um bloco de cada vez só quando pode parar no meio (bit I): o normal vai de uma vez.
                vif(k, reinterpret_cast<const uint32_t*>(m), n * 4);
                break;
            }
            case 2: {
                if (!m3p_ && !(gif_mode_ & 1) && mandar(3, reinterpret_cast<const uint32_t*>(m), n * 4)) break;
                juntar();
                if ((m3p_ || (gif_mode_ & 1)) && !gs.no_meio(3)) return feitos;
                n = (m3p_ || (gif_mode_ & 1)) ? gs.gif(3, m, n, true) : gs.gif(3, m, n);
                break;
            }
            case 3:
                n = ipu_.entregar(m, n);
                if (n) mudou(a, n * 16);
                break;
            case 4: n = ipu_.receber(m, n); break;
            case 7: break;
            case 6: break;
            case 8: {
                n = std::min(n, (0x4000 - (can_[8].sadr & 0x3FFF)) >> 4);
                const bool enche = (d_ctrl_ >> 2 & 3) >= 2;
                if (enche) madr = d_rbor_ | (madr & d_rbsr_), n = std::min(n, ((d_rbor_ | d_rbsr_) + 16 - madr) >> 4), m = p(end(madr));
                std::memcpy(m, spr_ + can_[8].sadr, (size_t)n * 16);
                mudou(end(madr), n * 16);
                can_[8].sadr = (can_[8].sadr + n * 16) & 0x3FF0;
                break;
            }
            case 9:
                n = std::min(n, (0x4000 - (can_[9].sadr & 0x3FFF)) >> 4);
                std::memcpy(spr_ + can_[9].sadr, m, (size_t)n * 16);
                can_[9].sadr = (can_[9].sadr + n * 16) & 0x3FF0;
                break;
            default: break;
        }
        feitos += n;
        madr += n * 16;
        if (k == 8 && (d_ctrl_ >> 2 & 3) >= 2) madr = d_rbor_ | (madr & d_rbsr_);
        if (!n) break;
    }
    return feitos;
}
bool Ps2::buscar_tag(int k) {
    Canal& c = can_[k];
    if (c.tag_fim) return false;
    const bool anel = (k == 1 && (d_ctrl_ >> 2 & 3) == 2) || (k == 2 && (d_ctrl_ >> 2 & 3) == 3);
    if (k == 8) {   // destino encadeado: a etiqueta vem do próprio SPR
        uint32_t t[2];
        std::memcpy(t, spr_ + c.sadr, 8);
        c.sadr = (c.sadr + 16) & 0x3FF0;
        c.chcr = (c.chcr & 0xFFFF) | (t[0] & 0xFFFF0000u), c.qwc = t[0] & 0xFFFF, c.madr = t[1] & 0xFFFFFFF0u;
        const uint32_t id = t[0] >> 28 & 7;
        c.tag_fim = id == 7 || (t[0] >> 31 && (c.chcr & 0x80));
        return true;
    }
    if (anel) c.tadr = d_rbor_ | (c.tadr & d_rbsr_);
    uint32_t t[4];
    std::memcpy(t, p(c.tadr >> 31 ? 0x70000000u | (c.tadr & 0x3FF0) : c.tadr & 0x1FFFFF0), 16);
    const uint32_t id = t[0] >> 28 & 7, prox = c.tadr + 16;
    if (id == 4 && (d_ctrl_ >> 6 & 3) == (uint32_t)(k == 1 ? 1 : k == 2 ? 2 : k == 6 ? 3 : 0) && (d_ctrl_ >> 6 & 3) && t[1] + (t[0] & 0xFFFF) * 16 > d_stadr_) return true;
    c.chcr = (c.chcr & 0xFFFF) | (t[0] & 0xFFFF0000u), c.qwc = t[0] & 0xFFFF;
    const uint32_t end = t[1] & 0xFFFFFFF0u;
    if ((c.chcr & 0x40) && k <= 2) {   // as duas palavras de cima da etiqueta também vão
        if (k == 0 || (k == 1 && !mandar(1, t + 2, 2))) vif(k, t + 2, 2);
    }
    switch (id) {
        case 0: c.madr = end, c.tadr = prox, c.tag_fim = true; break;                     // REFE
        case 1: c.madr = prox, c.tadr = prox + c.qwc * 16; break;                         // CNT
        case 2: c.madr = prox, c.tadr = end; break;                                       // NEXT
        case 3: case 4: c.madr = end, c.tadr = prox; break;                               // REF, REFS
        case 5: {                                                                         // CALL
            const uint32_t n = c.chcr >> 4 & 3;
            c.madr = prox;
            if (n < 2) c.asr[n] = prox + c.qwc * 16, c.chcr = (c.chcr & ~0x30u) | (n + 1) << 4;
            c.tadr = end;
            break;
        }
        case 6: {                                                                         // RET
            const uint32_t n = c.chcr >> 4 & 3;
            c.madr = prox;
            if (n) c.tadr = c.asr[(n - 1) & 1], c.chcr = (c.chcr & ~0x30u) | (n - 1) << 4;
            else c.tag_fim = true, c.tadr = prox + c.qwc * 16;
            break;
        }
        default: c.madr = prox, c.tag_fim = true, c.tadr = k == 9 ? c.tadr : c.tadr; break;   // END: TADR fica
    }
    if ((t[0] >> 31) && (c.chcr & 0x80)) c.tag_fim = true;
    c.gasto += 8;
    return true;
}
void Ps2::rodar_canal(int k) {
    Canal& c = can_[k];
    const uint32_t modo = c.chcr >> 2 & 3;
    const auto acaba = [&] {
        c.pendente = false;
        c.desde = agora();
        if (k == 1 && !c.pela_fila) c.gasto += (uint32_t)gasto_vu_, gasto_vu_ = 0;
        c.fim = c.desde + c.gasto;
        // Pela fila ainda não se sabe quanto a VU1 vai levar: a hora do fim parte da conta do DMA anterior.
        if (c.pela_fila && est_dma_) c.fim += (uint64_t)c.gasto * est_vu_ / est_dma_;
    };
    c.pendente = false;   // um MSKPATH3 pode chamar este mesmo canal de dentro do VIF
    for (int volta = 0; volta < 1 << 20; volta++) {
        if (c.qwc) {
            if (modo == 2) {   // intercalado: TQWC copiados, SQWC pulados
                const uint32_t pula = d_sqwc_ & 255, tira = std::max(1u, d_sqwc_ >> 16 & 255);
                while (c.qwc) {
                    const uint32_t n = std::min(c.qwc, tira), f = mover(k, c.madr, n);
                    c.qwc -= f, c.gasto += f * 2;
                    if (f < n) { c.pendente = true; return; }
                    if (n == tira) c.madr += pula * 16;
                }
            } else {
                const uint32_t f = mover(k, c.madr, c.qwc);
                c.qwc -= f, c.gasto += f * 2;
                if (k == 9 || k == 8 || k == 3) if ((d_ctrl_ >> 4 & 3) == (k == 8 ? 2u : k == 3 ? 3u : 9u)) d_stadr_ = c.madr;
                if (c.qwc) { c.pendente = true; return; }
            }
        }
        if (modo != 1) { acaba(); return; }
        const bool anel = (k == 1 && (d_ctrl_ >> 2 & 3) == 2) || (k == 2 && (d_ctrl_ >> 2 & 3) == 3);
        if (anel && !c.tag_fim && (d_rbor_ | (c.tadr & d_rbsr_)) == (d_rbor_ | (can_[8].madr & d_rbsr_)) && !can_[8].pendente) {
            c.pendente = true;   // anel vazio
            if (!(d_stat_ >> 14 & 1)) d_stat_ |= 1u << 14;
            return;
        }
        const uint32_t antes = c.tadr;
        if (!buscar_tag(k)) { acaba(); return; }
        if (!c.qwc && !c.tag_fim && c.tadr == antes) { c.pendente = true; return; }   // REFS à espera
    }
    c.pendente = true;
}
void Ps2::fim_canal(int k) {
    Canal& c = can_[k];
    c.ativo = false, c.fim = 0, c.gasto = 0;
    c.chcr &= ~0x100u;
    d_stat_ |= 1u << k;
}
void Ps2::gif3(uint32_t v) {   // MSKPATH3
    m3p_ = v;
    if (v || !can_[2].pendente || !(d_ctrl_ & 1)) return;
    // Solta um pacote só: o resto anda quando o VIF acabar, se continuar solto.
    Canal& c = can_[2];
    while (true) {
        if (!c.qwc) {
            if ((c.chcr >> 2 & 3) != 1 || !buscar_tag(2)) return;
            if (!c.qwc && !c.tag_fim) continue;
            if (!c.qwc) return;
        }
        const uint32_t a = c.madr >> 31 ? 0x70000000u | (c.madr & 0x3FF0) : c.madr & 0x1FFFFF0, ate = a >= 0x70000000 ? (0x4000 - (a & 0x3FFF)) >> 4 : (kRam - a) >> 4;
        const uint32_t n = gs.gif(3, p(a), std::min(c.qwc, ate), true);
        c.qwc -= n, c.madr += n * 16, c.gasto += n * 2;
        if (!gs.no_meio(3) || !n) return;
    }
}

// ---------------------------------------------------------------- VIF
void Ps2::continuar_vif(int n) {
    Vif& v = vif_[n];
    if (v.fifo.empty() || v.parado) return;
    std::vector<uint32_t> f;
    f.swap(v.fifo);
    vif(n, f.data(), (uint32_t)f.size());
}
void Ps2::vif(int n, const uint32_t* w, uint32_t q) {
    Vif& v = vif_[n];
    uint32_t k = 0;
    while (k < q) {
        if (v.parado) { v.fifo.insert(v.fifo.end(), w + k, w + q); return; }
        if (v.faltam) {
            // DIRECT não precisa juntar tudo: o GIF recebe os blocos completos.
            const uint32_t m = std::min(v.faltam, q - k), cmd = v.cmd >> 24 & 0x7F;
            if ((cmd == 0x50 || cmd == 0x51) && v.dados.empty() && m >= 4) {
                const uint32_t b = m / 4;
                gs.gif(2, reinterpret_cast<const uint8_t*>(w + k), b);
                k += b * 4, v.faltam -= b * 4;
            } else {
                v.dados.insert(v.dados.end(), w + k, w + k + m);
                k += m, v.faltam -= m;
                if (cmd == 0x50 || cmd == 0x51) {
                    const uint32_t b = (uint32_t)v.dados.size() / 4;
                    if (b) gs.gif(2, reinterpret_cast<const uint8_t*>(v.dados.data()), b), v.dados.erase(v.dados.begin(), v.dados.begin() + b * 4);
                }
            }
            if (!v.faltam) {
                vif_dados(v);
                v.dados.clear();
                if (v.parar_depois) v.parado = true, v.parar_depois = false, v.stat |= 0x400;
            }
            continue;
        }
        vif_codigo(v, w[k++]);
        if (!v.faltam && v.parar_depois) v.parado = true, v.parar_depois = false, v.stat |= 0x400;
    }
}
void Ps2::vif_codigo(Vif& v, uint32_t c) {
    v.cmd = v.code = c;
    const uint32_t cmd = c >> 24 & 0x7F, imm = c & 0xFFFF, num = (c >> 16 & 255) ? c >> 16 & 255 : 256;
    v.faltam = 0;
    if (c >> 31 && !(v.err & 1)) {
        v.stat |= 0x800;
        intc(4 + v.n);
        v.parar_depois = cmd != 0x07;   // o MARK avisa e segue
    }
    const auto chamar_vu = [&](uint32_t pc, bool continua) {
        v.top = v.tops, v.itop = v.itops;
        if (v.n) {
            v.tops = v.stat & 0x80 ? v.base : v.base + v.ofst;
            v.tops &= 0x3FF;
            v.stat ^= 0x80;
        }
        CpuTraduzida& u = v.n ? vu1 : vu0;
        u.ctx.regs[vu::TOP] = v.top, u.ctx.regs[vu::ITOP] = v.itop;
        if (!v.n) ee.ctx.regs[vu::ITOP] = v.itop, ee.ctx.regs[vu::TOP] = v.top;
        rodar_vu(v.n, pc, continua);
    };
    switch (cmd) {
        case 0x00: case 0x10: case 0x11: case 0x13: break;
        case 0x01: v.cycle = imm; break;
        case 0x02: if (v.n) v.ofst = imm & 0x3FF, v.stat &= ~0x80u, v.tops = v.base; break;
        case 0x03: if (v.n) v.base = imm & 0x3FF; break;
        case 0x04: v.itops = imm & 0x3FF; break;
        case 0x05: v.mode = imm & 3; break;
        case 0x06: if (v.n) gif3(imm >> 15 & 1); break;
        case 0x07: v.mark = imm, v.stat |= 0x40; break;
        case 0x14: case 0x15: chamar_vu(imm * 8, false); break;
        case 0x17: chamar_vu(0, true); break;
        case 0x20: v.faltam = 1; break;
        case 0x30: case 0x31: v.faltam = 4; break;
        case 0x4A: v.faltam = num * 2, v.num = num; break;
        case 0x50: case 0x51: v.faltam = (imm ? imm : 65536) * 4; break;
        default:
            if (cmd >= 0x60) {
                const uint32_t vn = cmd >> 2 & 3, vl = cmd & 3, cl = v.cycle & 255, wl = (v.cycle >> 8 & 255) ? v.cycle >> 8 & 255 : 256;
                const uint32_t n = wl <= cl ? num : cl * (num / wl) + std::min(num % wl, cl);
                const uint32_t bits = vl == 3 && vn == 3 ? 16 : (32 >> vl) * (vn + 1);
                v.faltam = (bits * n + 31) / 32;
                v.num = v.n ? num : num & 255;
                if (!v.faltam) desempacotar(v);
            } else {
                v.stat |= 0x2000;   // código que não existe
                if (!(v.err & 4)) v.parado = true;
                falta("VIF" + std::to_string(v.n) + ": código " + std::to_string(cmd));
            }
    }
}
void Ps2::vif_dados(Vif& v) {
    const uint32_t cmd = v.cmd >> 24 & 0x7F;
    switch (cmd) {
        case 0x20: v.mask = v.dados[0]; break;
        case 0x30: std::memcpy(v.row, v.dados.data(), 16); break;
        case 0x31: std::memcpy(v.col, v.dados.data(), 16); break;
        case 0x4A: escrever_micro(v.n, (v.cmd & 0xFFFF) * 8, v.dados.data(), (uint32_t)v.dados.size() * 4), v.num = 0; break;
        case 0x50: case 0x51: break;
        default: desempacotar(v);
    }
}
void Ps2::escrever_micro(int n, uint32_t a, const void* d, uint32_t b) {
    const uint32_t tam = n ? 0x4000 : 0x1000;
    const uint8_t* f = static_cast<const uint8_t*>(d);
    jit::Executor* x = (n ? vu1 : vu0).exec.get();
    while (b) {
        a &= tam - 1;
        const uint32_t m = std::min(b, tam - a);
        if (std::memcmp(micro_[n] + a, f, m)) {
            std::memcpy(micro_[n] + a, f, m);
            if (x) for (uint32_t o = a & ~0xFFFu; o < a + m; o += 0x1000) x->escrita_externa(micro_[n], std::max(o, a));
            micro_mudou_[n] = true;
        }
        a += m, f += m, b -= m;
    }
}
void Ps2::desempacotar(Vif& v) {
    const uint32_t cmd = v.cmd >> 24 & 0x7F, vn = cmd >> 2 & 3, vl = cmd & 3, imm = v.cmd & 0xFFFF, num = (v.cmd >> 16 & 255) ? v.cmd >> 16 & 255 : 256;
    const bool com_masc = cmd >> 4 & 1, sem_sinal = imm >> 14 & 1, v45 = vn == 3 && vl == 3;
    const uint32_t cl = v.cycle & 255, wl = (v.cycle >> 8 & 255) ? v.cycle >> 8 & 255 : 256, lim = v.n ? 0x3FF : 0xFF;
    uint32_t a = (imm & 0x3FF) + ((imm >> 15) && v.n ? v.tops : 0);
    const uint8_t* d = reinterpret_cast<const uint8_t*>(v.dados.data());
    const size_t tam = v.dados.size() * 4;
    const uint32_t b = 4 >> vl, passo = v45 ? 2 : b * (vn + 1);
    size_t pos = 0;
    const auto pega = [&](size_t o) -> uint32_t {
        uint32_t x = 0;
        if (o + b <= tam) std::memcpy(&x, d + o, b);
        if (!sem_sinal && b < 4) x = b == 2 ? (uint32_t)(int32_t)(int16_t)x : (uint32_t)(int32_t)(int8_t)x;
        return x;
    };
    uint8_t* mem = dados_[v.n];
    for (uint32_t k = 0, ciclo = 0; k < num; k++) {
        const bool tem = wl <= cl || ciclo < cl;   // enchendo: nas linhas a mais não vem dado
        uint32_t x[4] = {};
        if (tem) {
            if (v45) {
                uint16_t c = 0;
                if (pos + 2 <= tam) std::memcpy(&c, d + pos, 2);
                x[0] = (c & 31u) << 3, x[1] = (c >> 5 & 31u) << 3, x[2] = (c >> 10 & 31u) << 3, x[3] = (c >> 15 & 1u) << 7;
            } else {
                for (uint32_t i = 0; i < 4; i++) x[i] = pega(pos + (vn == 0 ? 0 : vn == 1 ? i & 1 : i) * b);
            }
            pos += passo;
        }
        uint8_t* o = mem + (a & lim) * 16;
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t m = com_masc ? v.mask >> (8 * std::min(ciclo, 3u) + 2 * i) & 3 : 0;
            uint32_t r = x[i];
            if (m == 3) continue;
            if (m == 0) {
                if (!v45 && v.mode) {
                    if (v.mode == 1) r += v.row[i];
                    else if (v.mode == 2) r = v.row[i] += r;
                    else v.row[i] = r;
                }
            } else {
                r = m == 1 ? v.row[i] : v.col[std::min(ciclo, 3u)];
            }
            std::memcpy(o + 4 * i, &r, 4);
        }
        a++, ciclo++;
        if (wl <= cl) {
            if (ciclo == wl) ciclo = 0, a += cl - wl;
        } else if (ciclo == wl) {
            ciclo = 0;
        }
    }
    v.num = 0;
}

// ---------------------------------------------------------------- VUs
void Ps2::preparar_vu(int n) {
    if (!micro_mudou_[n]) return;
    micro_mudou_[n] = false;
    leitores_[n] = vu::leitores(micro_[n], n ? 0x4000 : 0x1000);
}
void Ps2::rodar_vu(int n, uint32_t pc, bool continua) {
    preparar_vu(n);
    CpuTraduzida& u = n ? vu1 : vu0;
    if (!u.exec || u.exec->diferenca()) return;
    if (!n) std::memcpy(u.ctx.regs + 256, ee.ctx.regs + 256, 4 * (vu::kFim - 256));
    const uint32_t lim = n ? 0x3FF8 : 0xFF8;
    // O EE mexe só no valor de agora das marcas; a fila começa toda com ele.
    if (!n && !continua) for (const uint32_t m : {(uint32_t)vu::MAC, (uint32_t)vu::STATUS, (uint32_t)vu::CLIP}) for (uint32_t q = 0; q < 3; q++) u.ctx.regs[m + q] = u.ctx.regs[m + 3];
    u.ctx.pc = ((continua ? u.ctx.regs[vu::TPC] * 8 : pc) & lim) | leitores_[n];
    const uint32_t ini = u.ctx.ciclos;
    vu_fim_[n] = false;
    for (int k = 0; k < 4096 && !vu_fim_[n] && !u.exec->diferenca(); k++) u.exec->rodar(u.ctx.ciclos + 1024);
    if (!vu_fim_[n]) falta("VU" + std::to_string(n) + ": programa sem fim");
    u.ctx.regs[vu::TPC] = (u.ctx.pc & lim) >> 3;
    const uint32_t g = u.ctx.ciclos - ini;
    if (n) gasto_vu_ += g;
    else {
        std::memcpy(ee.ctx.regs + 256, u.ctx.regs + 256, 4 * (vu::kFim - 256));
        ee.ctx.regs[vu::VPU_STAT] = 0;
        ee.ctx.ciclos += g;
    }
}
void Ps2::kick(uint32_t qw) {
    // PATH1: o pacote começa nesse endereço da memória da VU1 e dá a volta no fim dela.
    uint32_t a = qw & 0x3FF, total = 0;
    do {
        const uint32_t n = gs.gif(1, dados_[1] + a * 16, 0x400 - a, true);
        total += n;
        a = (a + n) & 0x3FF;
        if (!n) break;
    } while (gs.no_meio(1) && total < 0x800);
    gs.soltar(1);
}
void Ps2::vu0_macro(uint32_t inst, uint32_t valor) {
    // VCALLMS (0x38), VCALLMSR (0x39); CTC2 em FBRST (28) e CMSAR1 (31).
    const uint32_t f = inst & 63;
    if ((inst >> 25 & 1) && f == 0x38) rodar_vu(0, (inst >> 6 & 0x7FFF) * 8, false);
    else if ((inst >> 25 & 1) && f == 0x39) rodar_vu(0, ee.ctx.regs[vu::CMSAR0] * 8, false);
    else if ((inst >> 11 & 31) == 31) juntar(), rodar_vu(1, valor, false);
    else if ((inst >> 11 & 31) == 28)       // o reinício de uma VU também apaga os bits D e T dela
        ee.ctx.regs[vu::FBRST] &= ~((valor & 0x002 ? 0x00Cu : 0) | (valor & 0x200 ? 0xC00u : 0));
}

// ---------------------------------------------------------------- relógios do EE
uint64_t Ps2::passo_relogio(int k) const {
    static const uint64_t d[4] = {2, 32, 512, kLinha};
    return d[rel_[k].modo & 3];
}
uint32_t Ps2::contagem(int k) {
    const Relogio& r = rel_[k];
    if (!(r.modo & 0x80)) return r.base;
    uint64_t v = r.base + (agora() - r.desde) / passo_relogio(k);
    if ((r.modo & 0x40) && r.comp && r.base < r.comp) v = v >= r.comp ? (v - r.comp) % r.comp : v;
    return (uint32_t)v & 0xFFFF;
}
uint64_t Ps2::proximo_relogio(int k) const {
    const Relogio& r = rel_[k];
    if (!(r.modo & 0x80)) return kNunca;
    const uint64_t p = passo_relogio(k);
    const uint64_t volta = r.desde + (0x10000 - r.base) * p;
    if (r.passou || r.comp <= r.base) return volta;
    return r.desde + (uint64_t)(r.comp - r.base) * p;
}
void Ps2::vencer_relogio(int k) {
    Relogio& r = rel_[k];
    const uint64_t t = proximo_relogio(k), p = passo_relogio(k);
    const uint32_t v = r.base + (uint32_t)((t - r.desde) / p);
    if (v >= 0x10000) {
        r.base = 0, r.desde = t, r.passou = false;
        if (r.modo & 0x200) { if (!(r.modo & 0x800)) intc(9 + k); }
        r.modo |= 0x800;
    } else {
        if (r.modo & 0x40) r.base = 0;
        else r.base = v, r.passou = true;
        r.desde = t;
        if (r.modo & 0x100) { if (!(r.modo & 0x400)) intc(9 + k); }
        r.modo |= 0x400;
    }
}
}  // namespace rhemu::ps2
