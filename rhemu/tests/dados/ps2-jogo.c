// Programa nosso para medir o PS2 como um jogo de luta o usa (Prompt PS2, D-441): o ps2-disco.c quase só espera, este trabalha. A cada
// quadro: ossos e pele de dois personagens (matrizes pela VU0 em modo macro), colisão em ponto flutuante, listas, ordenação e
// descompressão em inteiros, uma textura misturada em MMI e mandada pelo caminho 3, cerca de 140 lotes de 60 vértices pela VU1 (com
// recorte, luz e perspectiva), sombra e brilho transparentes por cima, e espera do vídeo num laço sobre uma variável que a interrupção muda.
// Tudo calculado aqui, nada de fora. Montado por ps2-disco.sh, que grava ps2-jogo.hpp.
#include "ps2-sif.h"
typedef short s16;
typedef long long s64;
typedef signed char s8;
__asm__(".set noreorder\nchama AddIntcHandler,16\nchama EnableIntc,20\n.set reorder\n");
int AddIntcHandler(int, void*, int);
int EnableIntc(int);

// ---------------------------------------------------------------- VU1
#define SUP(d, t, s, fd, op) ((u32)(d) << 21 | (t) << 16 | (s) << 11 | (fd) << 6 | (op))
#define SUPA(d, t, s, k) SUP(d, t, s, (k) >> 2, 0x3C | ((k) & 3))
#define NOPS 0x2FFu
#define FIM 0x40000000u
#define INF(op, d, t, s, i) ((u32)(op) << 25 | (u32)(d) << 21 | (t) << 16 | (s) << 11 | ((i) & 0x7FF))
#define IMM15(op, t, s, i) ((u32)(op) << 25 | ((u32)(i) >> 11 & 15) << 21 | (t) << 16 | (s) << 11 | ((i) & 0x7FF))
#define INF2(d, t, s, k) (0x80000000u | (u32)(d) << 21 | (t) << 16 | (s) << 11 | ((k) >> 2) << 6 | 0x3C | ((k) & 3))
#define NOPI 0x8000033Cu
#define LQ(vf, vi, i) INF(0, 15, vf, vi, i)
#define SQ(vf, vi, i) INF(1, 15, vi, vf, i)
#define SOMAI(t, s, i) IMM15(8, t, s, i)
#define TIRAI(t, s, i) IMM15(9, t, s, i)
static const u32 micro[] __attribute__((aligned(16))) = {
    LQ(1, 0, 0), NOPS, LQ(2, 0, 1), NOPS, LQ(3, 0, 2), NOPS, LQ(4, 0, 3), NOPS,       // a matriz
    LQ(5, 0, 4), NOPS, LQ(6, 0, 5), NOPS, LQ(7, 0, 6), NOPS,                          // luz, 255, etiqueta
    LQ(19, 0, 7), NOPS, LQ(20, 0, 8), NOPS,                                           // meio e tamanho da tela
    INF2(0, 7, 0, 0x68), NOPS, NOPI, NOPS,                                            // XTOP vi7
    INF(4, 8, 2, 7, 0), NOPS, SOMAI(3, 7, 200), NOPS, SOMAI(5, 7, 1), NOPS,           // quantos; saída; entrada
    SOMAI(4, 3, 1), NOPS, NOPI, NOPS, SQ(7, 3, 0), NOPS,
    // laço: 24 pares por vértice
    LQ(11, 5, 0), NOPS, LQ(12, 5, 1), NOPS, LQ(13, 5, 2), NOPS, NOPI, NOPS,
    NOPI, SUPA(15, 11, 1, 24), NOPI, SUPA(15, 11, 2, 9),                              // MULAx, MADDAy
    NOPI, SUPA(15, 11, 3, 10), NOPI, SUP(15, 0, 4, 14, 0x0B),                         // MADDAz, MADDw vf14
    SOMAI(5, 5, 3), SUPA(15, 12, 12, 16), TIRAI(2, 2, 1), SUPA(12, 13, 13, 18),       // ITOF0 cor; ITOF12 uv
    NOPI, NOPS,
    INF2(3 << 2 | 3, 14, 0, 0x38), SUPA(14, 14, 14, 31),                              // DIV Q, 1, w; CLIP
    NOPI, SUP(15, 5, 12, 15, 0x2A), NOPI, SUP(2, 0, 0, 13, 0x13),                     // cor * luz; q da textura = 1
    NOPI, NOPS, NOPI, NOPS,
    INF(0x12, 0, 0, 0, 0) | 0x3FFFF, SUP(15, 6, 15, 15, 0x2F),                        // FCAND vi1; no máximo 255
    INF2(0, 0, 0, 0x3B), NOPS,                                                        // WAITQ
    SOMAI(8, 1, 0x7FFF), SUP(14, 0, 14, 16, 0x1C), NOPI, SUP(14, 0, 13, 17, 0x1C),    // tela e textura / w
    NOPI, SUPA(14, 0, 19, 27), NOPI, SUPA(15, 15, 15, 20),                            // MULAw; FTOI0 cor
    NOPI, SUP(14, 20, 16, 18, 0x29), SQ(17, 4, 0), NOPS,                              // MADD; textura
    NOPI, NOPS, SQ(15, 4, 1), NOPS,
    NOPI, SUPA(14, 18, 18, 21), NOPI, NOPS, NOPI, NOPS,                               // FTOI4
    INF2(1, 18, 8, 0x3D), NOPS, NOPI, NOPS, NOPI, NOPS, NOPI, NOPS,                   // fora do volume: não desenha (bit 15 de w)
    SQ(18, 4, 2), NOPS, SOMAI(4, 4, 3), NOPS,
    INF(0x29, 0, 2, 0, -38), NOPS, NOPI, NOPS,
    INF2(0, 0, 3, 0x6C), NOPS, NOPI, NOPS | FIM, NOPI, NOPS, NOPI, NOPS,
};

