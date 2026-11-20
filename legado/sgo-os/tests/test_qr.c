/* Writes the RhOS QR encoder output as a PGM image (with quiet zone) for an external decoder to verify. */
#include "sgo_qr.h"
#include <stdio.h>
int main(int argc, char **argv)
{
    uint8_t m[QR_MAX * QR_MAX];
    int s, sc = 8, q = 4;
    if (argc < 3 || qr_encode(argv[1], m, &s)) return 1;
    FILE *f = fopen(argv[2], "wb");
    int W = (s + 2 * q) * sc;
    fprintf(f, "P5\n%d %d\n255\n", W, W);
    for (int y = 0; y < W; ++y) for (int x = 0; x < W; ++x) {
        int r = y / sc - q, c = x / sc - q;
        fputc(r >= 0 && c >= 0 && r < s && c < s && m[r * s + c] ? 0 : 255, f);
    }
    fclose(f);
    printf("versao %d (%dx%d)\n", (s - 17) / 4, s, s);
    return 0;
}
