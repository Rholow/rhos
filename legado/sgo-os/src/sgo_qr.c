/* Minimal QR code encoder (ISO/IEC 18004): byte mode, error correction level L, versions 1-5 (single RS block),
 * fixed mask 0. Enough for short URLs (up to 106 bytes). */
#include "sgo_qr.h"
#include <string.h>

static const int data_cw[6] = { 0, 19, 34, 55, 80, 108 }, ecc_cw[6] = { 0, 7, 10, 15, 20, 26 };
static uint8_t gexp[512], glog[256];

static void gf_init(void)
{
    int x = 1;
    if (gexp[0]) return;
    for (int i = 0; i < 255; ++i) { gexp[i] = (uint8_t)x; glog[x] = (uint8_t)i; x <<= 1; if (x & 0x100) x ^= 0x11d; }
    for (int i = 255; i < 512; ++i) gexp[i] = gexp[i - 255];
}
static uint8_t gmul(uint8_t a, uint8_t b) { return a && b ? gexp[glog[a] + glog[b]] : 0; }

static void rs(const uint8_t *data, int n, uint8_t *ecc, int ne)
{
    uint8_t gen[32] = { 1 };
    int gl = 1;
    if (ne <= 0 || ne > 30) return;
    for (int i = 0; i < ne; ++i) {          /* gen *= (x - a^i) */
        uint8_t ng[32] = { 0 };
        for (int j = 0; j < gl; ++j) { ng[j] ^= gen[j]; ng[j + 1] ^= gmul(gen[j], gexp[i]); }
        memcpy(gen, ng, sizeof gen); ++gl;
    }
    memset(ecc, 0, (size_t)ne);
    for (int i = 0; i < n; ++i) {
        uint8_t f = data[i] ^ ecc[0];
        memmove(ecc, ecc + 1, (size_t)ne - 1); ecc[ne - 1] = 0;
        for (int j = 0; j < ne; ++j) ecc[j] ^= gmul(gen[j + 1], f);
    }
}

static uint8_t mod[QR_MAX * QR_MAX], fn[QR_MAX * QR_MAX];   /* module value, function-pattern flag */
static int S;
static void setm(int r, int c, int v) { if (r >= 0 && c >= 0 && r < S && c < S) { mod[r * S + c] = (uint8_t)v; fn[r * S + c] = 1; } }

static void finder(int r, int c)
{
    for (int i = -1; i <= 7; ++i) for (int j = -1; j <= 7; ++j) {
        int in = i >= 0 && i <= 6 && j >= 0 && j <= 6;
        int v = in && (i == 0 || i == 6 || j == 0 || j == 6 || (i >= 2 && i <= 4 && j >= 2 && j <= 4));
        setm(r + i, c + j, v);
    }
}

int qr_encode(const char *text, uint8_t *out, int *size)
{
    int len = (int)strlen(text), v, nbits = 0, total;
    uint8_t buf[160] = { 0 }, ecc[32];
    gf_init();
    for (v = 1; v <= 5 && len + 2 > data_cw[v]; ++v) {}
    if (v > 5) return -1;
    #define PUT(val, n) do { for (int _b = (n) - 1; _b >= 0; --_b) { if (((val) >> _b) & 1) buf[nbits >> 3] |= (uint8_t)(0x80 >> (nbits & 7)); ++nbits; } } while (0)
    PUT(4, 4); PUT(len, 8);
    for (int i = 0; i < len; ++i) PUT((unsigned char)text[i], 8);
    { int room = data_cw[v] * 8 - nbits; PUT(0, room < 4 ? room : 4); }
    nbits = (nbits + 7) & ~7;
    for (int i = nbits / 8, k = 0; i < data_cw[v]; ++i, ++k) buf[i] = k % 2 ? 0x11 : 0xEC;
    rs(buf, data_cw[v], ecc, ecc_cw[v]);
    memcpy(buf + data_cw[v], ecc, (size_t)ecc_cw[v]);
    total = data_cw[v] + ecc_cw[v];

    S = 17 + 4 * v;
    memset(mod, 0, sizeof mod); memset(fn, 0, sizeof fn);
    finder(0, 0); finder(0, S - 7); finder(S - 7, 0);
    for (int i = 8; i < S - 8; ++i) { setm(6, i, i % 2 == 0); setm(i, 6, i % 2 == 0); }
    if (v >= 2) { int a = S - 7; for (int i = -2; i <= 2; ++i) for (int j = -2; j <= 2; ++j) setm(a + i, a + j, i == -2 || i == 2 || j == -2 || j == 2 || (i == 0 && j == 0)); }
    for (int i = 0; i < 9; ++i) { if (!fn[8 * S + i]) setm(8, i, 0); if (!fn[i * S + 8]) setm(i, 8, 0); }   /* format areas */
    for (int i = 0; i < 8; ++i) { setm(8, S - 1 - i, 0); setm(S - 1 - i, 8, 0); }
    setm(4 * v + 9, 8, 1);                                                                                /* dark module */

    {   /* data, zigzag from the bottom right, mask 0: (r + c) % 2 == 0 */
        int bit = 0, up = 1;
        for (int c = S - 1; c > 0; c -= 2) {
            if (c == 6) --c;
            for (int k = 0; k < S; ++k) {
                int r = up ? S - 1 - k : k;
                for (int d = 0; d < 2; ++d) {
                    int cc = c - d, b = 0;
                    if (fn[r * S + cc]) continue;
                    if (bit < total * 8) b = (buf[bit >> 3] >> (7 - (bit & 7))) & 1;
                    ++bit;
                    mod[r * S + cc] = (uint8_t)(b ^ ((r + cc) % 2 == 0));
                }
            }
            up = !up;
        }
    }
    {   /* format: level L (01), mask 000, BCH(15,5), XOR 0x5412 */
        int d = 0x08, rem = d << 10, fmt;
        for (int i = 14; i >= 10; --i) if (rem & (1 << i)) rem ^= 0x537 << (i - 10);
        fmt = ((d << 10) | rem) ^ 0x5412;
        for (int i = 0; i < 15; ++i) {
            int b = (fmt >> i) & 1;
            /* around the top-left finder */
            if (i < 6) mod[i * S + 8] = (uint8_t)b; else if (i < 8) mod[(i + 1) * S + 8] = (uint8_t)b; else if (i == 8) mod[8 * S + 7] = (uint8_t)b; else mod[8 * S + (14 - i)] = (uint8_t)b;
            /* split copy: bottom-left and top-right */
            if (i < 8) mod[8 * S + (S - 1 - i)] = (uint8_t)b; else mod[(S - 15 + i) * S + 8] = (uint8_t)b;
        }
    }
    memcpy(out, mod, (size_t)S * S);
    *size = S;
    return 0;
}