// ---------------------------------------------------------------- números e a VU0 em modo macro
static float seno(u32 a) {
    float x = (float)(s32)(a & 255) * (1.5707963f / 256.f);
    if (a & 256) x = 1.5707963f - x;
    const float q = x * x, s = x * (1.f - q * (0.16666667f - q * (0.0083333f - q * 0.00019841f)));
    return a & 512 ? -s : s;
}
static u32 bits(float f) { union { float f; u32 u; } x = {f}; return x.u; }
static inline float raiz(float f) {   // no EE a SQRT.S lê ft, não fs como nos outros MIPS: o montador não sabe
    register float r __asm__("$f12") = f;
    __asm__(".word 0x460C0304\n" : "+f"(r));
    return r;
}
typedef float vet[4] __attribute__((aligned(16)));
typedef vet mat[4];
#define STR(x) #x
#define LQC2(vf, off) ".word " STR(0xD8000000 | 4 << 21 | (vf) << 16 | (off)) "\n"   // de $4
#define LQC2B(vf, off) ".word " STR(0xD8000000 | 5 << 21 | (vf) << 16 | (off)) "\n"  // de $5
#define SQC2C(vf, off) ".word " STR(0xF8000000 | 6 << 21 | (vf) << 16 | (off)) "\n"  // em $6
#define V(d, t, s, fd, op) ".word " STR(0x4A000000 | (d) << 21 | (t) << 16 | (s) << 11 | (fd) << 6 | (op)) "\n"
#define VA(d, t, s, k) ".word " STR(0x4A000000 | (d) << 21 | (t) << 16 | (s) << 11 | ((k) >> 2) << 6 | 0x3C | ((k) & 3)) "\n"
#define LINHA(vf) VA(15, vf, 1, 24) VA(15, vf, 2, 9) VA(15, vf, 3, 10) V(15, vf, 4, vf, 0x0B)
static __attribute__((noinline)) void mat_mat(mat o, const mat a, const mat b) {   // o = a * b
    register const void* x __asm__("$4") = a;
    register const void* y __asm__("$5") = b;
    register void* z __asm__("$6") = o;
    __asm__ volatile(LQC2(1, 0) LQC2(2, 16) LQC2(3, 32) LQC2(4, 48) LQC2B(5, 0) LQC2B(6, 16) LQC2B(7, 32) LQC2B(8, 48)
                     LINHA(5) LINHA(6) LINHA(7) LINHA(8) SQC2C(5, 0) SQC2C(6, 16) SQC2C(7, 32) SQC2C(8, 48) : : "r"(x), "r"(y), "r"(z) : "memory");
}
// Pele: cada vértice por dois ossos, com pesos; a normal também, com o tamanho acertado pela divisão da VU0.
struct Vert { vet p, n; };
static __attribute__((noinline)) void pele(const struct Vert* v, const mat a, const mat b, vet* o, int n) {
    register const void* x __asm__("$4") = a;
    register const void* y __asm__("$5") = b;
    __asm__ volatile(LQC2(1, 0) LQC2(2, 16) LQC2(3, 32) LQC2(4, 48) LQC2B(5, 0) LQC2B(6, 16) LQC2B(7, 32) LQC2B(8, 48) : : "r"(x), "r"(y));
    for (; n--; v++, o += 2) {
        register const void* q __asm__("$4") = v;
        register void* z __asm__("$6") = o;
        __asm__ volatile(LQC2(9, 0) LQC2(10, 16)
                         VA(15, 9, 1, 24) VA(15, 9, 2, 9) VA(15, 9, 3, 10) V(15, 0, 4, 11, 0x0B)     // pelo osso a
                         VA(15, 9, 5, 24) VA(15, 9, 6, 9) VA(15, 9, 7, 10) V(15, 0, 8, 12, 0x0B)     // pelo osso b
                         V(15, 9, 11, 11, 0x1B) V(15, 9, 0, 13, 0x07) V(15, 13, 12, 12, 0x1B)        // * peso e * (1 - peso)
                         V(15, 12, 11, 11, 0x28)
                         VA(14, 10, 1, 24) VA(14, 10, 2, 9) V(14, 10, 3, 14, 0x0A)
                         V(14, 14, 14, 15, 0x2A) V(1, 15, 0, 15, 0x00) V(1, 15, 15, 15, 0x01) V(1, 15, 15, 15, 0x02)
                         ".word 0x4A000000|1<<25|3<<21|3<<23|15<<16|0<<11|0x3BE\n"                   // VRSQRT Q, vf0w, vf15w
                         ".word 0x4A0003BF\n" V(14, 0, 14, 14, 0x1C)                                 // VWAITQ; * Q
                         SQC2C(11, 0) SQC2C(14, 16) : : "r"(q), "r"(z) : "memory");
    }
}

