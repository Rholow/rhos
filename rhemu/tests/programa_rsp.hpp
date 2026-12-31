// RH-Emu — um programa nosso para o RSP do N64 (Prompt 6, D-415): os programas livres quase não usam o RSP, e é nele que os
// jogos fazem a geometria e o som. A CPU troca de microcódigo a cada tarefa, como os jogos fazem:
//   geometria: busca os vértices por DMA, multiplica pela matriz (VMUDN, VMADH...), recorta (VCH, VCL), divide pela distância
//              (VRCPH, VRCPL), faz a luz (VMULF, VMACF) e devolve tudo por DMA;
//   som: filtro de 8 coeficientes (VMUDH, VMADH, VSAR), mistura com ganho (VMULF, VMACF), leitura desalinhada (LQV + LRV) e
//        contas escalares.
// O RSP fica ocupado o tempo todo: é o pior caso. Com `tarefas`, para depois dessa conta e a RDRAM serve de prova.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace programa_rsp {

// ---- montador do RSP
struct Rsp {
    std::vector<uint32_t> w;
    enum { MULF = 0, MULU, MUDL = 4, MUDM, MUDN, MUDH, MACF, MACU, MADL = 12, MADM, MADN, MADH, ADD, SUB, ABS = 19, ADDC, SUBC, SAR = 29,
           LT = 32, EQ, NE, GE, CL, CH, CR, MRG, AND, NAND, OR, NOR, XOR, NXOR, RCP = 48, RCPL, RCPH, MOV, RSQ, RSQL, RSQH };
    enum { B = 0, S, L, D, Q, R, P, U, H, F, W, T };
    size_t aqui() const { return w.size(); }
    void i(uint32_t v) { w.push_back(v); }
    void nop() { i(0); }
    void addi(int t, int s, int v) { i(0x24000000u | (uint32_t)s << 21 | (uint32_t)t << 16 | ((uint32_t)v & 0xFFFF)); }
    void andi(int t, int s, int v) { i(0x30000000u | (uint32_t)s << 21 | (uint32_t)t << 16 | ((uint32_t)v & 0xFFFF)); }
    void esp(int fn, int d, int s, int t, int sa = 0) { i((uint32_t)s << 21 | (uint32_t)t << 16 | (uint32_t)d << 11 | (uint32_t)sa << 6 | (uint32_t)fn); }
    void addu(int d, int s, int t) { esp(0x21, d, s, t); }
    void mem(int op, int t, int off, int b) { i((uint32_t)op << 26 | (uint32_t)b << 21 | (uint32_t)t << 16 | ((uint32_t)off & 0xFFFF)); }
    void lw(int t, int off, int b) { mem(0x23, t, off, b); }
    void sw(int t, int off, int b) { mem(0x2B, t, off, b); }
    void lh(int t, int off, int b) { mem(0x21, t, off, b); }
    void sh(int t, int off, int b) { mem(0x29, t, off, b); }
    void bne(int s, int t, size_t para) { i(0x14000000u | (uint32_t)s << 21 | (uint32_t)t << 16 | ((uint32_t)((int)para - (int)w.size() - 1) & 0xFFFF)); }
    void beq(int s, int t, size_t para) { i(0x10000000u | (uint32_t)s << 21 | (uint32_t)t << 16 | ((uint32_t)((int)para - (int)w.size() - 1) & 0xFFFF)); }
    void bgtz(int s, size_t para) { i(0x1C000000u | (uint32_t)s << 21 | ((uint32_t)((int)para - (int)w.size() - 1) & 0xFFFF)); }
    void mfc0(int t, int c) { i(0x40000000u | (uint32_t)t << 16 | (uint32_t)c << 11); }
    void mtc0(int t, int c) { i(0x40800000u | (uint32_t)t << 16 | (uint32_t)c << 11); }
    void cfc2(int t, int c) { i(0x48400000u | (uint32_t)t << 16 | (uint32_t)c << 11); }
    void mfc2(int t, int v, int e) { i(0x48000000u | (uint32_t)t << 16 | (uint32_t)v << 11 | (uint32_t)e << 7); }
    void mtc2(int t, int v, int e) { i(0x48800000u | (uint32_t)t << 16 | (uint32_t)v << 11 | (uint32_t)e << 7); }
    void v(int fn, int vd, int vs, int vt, int e = 0) { i(0x4A000000u | (uint32_t)e << 21 | (uint32_t)vt << 16 | (uint32_t)vs << 11 | (uint32_t)vd << 6 | (uint32_t)fn); }
    void lv(int tipo, int vt, int e, int off, int b) { i(0xC8000000u | (uint32_t)b << 21 | (uint32_t)vt << 16 | (uint32_t)tipo << 11 | (uint32_t)e << 7 | ((uint32_t)off & 127)); }
    void sv(int tipo, int vt, int e, int off, int b) { i(0xE8000000u | (uint32_t)b << 21 | (uint32_t)vt << 16 | (uint32_t)tipo << 11 | (uint32_t)e << 7 | ((uint32_t)off & 127)); }
    // DMA: `sp` na DMEM, RDRAM no registrador `ram`, `n` bytes; espera acabar.
    void dma(int sp, int ram, int n, bool para_ram) {
        addi(1, 0, sp), mtc0(1, 0), mtc0(ram, 1), addi(1, 0, n - 1), mtc0(1, para_ram ? 3 : 2);
        const size_t a = aqui();
        mfc0(1, 6), bne(1, 0, a), nop();
    }
    void fim() { i(0xD), nop(); }
};

