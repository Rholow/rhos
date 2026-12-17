// GTE do PS1 a partir da documentação pública (psx-spx, "Geometry Transformation Engine").
#include "gte.hpp"

#include <algorithm>

namespace rhemu::mips {

namespace {

constexpr uint32_t F_MAC1P = 1u << 30, F_MAC1N = 1u << 27, F_IR1 = 1u << 24, F_R = 1u << 21, F_SZ = 1u << 18,
                   F_DIV = 1u << 17, F_MAC0P = 1u << 16, F_MAC0N = 1u << 15, F_SX = 1u << 14, F_SY = 1u << 13,
                   F_IR0 = 1u << 12;

uint8_t unr[0x101];
struct IniciaUnr {
    IniciaUnr() {
        for (int i = 0; i <= 0x100; i++) unr[i] = (uint8_t)std::max(0, (0x40000 / (i + 0x100) + 1) / 2 - 0x101);
    }
} inicia_unr;

int clz16(uint16_t v) {
    int n = 0;
    for (int b = 15; b >= 0 && !(v & (1u << b)); b--) n++;
    return n;
}

class Exec {
public:
    explicit Exec(Gte& g, uint32_t cmd) : g(g), sf((cmd >> 19) & 1 ? 12 : 0), lm((cmd >> 10) & 1) {}
    Gte& g;
    int sf;
    int lm;