// ---------------------------------------------------------------- dados do "jogo"
#define OSSOS 48
#define LOTES 24
#define VL 60
#define CORPOS 160
static mat local[OSSOS], mundo[2][OSSOS], proj;
static struct Vert malha[LOTES][VL];
static vet pronta[2][2][LOTES][VL * 2];          // dois quadros, dois personagens
static float cenario[20][VL][3] __attribute__((aligned(16)));
static u32 cor[2][2][LOTES + 1][VL] __attribute__((aligned(16))), cor_c[20][VL] __attribute__((aligned(16)));
static s16 uv[VL][2] __attribute__((aligned(16)));
static struct Corpo { float x, y, z, vx, vy, vz, r; int bate; struct Corpo* prox; u32 chave; } corpos[CORPOS];
static struct Corpo* ordem[CORPOS];
static u8 tex[2][128 * 128] __attribute__((aligned(64))), mistura[128 * 128] __attribute__((aligned(64))), lz[8192], solto[16384];
static u32 tabela[256] __attribute__((aligned(64))), lista_v[2][8192] __attribute__((aligned(64)));
static volatile u32 vsyncs;
static u32 acaso = 0x1234567;
static u32 sorte(void) { acaso = acaso * 1664525u + 1013904223u; return acaso >> 8; }
static int ao_vsync(int c) { (void)c; vsyncs++; return -1; }