// DMEM: 0x000 matriz (inteiros 0x00, frações 0x20, transposta), 0x40 constantes, 0x60 endereços da tarefa; 0x400 entrada, 0x800 saída.
inline Rsp geometria() {
    Rsp r;
    enum { V0 = 16, S0 = 18, N = 20, T0 = 8 };
    r.lw(S0, 0x60, 0), r.dma(0x400, S0, 0x200, false);
    for (int k = 0; k < 4; k++) r.lv(Rsp::D, 8 + k, 0, k, 0), r.lv(Rsp::D, 8 + k, 8, k, 0);          // linhas inteiras
    r.addi(T0, 0, 0x20);
    for (int k = 0; k < 4; k++) r.lv(Rsp::D, 12 + k, 0, k, T0), r.lv(Rsp::D, 12 + k, 8, k, T0);      // e as frações
    r.lv(Rsp::Q, 30, 0, 4, 0), r.lv(Rsp::Q, 31, 0, 5, 0);
    r.addi(V0, 0, 0x400), r.addi(19, 0, 0x800), r.addi(N, 0, 16);
    r.v(Rsp::XOR, 0, 0, 0);
    const size_t laco = r.aqui();
    r.lv(Rsp::D, 1, 0, 0, V0), r.lv(Rsp::D, 1, 8, 2, V0);         // dois vértices (x y z 1)
    r.lv(Rsp::P, 2, 0, 1, V0), r.lv(Rsp::L, 3, 0, 3, V0);         // normal e textura
    r.lv(Rsp::L, 3, 8, 7, V0);
    r.v(Rsp::MUDN, 20, 12, 1, 8 - 4), r.v(Rsp::MADH, 21, 8, 1, 4);  // x (elemento 0h)
    r.v(Rsp::MADN, 20, 13, 1, 5), r.v(Rsp::MADH, 21, 9, 1, 5);
    r.v(Rsp::MADN, 20, 14, 1, 6), r.v(Rsp::MADH, 21, 10, 1, 6);
    r.v(Rsp::MADN, 20, 15, 30, 9), r.v(Rsp::MADH, 21, 11, 30, 9);
    r.v(Rsp::CH, 22, 21, 21, 7), r.v(Rsp::CL, 23, 20, 20, 7), r.cfc2(T0, 1);
    r.v(Rsp::RCPH, 24, 3, 21, 8 + 3), r.v(Rsp::RCPL, 25, 3, 20, 8 + 3), r.v(Rsp::RCPH, 24, 3, 21, 8 + 7), r.v(Rsp::RCPL, 25, 7, 20, 8 + 7);
    r.v(Rsp::RCPH, 24, 7, 0, 8);
    r.v(Rsp::MUDL, 26, 20, 25, 7), r.v(Rsp::MADM, 26, 21, 25, 7), r.v(Rsp::MADN, 27, 20, 24, 7), r.v(Rsp::MADH, 26, 21, 24, 7);
    r.v(Rsp::MUDH, 28, 30, 31, 8 + 2), r.v(Rsp::MADN, 27, 27, 31, 0), r.v(Rsp::MADH, 28, 26, 31, 0);
    r.v(Rsp::MULF, 4, 2, 30, 8 + 3), r.v(Rsp::MACF, 4, 2, 30, 8 + 4), r.v(Rsp::MACF, 4, 2, 30, 8 + 5);
    r.v(Rsp::GE, 4, 4, 0, 0), r.v(Rsp::MULF, 5, 4, 31, 0), r.v(Rsp::ADD, 5, 5, 30, 8 + 6);
    r.v(Rsp::MUDM, 6, 3, 31, 8 + 5), r.v(Rsp::ADD, 6, 6, 0);
    r.sv(Rsp::D, 28, 0, 0, 19), r.sv(Rsp::D, 28, 8, 4, 19);
    r.sv(Rsp::U, 5, 0, 1, 19), r.sv(Rsp::L, 6, 0, 4, 19), r.sv(Rsp::L, 6, 8, 12, 19);
    r.sv(Rsp::S, 27, 4, 10, 19), r.sv(Rsp::S, 27, 12, 26, 19), r.sh(T0, 22, 19);
    r.addi(V0, V0, 32), r.addi(N, N, -1);
    r.bgtz(N, laco), r.addi(19, 19, 48);
    r.lw(S0, 0x64, 0), r.dma(0x800, S0, 0x300, true);
    r.fim();
    return r;
}
inline Rsp som() {
    Rsp r;
    enum { S0 = 18, N = 20, T0 = 8, T1 = 9, IN = 16, OUT = 17 };
    r.lw(S0, 0x60, 0), r.dma(0x400, S0, 0x210, false);
    r.lv(Rsp::Q, 30, 0, 4, 0), r.lv(Rsp::Q, 31, 0, 5, 0);
    for (int k = 0; k < 4; k++) r.lv(Rsp::Q, 8 + k, 0, k, 0);
    r.v(Rsp::XOR, 0, 0, 0), r.v(Rsp::XOR, 7, 7, 7);
    r.addi(IN, 0, 0x400), r.addi(OUT, 0, 0x800), r.addi(N, 0, 32);
    const size_t laco = r.aqui();
    r.lv(Rsp::Q, 1, 0, 0, IN), r.lv(Rsp::Q, 2, 0, 2, IN);
    r.lv(Rsp::Q, 3, 0, 1, IN);                                        // (IN + 16)
    r.addi(T1, IN, 6), r.lv(Rsp::Q, 4, 0, 0, T1), r.lv(Rsp::R, 4, 0, 1, T1);   // desalinhado: LQV + LRV
    r.v(Rsp::MUDH, 5, 8, 7, 8 + 6), r.v(Rsp::MADH, 5, 9, 7, 8 + 7);
    for (int k = 0; k < 6; k++) r.v(Rsp::MADH, 5, 8 + (k & 3), 1, 8 + k);
    r.v(Rsp::SAR, 5, 0, 0, 9), r.v(Rsp::SAR, 6, 0, 0, 8);
    r.v(Rsp::MUDN, 12, 5, 31, 8 + 5), r.v(Rsp::MADH, 12, 6, 31, 8 + 5), r.v(Rsp::ADD, 7, 12, 0);
    r.v(Rsp::MULF, 13, 7, 30, 8 + 3), r.v(Rsp::MACF, 13, 3, 30, 8 + 4), r.v(Rsp::MACF, 13, 4, 30, 8 + 5);
    r.v(Rsp::ADDC, 14, 13, 31, 0), r.v(Rsp::ADD, 15, 13, 14), r.v(Rsp::LT, 15, 15, 31, 8 + 6), r.v(Rsp::MRG, 14, 14, 13);
    r.sv(Rsp::Q, 13, 0, 0, OUT), r.sv(Rsp::Q, 15, 0, 1, OUT);
    r.lh(T0, 0, IN), r.esp(3, T0, 0, T0, 2), r.lh(T1, 2, IN), r.addu(T0, T0, T1), r.andi(T1, T0, 0x7FF), r.sh(T1, 0, OUT);
    r.addi(IN, IN, 16), r.addi(N, N, -1);
    r.bgtz(N, laco), r.addi(OUT, OUT, 32);
    r.lw(S0, 0x64, 0), r.dma(0x800, S0, 0x400, true);
    r.fim();
    return r;
}