    int64_t chk_mac(int i, int64_t v) {  // MAC1..3: 44 bits com sinal
        if (v > 0x7FFFFFFFFFFLL) g.flag |= F_MAC1P >> (i - 1);
        else if (v < -0x80000000000LL) g.flag |= F_MAC1N >> (i - 1);
        return ((int64_t)((uint64_t)v << 20)) >> 20;
    }
    void set_mac(int i, int64_t v) { g.mac[i] = (int32_t)(chk_mac(i, v) >> sf); }
    void set_mac0(int64_t v) {
        if (v > 0x7FFFFFFFLL) g.flag |= F_MAC0P;
        else if (v < -0x80000000LL) g.flag |= F_MAC0N;
        g.mac[0] = (int32_t)v;
    }
    int16_t sat_ir(int i, int32_t v, int l) {
        const int32_t lo = l ? 0 : -0x8000;
        if (v < lo) { g.flag |= F_IR1 >> (i - 1); return (int16_t)lo; }
        if (v > 0x7FFF) { g.flag |= F_IR1 >> (i - 1); return 0x7FFF; }
        return (int16_t)v;
    }
    void ir_de_mac(int l) { for (int i = 1; i <= 3; i++) g.ir[i] = sat_ir(i, g.mac[i], l); }
    uint8_t sat_cor(int i, int32_t v) {
        if (v < 0) { g.flag |= F_R >> i; return 0; }
        if (v > 255) { g.flag |= F_R >> i; return 255; }
        return (uint8_t)v;
    }
    void empurrar_cor() {
        g.rgb[0][0] = g.rgb[1][0]; g.rgb[0][1] = g.rgb[1][1]; g.rgb[0][2] = g.rgb[1][2]; g.rgb[0][3] = g.rgb[1][3];
        g.rgb[1][0] = g.rgb[2][0]; g.rgb[1][1] = g.rgb[2][1]; g.rgb[1][2] = g.rgb[2][2]; g.rgb[1][3] = g.rgb[2][3];
        for (int i = 0; i < 3; i++) g.rgb[2][i] = sat_cor(i, g.mac[i + 1] >> 4);
        g.rgb[2][3] = g.rgbc[3];
    }
    void empurrar_sz(int32_t z) {
        if (z < 0) { g.flag |= F_SZ; z = 0; }
        if (z > 0xFFFF) { g.flag |= F_SZ; z = 0xFFFF; }
        g.sz[0] = g.sz[1]; g.sz[1] = g.sz[2]; g.sz[2] = g.sz[3]; g.sz[3] = (uint16_t)z;
    }
    uint32_t dividir() {
        const uint32_t h = g.h, z = g.sz[3];
        if (h < z * 2) {
            const int s = clz16((uint16_t)z);
            const uint64_t n = (uint64_t)h << s;
            uint32_t d = z << s;
            const uint32_t u = unr[(d - 0x7FC0) >> 7] + 0x101;
            d = (uint32_t)((0x2000080ull - (uint64_t)d * u) >> 8);
            d = (uint32_t)((0x0000080ull + (uint64_t)d * u) >> 8);
            return (uint32_t)std::min<uint64_t>(0x1FFFF, (n * d + 0x8000) >> 16);
        }
        g.flag |= F_DIV;
        return 0x1FFFF;
    }
    // M * v + T << 12 (linha i); m = matriz, vx/vy/vz = vetor
    void mat_vet(const int16_t m[3][3], const int32_t* t, int32_t vx, int32_t vy, int32_t vz, int l) {
        for (int i = 0; i < 3; i++) {
            int64_t a = t ? (int64_t)t[i] << 12 : 0;
            a = chk_mac(i + 1, a + (int64_t)m[i][0] * vx);
            a = chk_mac(i + 1, a + (int64_t)m[i][1] * vy);
            a = chk_mac(i + 1, a + (int64_t)m[i][2] * vz);
            g.mac[i + 1] = (int32_t)(a >> sf);
        }
        ir_de_mac(l);
    }
    void rtp(int n, bool ultimo) {
        const int32_t vx = g.v[n][0], vy = g.v[n][1], vz = g.v[n][2];
        int64_t m3 = 0;
        for (int i = 0; i < 3; i++) {
            int64_t a = (int64_t)g.tr[i] << 12;
            a = chk_mac(i + 1, a + (int64_t)g.rt[i][0] * vx);
            a = chk_mac(i + 1, a + (int64_t)g.rt[i][1] * vy);
            a = chk_mac(i + 1, a + (int64_t)g.rt[i][2] * vz);
            g.mac[i + 1] = (int32_t)(a >> sf);
            if (i == 2) m3 = a;
        }
        g.ir[1] = sat_ir(1, g.mac[1], lm);
        g.ir[2] = sat_ir(2, g.mac[2], lm);
        // IR3: a flag olha MAC3 >> 12 mesmo com sf = 0 (comportamento do console).
        {
            const int32_t v = g.mac[3];
            const int32_t lo = lm ? 0 : -0x8000;
            g.ir[3] = (int16_t)std::clamp<int32_t>(v, lo, 0x7FFF);
            const int32_t f = (int32_t)(m3 >> 12);
            if (f < -0x8000 || f > 0x7FFF) g.flag |= F_IR1 >> 2;
        }
        empurrar_sz((int32_t)(m3 >> 12));
        const int64_t div = dividir();
        int64_t sx = (int64_t)g.ofx + (int64_t)g.ir[1] * div;
        int64_t sy = (int64_t)g.ofy + (int64_t)g.ir[2] * div;
        set_mac0(sx);
        set_mac0(sy);
        int32_t x = (int32_t)(sx >> 16), y = (int32_t)(sy >> 16);
        if (x < -0x400) { x = -0x400; g.flag |= F_SX; }
        if (x > 0x3FF) { x = 0x3FF; g.flag |= F_SX; }
        if (y < -0x400) { y = -0x400; g.flag |= F_SY; }
        if (y > 0x3FF) { y = 0x3FF; g.flag |= F_SY; }
        g.sxy[0][0] = g.sxy[1][0]; g.sxy[0][1] = g.sxy[1][1];
        g.sxy[1][0] = g.sxy[2][0]; g.sxy[1][1] = g.sxy[2][1];
        g.sxy[2][0] = (int16_t)x; g.sxy[2][1] = (int16_t)y;
        if (ultimo) {
            const int64_t m0 = (int64_t)g.dqb + (int64_t)g.dqa * div;
            set_mac0(m0);
            int32_t i0 = (int32_t)(m0 >> 12);
            if (i0 < 0) { i0 = 0; g.flag |= F_IR0; }
            if (i0 > 0x1000) { i0 = 0x1000; g.flag |= F_IR0; }
            g.ir[0] = (int16_t)i0;
        }
    }
    void cor_vezes_ir() {  // MAC = [R*IR1, G*IR2, B*IR3] << 4
        for (int i = 0; i < 3; i++) set_mac(i + 1, ((int64_t)g.rgbc[i] * g.ir[i + 1]) << 4);
    }
    void luz(int n, int modo) {  // 0 = NCS, 1 = NCCS, 2 = NCDS
        mat_vet(g.llm, nullptr, g.v[n][0], g.v[n][1], g.v[n][2], lm);
        mat_vet(g.lcm, g.bk, g.ir[1], g.ir[2], g.ir[3], lm);
        if (modo == 0) { empurrar_cor(); return; }
        if (modo == 1) {
            cor_vezes_ir();
            ir_de_mac(lm);
            empurrar_cor();
            return;
        }
        for (int i = 0; i < 3; i++) g.mac[i + 1] = (int32_t)chk_mac(i + 1, ((int64_t)g.rgbc[i] * g.ir[i + 1]) << 4);
        interpolar_pre();
    }
    // Interpolação partindo de MAC (sem shift aplicado), como no NCDS/CDP/DPCS/INTPL.
    void interpolar_pre() {
        int64_t m[3] = {g.mac[1], g.mac[2], g.mac[3]};
        for (int i = 0; i < 3; i++) {
            const int64_t a = chk_mac(i + 1, ((int64_t)g.fc[i] << 12) - m[i]);
            g.ir[i + 1] = sat_ir(i + 1, (int32_t)(a >> sf), 0);
        }
        for (int i = 0; i < 3; i++) set_mac(i + 1, (int64_t)g.ir[i + 1] * g.ir[0] + m[i]);
        ir_de_mac(lm);
        empurrar_cor();
    }
};

}  // namespace

uint32_t gte_ler(const Gte& g, uint32_t r) {
    auto xy = [](int16_t x, int16_t y) { return (uint32_t)(uint16_t)x | ((uint32_t)(uint16_t)y << 16); };
    auto s16 = [](int16_t v) { return (uint32_t)(int32_t)v; };
    auto sat5 = [](int16_t v) { return (uint32_t)std::clamp(v / 0x80, 0, 0x1F); };
    auto cor = [](const uint8_t* c) { return (uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24; };
    switch (r) {
        case 0: return xy(g.v[0][0], g.v[0][1]);
        case 1: return s16(g.v[0][2]);
        case 2: return xy(g.v[1][0], g.v[1][1]);
        case 3: return s16(g.v[1][2]);
        case 4: return xy(g.v[2][0], g.v[2][1]);
        case 5: return s16(g.v[2][2]);
        case 6: return cor(g.rgbc);
        case 7: return g.otz;
        case 8: case 9: case 10: case 11: return s16(g.ir[r - 8]);
        case 12: case 13: case 14: return xy(g.sxy[r - 12][0], g.sxy[r - 12][1]);
        case 15: return xy(g.sxy[2][0], g.sxy[2][1]);
        case 16: case 17: case 18: case 19: return g.sz[r - 16];
        case 20: case 21: case 22: return cor(g.rgb[r - 20]);
        case 23: return g.res1;
        case 24: case 25: case 26: case 27: return (uint32_t)g.mac[r - 24];
        case 28: case 29: return sat5(g.ir[1]) | sat5(g.ir[2]) << 5 | sat5(g.ir[3]) << 10;
        case 30: return g.lzcs;
        case 31: return g.lzcr;
        case 32: return xy(g.rt[0][0], g.rt[0][1]);
        case 33: return xy(g.rt[0][2], g.rt[1][0]);
        case 34: return xy(g.rt[1][1], g.rt[1][2]);
        case 35: return xy(g.rt[2][0], g.rt[2][1]);
        case 36: return s16(g.rt[2][2]);
        case 37: case 38: case 39: return (uint32_t)g.tr[r - 37];
        case 40: return xy(g.llm[0][0], g.llm[0][1]);
        case 41: return xy(g.llm[0][2], g.llm[1][0]);
        case 42: return xy(g.llm[1][1], g.llm[1][2]);
        case 43: return xy(g.llm[2][0], g.llm[2][1]);
        case 44: return s16(g.llm[2][2]);
        case 45: case 46: case 47: return (uint32_t)g.bk[r - 45];
        case 48: return xy(g.lcm[0][0], g.lcm[0][1]);
        case 49: return xy(g.lcm[0][2], g.lcm[1][0]);
        case 50: return xy(g.lcm[1][1], g.lcm[1][2]);
        case 51: return xy(g.lcm[2][0], g.lcm[2][1]);
        case 52: return s16(g.lcm[2][2]);
        case 53: case 54: case 55: return (uint32_t)g.fc[r - 53];
        case 56: return (uint32_t)g.ofx;
        case 57: return (uint32_t)g.ofy;
        case 58: return s16((int16_t)g.h);  // lido com sinal (comportamento do console)
        case 59: return s16(g.dqa);
        case 60: return (uint32_t)g.dqb;
        case 61: return s16(g.zsf3);
        case 62: return s16(g.zsf4);
        case 63: return g.flag;
        default: return 0;
    }
}

void gte_esc(Gte& g, uint32_t r, uint32_t v) {
    const int16_t lo = (int16_t)(v & 0xFFFF), hi = (int16_t)(v >> 16);
    auto cor = [&](uint8_t* c) { for (int i = 0; i < 4; i++) c[i] = (uint8_t)(v >> (8 * i)); };
    switch (r) {
        case 0: g.v[0][0] = lo; g.v[0][1] = hi; break;
        case 1: g.v[0][2] = lo; break;
        case 2: g.v[1][0] = lo; g.v[1][1] = hi; break;
        case 3: g.v[1][2] = lo; break;
        case 4: g.v[2][0] = lo; g.v[2][1] = hi; break;
        case 5: g.v[2][2] = lo; break;
        case 6: cor(g.rgbc); break;
        case 7: g.otz = (uint16_t)v; break;
        case 8: case 9: case 10: case 11: g.ir[r - 8] = lo; break;
        case 12: case 13: case 14: g.sxy[r - 12][0] = lo; g.sxy[r - 12][1] = hi; break;
        case 15:
            g.sxy[0][0] = g.sxy[1][0]; g.sxy[0][1] = g.sxy[1][1];
            g.sxy[1][0] = g.sxy[2][0]; g.sxy[1][1] = g.sxy[2][1];
            g.sxy[2][0] = lo; g.sxy[2][1] = hi;
            break;
        case 16: case 17: case 18: case 19: g.sz[r - 16] = (uint16_t)v; break;
        case 20: case 21: case 22: cor(g.rgb[r - 20]); break;
        case 23: g.res1 = v; break;
        case 24: case 25: case 26: case 27: g.mac[r - 24] = (int32_t)v; break;
        case 28:
            g.ir[1] = (int16_t)((v & 0x1F) << 7);
            g.ir[2] = (int16_t)(((v >> 5) & 0x1F) << 7);
            g.ir[3] = (int16_t)(((v >> 10) & 0x1F) << 7);
            break;
        case 29: break;  // ORGB: só leitura
        case 30: {
            g.lzcs = v;
            const uint32_t x = (v & 0x80000000u) ? ~v : v;
            uint32_t n = 0;
            for (int b = 31; b >= 0 && !(x & (1u << b)); b--) n++;
            g.lzcr = n;
            break;
        }
        case 31: break;
        case 32: g.rt[0][0] = lo; g.rt[0][1] = hi; break;
        case 33: g.rt[0][2] = lo; g.rt[1][0] = hi; break;
        case 34: g.rt[1][1] = lo; g.rt[1][2] = hi; break;
        case 35: g.rt[2][0] = lo; g.rt[2][1] = hi; break;
        case 36: g.rt[2][2] = lo; break;
        case 37: case 38: case 39: g.tr[r - 37] = (int32_t)v; break;
        case 40: g.llm[0][0] = lo; g.llm[0][1] = hi; break;
        case 41: g.llm[0][2] = lo; g.llm[1][0] = hi; break;
        case 42: g.llm[1][1] = lo; g.llm[1][2] = hi; break;
        case 43: g.llm[2][0] = lo; g.llm[2][1] = hi; break;
        case 44: g.llm[2][2] = lo; break;
        case 45: case 46: case 47: g.bk[r - 45] = (int32_t)v; break;
        case 48: g.lcm[0][0] = lo; g.lcm[0][1] = hi; break;
        case 49: g.lcm[0][2] = lo; g.lcm[1][0] = hi; break;
        case 50: g.lcm[1][1] = lo; g.lcm[1][2] = hi; break;
        case 51: g.lcm[2][0] = lo; g.lcm[2][1] = hi; break;
        case 52: g.lcm[2][2] = lo; break;
        case 53: case 54: case 55: g.fc[r - 53] = (int32_t)v; break;
        case 56: g.ofx = (int32_t)v; break;
        case 57: g.ofy = (int32_t)v; break;
        case 58: g.h = (uint16_t)v; break;
        case 59: g.dqa = lo; break;
        case 60: g.dqb = (int32_t)v; break;
        case 61: g.zsf3 = lo; break;
        case 62: g.zsf4 = lo; break;
        case 63: {
            g.flag = v & 0x7FFFF000u;
            if (g.flag & 0x7F87E000u) g.flag |= 0x80000000u;
            break;
        }
        default: break;
    }
}

void gte_comando(Gte& g, uint32_t cmd) {
    g.flag = 0;
    Exec e(g, cmd);
    const int lm = e.lm;
    switch (cmd & 0x3F) {
        case 0x01: e.rtp(0, true); break;  // RTPS
        case 0x30: e.rtp(0, false); e.rtp(1, false); e.rtp(2, true); break;  // RTPT
        case 0x06: {  // NCLIP
            const int64_t x0 = g.sxy[0][0], y0 = g.sxy[0][1], x1 = g.sxy[1][0], y1 = g.sxy[1][1], x2 = g.sxy[2][0],
                          y2 = g.sxy[2][1];
            e.set_mac0(x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
            break;
        }
        case 0x0C: {  // OP
            const int64_t d1 = g.rt[0][0], d2 = g.rt[1][1], d3 = g.rt[2][2];
            e.set_mac(1, d2 * g.ir[3] - d3 * g.ir[2]);
            e.set_mac(2, d3 * g.ir[1] - d1 * g.ir[3]);
            e.set_mac(3, d1 * g.ir[2] - d2 * g.ir[1]);
            e.ir_de_mac(lm);
            break;
        }
        case 0x10:  // DPCS
            for (int i = 0; i < 3; i++) g.mac[i + 1] = (int32_t)((int64_t)g.rgbc[i] << 16);
            e.interpolar_pre();
            break;
        case 0x2A:  // DPCT
            for (int k = 0; k < 3; k++) {
                for (int i = 0; i < 3; i++) g.mac[i + 1] = (int32_t)((int64_t)g.rgb[0][i] << 16);
                e.interpolar_pre();
            }
            break;
        case 0x11:  // INTPL
            for (int i = 0; i < 3; i++) g.mac[i + 1] = (int32_t)((int64_t)g.ir[i + 1] << 12);
            e.interpolar_pre();
            break;
        case 0x29:  // DCPL
            for (int i = 0; i < 3; i++) g.mac[i + 1] = (int32_t)e.chk_mac(i + 1, ((int64_t)g.rgbc[i] * g.ir[i + 1]) << 4);
            e.interpolar_pre();
            break;
        case 0x28:  // SQR
            for (int i = 1; i <= 3; i++) e.set_mac(i, (int64_t)g.ir[i] * g.ir[i]);
            e.ir_de_mac(lm);
            break;
        case 0x12: {  // MVMVA
            const int mx = (cmd >> 17) & 3, vv = (cmd >> 15) & 3, cv = (cmd >> 13) & 3;
            int32_t x, y, z;
            if (vv == 3) { x = g.ir[1]; y = g.ir[2]; z = g.ir[3]; }
            else { x = g.v[vv][0]; y = g.v[vv][1]; z = g.v[vv][2]; }
            int16_t lixo[3][3] = {{(int16_t)-((int)g.rgbc[0] << 4), (int16_t)((int)g.rgbc[0] << 4), g.ir[0]},
                                  {g.rt[0][2], g.rt[0][2], g.rt[0][2]},
                                  {g.rt[1][1], g.rt[1][1], g.rt[1][1]}};
            const int16_t(*m)[3] = mx == 0 ? g.rt : mx == 1 ? g.llm : mx == 2 ? g.lcm : lixo;
            int32_t zero[3] = {0, 0, 0};
            const int32_t* t = cv == 0 ? g.tr : cv == 1 ? g.bk : cv == 2 ? g.fc : zero;
            if (cv == 2) {  // defeito do console: só as flags da 1ª coluna; o resultado ignora FC e a 1ª coluna
                for (int i = 0; i < 3; i++) {
                    const int64_t a = e.chk_mac(i + 1, ((int64_t)t[i] << 12) + (int64_t)m[i][0] * x);
                    e.sat_ir(i + 1, (int32_t)(a >> e.sf), 0);
                    int64_t b = e.chk_mac(i + 1, (int64_t)m[i][1] * y);
                    b = e.chk_mac(i + 1, b + (int64_t)m[i][2] * z);
                    g.mac[i + 1] = (int32_t)(b >> e.sf);
                }
                e.ir_de_mac(lm);
            } else {
                e.mat_vet(m, t, x, y, z, lm);
            }
            break;
        }
        case 0x1E: e.luz(0, 0); break;                                      // NCS
        case 0x20: for (int n = 0; n < 3; n++) e.luz(n, 0); break;        // NCT
        case 0x1B: e.luz(0, 1); break;                                      // NCCS
        case 0x3F: for (int n = 0; n < 3; n++) e.luz(n, 1); break;        // NCCT
        case 0x13: e.luz(0, 2); break;                                      // NCDS
        case 0x16: for (int n = 0; n < 3; n++) e.luz(n, 2); break;        // NCDT
        case 0x1C:  // CC
            e.mat_vet(g.lcm, g.bk, g.ir[1], g.ir[2], g.ir[3], lm);
            e.cor_vezes_ir();
            e.ir_de_mac(lm);
            e.empurrar_cor();
            break;
        case 0x14:  // CDP
            e.mat_vet(g.lcm, g.bk, g.ir[1], g.ir[2], g.ir[3], lm);
            for (int i = 0; i < 3; i++) g.mac[i + 1] = (int32_t)e.chk_mac(i + 1, ((int64_t)g.rgbc[i] * g.ir[i + 1]) << 4);
            e.interpolar_pre();
            break;
        case 0x2D: case 0x2E: {  // AVSZ3, AVSZ4
            const int64_t m = (cmd & 0x3F) == 0x2D ? (int64_t)g.zsf3 * (g.sz[1] + g.sz[2] + g.sz[3])
                                                    : (int64_t)g.zsf4 * (g.sz[0] + g.sz[1] + g.sz[2] + g.sz[3]);
            e.set_mac0(m);
            int64_t o = m >> 12;
            if (o < 0) { o = 0; g.flag |= F_SZ; }
            if (o > 0xFFFF) { o = 0xFFFF; g.flag |= F_SZ; }
            g.otz = (uint16_t)o;
            break;
        }
        case 0x3D:  // GPF
            for (int i = 1; i <= 3; i++) e.set_mac(i, (int64_t)g.ir[0] * g.ir[i]);
            e.ir_de_mac(lm);
            e.empurrar_cor();
            break;
        case 0x3E:  // GPL
            for (int i = 1; i <= 3; i++) e.set_mac(i, ((int64_t)g.mac[i] << e.sf) + (int64_t)g.ir[0] * g.ir[i]);
            e.ir_de_mac(lm);
            e.empurrar_cor();
            break;
        default: break;
    }
    if (g.flag & 0x7F87E000u) g.flag |= 0x80000000u;
}

}  // namespace rhemu::mips