static __attribute__((noinline)) void animar(int quem, u32 q) {
    for (int k = 0; k < OSSOS; k++) {
        const float a = seno(q * 6 + k * 37 + quem * 300) * 0.3f, b = seno(q * 5 + k * 91) * 0.25f;
        float x = a, y = b, z = a * b, w = 1.f;
        const float inv = 1.f / raiz(x * x + y * y + z * z + w * w);
        x *= inv, y *= inv, z *= inv, w *= inv;
        mat* m = &local[k];
        (*m)[0][0] = 1.f - 2.f * (y * y + z * z), (*m)[0][1] = 2.f * (x * y + w * z), (*m)[0][2] = 2.f * (x * z - w * y), (*m)[0][3] = 0.f;
        (*m)[1][0] = 2.f * (x * y - w * z), (*m)[1][1] = 1.f - 2.f * (x * x + z * z), (*m)[1][2] = 2.f * (y * z + w * x), (*m)[1][3] = 0.f;
        (*m)[2][0] = 2.f * (x * z + w * y), (*m)[2][1] = 2.f * (y * z - w * x), (*m)[2][2] = 1.f - 2.f * (x * x + y * y), (*m)[2][3] = 0.f;
        (*m)[3][0] = k ? 0.22f : (quem ? 0.6f : -1.8f), (*m)[3][1] = k ? 0.3f : -1.2f, (*m)[3][2] = 0.f, (*m)[3][3] = 1.f;
        if (!k) for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) mundo[quem][0][i][j] = (*m)[i][j];
        else mat_mat(mundo[quem][k], mundo[quem][(k - 1) >> 1], *m);
    }
}
static __attribute__((noinline)) void vestir(int quem, int lado) {
    for (int l = 0; l < LOTES; l++) {
        vet* o = pronta[lado][quem][l];
        pele(malha[l], mundo[quem][l * 2 + 1], mundo[quem][l], (vet*)0x70000000, VL);   // na memória rápida
        // Da memória rápida para a comum pelo DMA, como os jogos; a normal vira cor.
        R32(0x1000D080) = 0, R32(0x1000D010) = (u32)o & 0x1FFFFFF, R32(0x1000D020) = VL * 2, R32(0x1000D000) = 0x100;
        const vet* v = (const vet*)0x70000000;
        for (int k = 0; k < VL; k++) {
            const float d = v[2 * k + 1][0] * 0.57f + v[2 * k + 1][1] * 0.57f + v[2 * k + 1][2] * 0.57f;
            const int c = d > 0.5f ? 200 : d > 0.f ? 128 : 72;     // três tons, como desenho animado
            cor[lado][quem][l][k] = (u32)c | (u32)(c >> quem) << 8 | (u32)(quem ? 230 : 60) << 16 | 0x80000000u;
        }
        while (R32(0x1000D000) & 0x100) {}
    }
}
static __attribute__((noinline)) int tocar(struct Corpo* a, struct Corpo* b) {
    const float dx = a->x - b->x, dy = a->y - b->y, dz = a->z - b->z, d2 = dx * dx + dy * dy + dz * dz, s = a->r + b->r;
    if (d2 >= s * s || d2 == 0.f) return 0;
    const float d = raiz(d2), i = (s - d) / d * 0.5f;
    a->vx += dx * i, a->vy += dy * i, a->vz += dz * i, b->vx -= dx * i, b->vy -= dy * i, b->vz -= dz * i;
    return a->bate++, b->bate++, 1;
}
static __attribute__((noinline)) void mover(void) {
    struct Corpo* casa[16];
    for (int k = 0; k < 16; k++) casa[k] = 0;
    for (int k = 0; k < CORPOS; k++) {
        struct Corpo* c = &corpos[k];
        c->x += c->vx * 0.0166f, c->y += c->vy * 0.0166f, c->z += c->vz * 0.0166f, c->vy -= 0.1f;
        if (c->y < -1.f) c->y = -1.f, c->vy = -c->vy * 0.8f;
        if (c->x < -4.f || c->x > 4.f) c->vx = -c->vx, c->x = c->x < 0.f ? -4.f : 4.f;
        if (c->z < -4.f || c->z > 4.f) c->vz = -c->vz, c->z = c->z < 0.f ? -4.f : 4.f;
        c->bate = 0;
        const int h = ((int)(c->x + 4.f) >> 1 & 3) << 2 | ((int)(c->z + 4.f) >> 1 & 3);
        c->prox = casa[h], casa[h] = c;
        c->chave = (u32)(c->z * 4096.f) * 2654435761u;
    }
    for (int h = 0; h < 16; h++) for (struct Corpo* a = casa[h]; a; a = a->prox) for (struct Corpo* b = a->prox; b; b = b->prox) tocar(a, b);
    // ordem de desenho: ordenação por inserção em passos (shell)
    for (int k = 0; k < CORPOS; k++) ordem[k] = &corpos[k];
    for (int p = 40; p; p = p == 40 ? 13 : p == 13 ? 4 : p == 4 ? 1 : 0)
        for (int k = p; k < CORPOS; k++) {
            struct Corpo* c = ordem[k];
            int j = k;
            for (; j >= p && ordem[j - p]->chave > c->chave; j -= p) ordem[j] = ordem[j - p];
            ordem[j] = c;
        }
}
static __attribute__((noinline)) u32 soltar(const u8* e, u8* s) {   // LZSS
    u8* o = s;
    for (u32 b = 1;;) {
        if (b == 1) b = *e++ | 256;
        if (b & 1) *o++ = *e++;
        else {
            const u32 v = e[0] | (u32)e[1] << 8;
            e += 2;
            if (!v) return (u32)(o - s);
            const u8* d = o - (v >> 4);
            for (int n = (v & 15) + 3; n--;) *o++ = *d++;
        }
        b >>= 1;
    }
}
static u32 apertar(const u8* e, u32 n, u8* s) {   // só uma vez, na partida
    u8 *o = s, *m = 0;
    u32 b = 8;
    for (u32 k = 0; k <= n;) {
        if (b == 8) m = o++, *m = 0, b = 0;
        u32 mt = 0, md = 0;
        for (u32 d = 1; d < 512 && d <= k && k < n; d++) { u32 t = 0; while (t < 18 && k + t < n && e[k + t] == e[k + t - d]) t++; if (t > mt) mt = t, md = d; }
        if (k == n) { *o++ = 0, *o++ = 0; break; }
        if (mt >= 3) *o++ = (u8)(md << 4 | (mt - 3)), *o++ = (u8)(md >> 4), k += mt;
        else *m |= (u8)(1 << b), *o++ = e[k++];
        b++;
    }
    return (u32)(o - s);
}
static __attribute__((noinline)) void misturar(u8* o, const u8* a, const u8* b, int n) {   // 16 pontos por vez em MMI
    for (; n > 0; n -= 16, a += 16, b += 16, o += 16)
        __asm__ volatile("lq $8,0(%1)\nlq $9,0(%2)\npextlb $10,$0,$8\npextub $11,$0,$8\npextlb $12,$0,$9\npextub $13,$0,$9\npaddh $10,$10,$12\npaddh $11,$11,$13\n"
                         "psrlh $10,$10,1\npsrlh $11,$11,1\nppacb $8,$11,$10\nsq $8,0(%0)\n" : : "r"(o), "r"(a), "r"(b) : "$8", "$9", "$10", "$11", "$12", "$13", "memory");
}
static __attribute__((noinline)) u32 pensar(u32 q) {   // regras do jogo: tabela de saltos, divisões, contas de 64 bits
    u32 r = 0;
    u64 soma = q;
    static const u32 passos[16] = {3, 7, 1, 12, 5, 9, 2, 8, 0, 4, 11, 6, 15, 10, 14, 13};
    for (int k = 0; k < 6000; k++) {
        const u32 v = passos[(r + (u32)k) & 15];
        switch (v) {
            case 0: r += 3; break;
            case 1: r ^= (u32)k * 7; break;
            case 2: soma += (u64)r << 7; break;
            case 3: r = r * 31 + v; break;
            case 4: soma ^= soma >> 9; break;
            case 5: r += (u32)(soma >> 11 & 255) % 19u; break;
            case 6: r -= (u32)k; break;
            case 7: r = (r << 5) | (r >> 27); break;
            case 8: soma = soma * 5 + 1; break;
            case 9: r += solto[(r ^ (u32)k) & 16383]; break;
            case 10: r /= 3; break;
            case 11: soma -= r; break;
            default: r += (u32)((s32)r % 17);
        }
    }
    return r + (u32)soma;
}