// ---- a ROM. tarefas = 0: sem parar.
inline std::vector<uint8_t> rom(uint32_t tarefas) {
    std::vector<uint32_t> m;
    const auto i = [&](uint32_t v) { m.push_back(v); };
    const auto li = [&](int r, uint32_t v) { i(0x3C000000u | (uint32_t)r << 16 | v >> 16), i(0x34000000u | (uint32_t)r << 21 | (uint32_t)r << 16 | (v & 0xFFFF)); };
    const auto sw = [&](int r, int off, int b) { i(0xAC000000u | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF)); };
    const auto lw = [&](int r, int off, int b) { i(0x8C000000u | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF)); };
    const auto volta = [&](uint32_t op, int s, size_t para) { i(op | (uint32_t)s << 21 | ((uint32_t)((int)para - (int)m.size() - 1) & 0xFFFF)), i(0); };
    const auto por = [&](uint32_t e, uint32_t v) { li(8, e), li(9, v), sw(9, 0, 8); };
    const auto espera_sp = [&] { const size_t a = m.size(); lw(9, 0x18, 16), volta(0x14000000u | 9u << 21, 0, a); };   // SP_DMA_BUSY, em s0
    // A CPU: tela, dados do cartucho para a RAM e o laço das tarefas. s0 = SP, s1 = saída, s2 = contador
    por(0xA4600000, 0x200000), por(0xA4600004, 0x10001000), por(0xA460000C, 0x3FFF);
    { li(8, 0xA4600010); const size_t a = m.size(); lw(9, 0, 8), i(0x31290003), volta(0x14000000u | 9u << 21, 0, a); }
    const uint32_t vi[14] = {0x3002, 0x300000, 320, 2, 0, 0x03E52239, 525, 0x0C15, 0x0C150C15, 0x006C02EC, 0x002501FF, 0x000E0204, 0x200, 0x400};
    for (uint32_t k = 0; k < 14; k++) por(0xA4400000 + 4 * k, vi[k]);
    li(16, 0xA4040000), li(17, 0x300000), li(18, 0);
    const size_t laco = m.size();
    i(0x32530001);                                   // andi s3, s2, 1: 0 = geometria, 1 = som
    li(20, 0x202000), i(0x00135300), i(0x028AA021);  // s4 = microcódigo: 0x202000 + s3 << 12 (sll t2, s3, 12; addu s4, s4, t2)
    li(9, 0x1000), sw(9, 0, 16), sw(20, 4, 16), li(9, 0x3FF), sw(9, 8, 16);
    espera_sp();
    li(9, 0), sw(9, 0, 16), li(9, 0x200000), i(0x00135300), i(0x012A4821), sw(9, 4, 16), li(9, 0x5F), sw(9, 8, 16);   // constantes
    espera_sp();
    li(8, 0xA4000060), i(0x3249000F), i(0x00094900), li(10, 0x200100), i(0x012A4821), sw(9, 0, 8), sw(17, 4, 8);      // endereços
    li(8, 0xA4080000), sw(0, 0, 8);                  // PC = 0
    li(9, 0x5), sw(9, 0x10, 16);                     // tira o halt e o broke
    { const size_t a = m.size(); lw(9, 0x10, 16), i(0x31290001), volta(0x10000000u | 9u << 21, 0, a); }
    i(0x26310400), li(9, 0x325000), i(0x0229482B), i(0x15200003), i(0), li(17, 0x300000);   // s1 += 0x400, dentro da tela
    i(0x26520001);
    if (tarefas) li(9, tarefas), volta(0x16400000u | 9u << 16, 0, laco);                    // bne s2, t1
    else volta(0x10000000u, 0, laco);
    por(0xA0100000, 0x600D);
    volta(0x10000000u, 0, m.size());

    std::vector<uint8_t> r(0x101000);
    const auto g = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) r[o + (size_t)k] = (uint8_t)(v >> (24 - 8 * k)); };
    const auto h = [&](size_t o, int v) { r[o] = (uint8_t)(v >> 8), r[o + 1] = (uint8_t)v; };
    g(0, 0x80371240), g(4, 0xF), g(8, 0x80000400);
    std::memcpy(&r[0x20], "RSP DO RH-EMU       ", 20), std::memcpy(&r[0x3B], "NRSE", 4);
    for (size_t k = 0; k < m.size() && k < 0x3F0; k++) g(0x40 + 4 * k, m[k]);
    // Dados em 0x1000 (RAM 0x200000): constantes da geometria, entradas; 0x1000 adiante as do som; 0x2000 e 0x3000, os microcódigos.
    uint32_t s = 12345;
    const auto acaso = [&] { return (int)((s = s * 1103515245 + 12345) >> 16 & 0x7FFF); };
    static const int mat[16] = {2, 0, -1, 0, 0, 3, 0, 0, 1, 0, 2, 1, 40, -20, 100, 300};
    for (int k = 0; k < 16; k++) h(0x1000 + 2 * (size_t)k, mat[k]), h(0x1020 + 2 * (size_t)k, acaso() * 2), h(0x2000 + 2 * (size_t)k, acaso() / 16 - 1024), h(0x2020 + 2 * (size_t)k, acaso() / 16 - 1024);
    static const int k30[8] = {0, 1, 160, 0x2000, 0x3000, 0x1800, 0x0400, 0x7FFF}, k31[8] = {160, 120, 511, 0, 160, 0x0010, 511, 0x4000};
    for (size_t b : {0x1000u, 0x2000u}) for (size_t k = 0; k < 8; k++) h(b + 0x40 + 2 * k, k30[k]), h(b + 0x50 + 2 * k, k31[k]);
    for (size_t k = 0; k < 0x700; k += 2) h(0x1100 + k, k % 16 < 6 ? acaso() / 64 - 256 : k % 16 == 6 ? 1 : acaso() * 2);
    const auto codigo = [&](size_t o, const Rsp& c) { for (size_t k = 0; k < c.w.size(); k++) g(o + 4 * k, c.w[k]); };
    codigo(0x3000, geometria()), codigo(0x4000, som());
    return r;
}

}  // namespace programa_rsp