// ---------------------------------------------------------------- listas
static u32* g;
static void etiqueta(int n) { g[0] = (u32)n | 0x8000, g[1] = 1u << 28, g[2] = 0xE, g[3] = 0, g += 4; }
static void reg(u32 r, u32 b, u32 a) { g[0] = b, g[1] = a, g[2] = r, g[3] = 0, g += 4; }
static void mandar_gif(const u32* de, u32 qwc) {
    R32(0x1000A010) = (u32)de & 0x1FFFFFFF, R32(0x1000A020) = qwc, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
}
static void imagem(const u32* d, u32 bp, u32 bw, u32 psm, int l, int a, u32 qwc) {
    u32* const antes = g;
    static u32 cab[2][28] __attribute__((aligned(64)));
    static int vez;
    vez ^= 1;
    g = cab[vez];
    etiqueta(4), cab[vez][0] &= ~0x8000u;
    reg(0x50, 0, bp | bw << 16 | psm << 24), reg(0x51, 0, 0), reg(0x52, (u32)l, (u32)a), reg(0x53, 0, 0);
    g[0] = qwc | 0x8000, g[1] = 2u << 26, g[2] = g[3] = 0, g = antes;
    FlushCache(0);
    mandar_gif(cab[vez], 6), mandar_gif(d, qwc);
}
#define XY(x, y) ((u32)((1728 + (x)) * 16) | (u32)((1824 + (y)) * 16) << 16)
static u32* w;
static void tag(u32 id, u32 qwc, const void* a, u32 c0, u32 c1) { w[0] = id << 28 | qwc, w[1] = (u32)a & 0x1FFFFFFF, w[2] = c0, w[3] = c1, w += 4; }
// Um lote: contagem, posições, cores e texturas intercaladas (STCYCL 3,1), cada uma por referência ao seu lugar na memória.
static void lote(const void* pos, int v4, const u32* cores) {
    tag(1, 1, 0, 0x01000101, 0x6C008000 | 1 << 16);
    w[0] = VL, w[1] = w[2] = w[3] = 0, w += 4;
    if (v4) tag(3, VL, pos, 0x01000103, 0x6C008001 | VL << 16);                // V4-32
    else tag(3, VL * 3 / 4, pos, 0x01000103, 0x68008001 | VL << 16);           // V3-32
    tag(3, VL / 4, cores, 0, 0x6E00C002 | VL << 16);                           // V4-8 sem sinal
    tag(3, VL / 4, uv, 0, 0x65008003 | VL << 16);                              // V2-16
    tag(1, 0, 0, 0, 0x14000000);                                               // MSCAL 0
}
static void registros(u32 n, const u32 (*r)[3]) {   // pelo caminho 2, no meio da lista
    tag(1, n + 1, 0, 0x11000000, 0x50000000 | (n + 1));
    g = w, etiqueta((int)n);
    for (u32 k = 0; k < n; k++) reg(r[k][0], r[k][1], r[k][2]);
    w = g;
}
static void constantes(const mat m, float luz, u32 prim) {
    tag(1, 9, 0, 0x01000101, 0x6C000000 | 9 << 16);
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) *w++ = bits(m[i][j]);
    *w++ = bits(luz), *w++ = bits(luz), *w++ = bits(luz), *w++ = bits(1.f);
    for (int j = 0; j < 4; j++) *w++ = bits(255.f);
    *w++ = VL | 0x8000, *w++ = 1u << 14 | prim << 15 | 3u << 28, *w++ = 0x512, *w++ = 0;
    *w++ = bits(2048.f), *w++ = bits(2048.f), *w++ = bits(8000000.f), *w++ = bits(0.f);
    *w++ = bits(320.f), *w++ = bits(-224.f), *w++ = bits(-7000000.f), *w++ = bits(0.f);
}

static void preparar(void) {
    for (int l = 0; l < LOTES; l++) for (int k = 0; k < VL; k++) {   // cada lote é uma faixa em volta de um osso
        struct Vert* v = &malha[l][k];
        const u32 a = (u32)(k >> 1) * 1024 / 29;
        const float r = 0.16f + 0.02f * (float)(l & 3), y = (k & 1 ? 0.12f : -0.12f);
        v->p[0] = seno(a) * r, v->p[1] = y, v->p[2] = seno(a + 256) * r, v->p[3] = 0.25f + 0.5f * (float)(k & 1);
        v->n[0] = seno(a), v->n[1] = y, v->n[2] = seno(a + 256), v->n[3] = 0.f;
    }
    for (int l = 0; l < 20; l++) for (int k = 0; k < VL; k++) {
        cenario[l][k][0] = (float)(k >> 1) * 0.4f - 5.8f, cenario[l][k][1] = l < 16 ? -1.5f : (float)(l - 16 + (k & 1)) - 1.5f;
        cenario[l][k][2] = l < 16 ? (float)(l + (k & 1)) * 0.5f - 4.f : 4.f;
        cor_c[l][k] = ((k >> 1 ^ l) & 1 ? 0x80607080u : 0x80908070u) + (u32)l;
    }
    for (int k = 0; k < VL; k++) uv[k][0] = (s16)((k >> 1) * 1024), uv[k][1] = (s16)((k & 1) * 4096);
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) tex[0][y * 128 + x] = (u8)((x >> 3 ^ y >> 3) & 1 ? x + y : 255 - x), tex[1][y * 128 + x] = (u8)(x * y >> 6);
    for (u32 k = 0; k < 256; k++) tabela[(k & 0xE7) | (k & 8) << 1 | (k & 16) >> 1] = (128 + (k >> 1)) | (255 - (k >> 2)) << 8 | (100 + (k >> 1)) << 16 | 0x80000000u;
    for (int k = 0; k < CORPOS; k++) {
        struct Corpo* c = &corpos[k];
        c->x = (float)(s32)(sorte() & 1023) / 128.f - 4.f, c->y = (float)(s32)(sorte() & 255) / 128.f, c->z = (float)(s32)(sorte() & 1023) / 128.f - 4.f;
        c->vx = (float)(s32)(sorte() & 255) / 128.f - 1.f, c->vy = 0.f, c->vz = (float)(s32)(sorte() & 255) / 128.f - 1.f, c->r = 0.25f;
    }
    apertar(tex[1], 8192, lz);
}

void principal(void) {
    texto("jogo\n");
    R32(0x1000E010) = 32;
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 0);
    R64(0x12000000) = 0x66, R64(0x12000020) = 1;
    R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u;
    R64(0x12000090) = 10u << 9;
    R64(0x120000E0) = 0;
    preparar();
    texto("preparado\n");
    // ---- som: o mesmo módulo do ps2-disco.c
    {
        volatile u32* p = SEM(pacote);
        p[2] = 0x80000002, p[3] = 0, p[4] = (u32)recebe, comando(0, 0, 0);
        p[2] = 0x80000002, p[3] = 1, comando(0, 0, 0);
        while (!(R32(0x1000E010) & 32)) {}
        *(volatile u32*)SEM(recebe) = 0, R32(0x1000E010) = 32;
        u32 buf, s = ligar(0x80000006, &buf);
        const char* n = "cdrom0:\\SOM.IRX;1";
        char* d = (char*)envia + 8;
        for (int k = 0; k < 504; k++) ((char*)envia)[k] = 0;
        while (*n) *d++ = *n++;
        chamar(s, buf, 0, 504, 8);
    }
    imagem(tabela, 0x3900, 1, 0, 16, 16, 64);
    // ---- VU1: programa e as duas metades da memória
    w = lista_v[0];
    const u32 n = sizeof micro / 8;
    *w++ = 0x01000404, *w++ = 0x03000000 | 16, *w++ = 0x02000000 | 496, *w++ = 0x4A000000 | n << 16;
    for (u32 k = 0; k < 2 * n; k++) *w++ = micro[k];
    while ((w - lista_v[0]) & 3) *w++ = 0;
    FlushCache(0);
    R32(0x10009010) = (u32)lista_v[0], R32(0x10009020) = (u32)(w - lista_v[0]) / 4, R32(0x10009000) = 0x101;
    while (R32(0x10009000) & 0x100) {}
    AddIntcHandler(2, ao_vsync, 0), EnableIntc(2);
    texto("quadros\n");
    u32 conta = 0;
    for (u32 q = 0;; q++) {
        const int lado = q & 1;
        // ---- a conta do jogo
        animar(0, q), animar(1, q);
        vestir(0, lado), vestir(1, lado);
        mover();
        conta += pensar(q);
        conta += soltar(lz, solto);
        misturar(mistura, tex[0], q & 2 ? solto : tex[1], 128 * 128);
        R32(0x02000000 - 64) = conta;
        // ---- a lista do quadro
        const float s = seno(q * 2) * 0.35f, c = raiz(1.f - s * s);
        const mat camera = {{c * 2.5f, 0.f, s, s}, {0.f, 3.4f, 0.f, 0.f}, {-s * 2.5f, 0.f, c, c}, {0.f, 0.f, 6.f, 6.5f}};
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) proj[i][j] = camera[i][j];
        w = lista_v[lado];
        const u32 tela[][3] = {{0x4C, (u32)(lado ? 140 : 0) | 10u << 16, 0}, {0x4E, 280 | 1u << 24, 0}, {0x18, 1728 << 4, 1824 << 4}, {0x40, 639u << 16, 447u << 16}, {0x47, 1u << 16 | 1u << 17, 0},
                               {0x46, 1, 0}, {0x1A, 1, 0}, {0x3B, 0x80, 0}, {0x42, 0x44, 0}, {0x00, 6, 0}, {0x01, 0x80503018, 0x3F800000}, {0x05, XY(0, 0), 0}, {0x05, XY(640, 448), 0},
                               {0x47, 1u << 16 | 2u << 17, 0}, {0x06, 0x3800 | 2u << 14 | 19u << 20 | 7u << 26 | 7u << 30, 7u >> 2 | 1u << 2 | 0x3900u << 5 | 1u << 29}, {0x14, 1 << 5 | 1 << 6, 0}, {0x08, 0, 0}, {0x3F, 0, 0}};
        registros(sizeof tela / sizeof tela[0], tela);
        constantes(proj, 1.f, 4 | 1 << 3 | 1 << 4);
        for (int l = 0; l < 20; l++) lote(cenario[l], 0, cor_c[l]);
        for (int passada = 0; passada < 2; passada++) {   // o corpo e, por cima, o contorno transparente
            tag(1, 0, 0, 0x11000000, 0);
            constantes(proj, passada ? 0.4f : 1.f, passada ? 4 | 1 << 3 | 1 << 4 | 1 << 6 : 4 | 1 << 3 | 1 << 4);
            for (int k = 0; k < 2; k++) for (int l = 0; l < LOTES; l++) {
                // posição e normal intercaladas: STCYCL 2,1 não dá com três; a posição vai em blocos de um, pulando a normal
                static vet so[2][2][LOTES][VL];
                if (!passada) for (int v = 0; v < VL; v++) *(u64*)so[lado][k][l][v] = *(u64*)pronta[lado][k][l][2 * v], ((u64*)so[lado][k][l][v])[1] = ((u64*)pronta[lado][k][l][2 * v])[1];
                lote(so[lado][k][l], 1, cor[lado][k][l]);
            }
        }
        // ---- as bolinhas da colisão: retângulos misturados, e um brilho na tela toda
        tag(1, 1 + 2 + CORPOS / 2 * 3 + 6, 0, 0x11000000, 0x50000000 | (1 + 2 + CORPOS / 2 * 3 + 6));
        g = w, etiqueta(2 + CORPOS / 2 * 3 + 6);
        reg(0x47, 1u << 16 | 1u << 17, 0), reg(0x00, 6 | 1 << 6, 0);
        for (int k = 0; k < CORPOS / 2; k++) {
            const struct Corpo* b = ordem[k];
            const float i = 40.f / (b->z + 7.f);
            const int x = 320 + (int)(b->x * i * 6.f), y = 224 - (int)(b->y * i * 6.f), t = (int)(i * 2.f);
            reg(0x01, 0x40000000u | (u32)(b->bate ? 0xFF : 0x40C0FF), 0x3F800000), reg(0x05, XY(x - t, y - t), 0), reg(0x05, XY(x + t, y + t), 0);
        }
        reg(0x01, 0x10FFE0A0, 0x3F800000), reg(0x05, XY(0, 0), 0), reg(0x05, XY(640, 448), 0);
        reg(0x01, 0x30000000, 0x3F800000), reg(0x05, XY(0, 400), 0), reg(0x05, XY(640, 448), 0);
        w = g;
        tag(7, 0, 0, 0, 0);
        // ---- espera o vídeo, troca a tela, manda a textura e a lista
        const u32 v = vsyncs;
        while (vsyncs == v) {}
        while (R32(0x10009000) & 0x100) {}
        R64(0x12000090) = (lado ? 0u : 140u) | 10u << 9;
        imagem((const u32*)mistura, 0x3800, 2, 19, 128, 128, 1024);
        R32(0x10009030) = (u32)lista_v[lado], R32(0x10009020) = 0, R32(0x10009000) = 0x145;
        if ((q & 63) == 63) texto(".");
    }
}
