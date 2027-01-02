// O fim dos programas de ps2-remendo.c: pinta a tela de uma cor só (204080) e a liga. Se algo antes não acabar, ela nunca liga.
NI static void ligar_tela(void) {
    static u32 g[4 * 9] __attribute__((aligned(64)));
    static const u32 r[8][3] = {{0x4C, 10u << 16, 0}, {0x18, 0, 0}, {0x40, 639u << 16, 447u << 16}, {0x4E, 0, 1}, {0x00, 6, 0}, {0x01, 0x80804020, 0}, {0x05, 0, 0}, {0x05, 640u << 4 | 448u << 20, 0}};
    g[0] = 8 | 0x8000, g[1] = 1u << 28, g[2] = 0xE, g[3] = 0;
    for (int n = 0; n < 8; n++) g[4 * n + 4] = r[n][1], g[4 * n + 5] = r[n][2], g[4 * n + 6] = r[n][0], g[4 * n + 7] = 0;
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 0);
    FlushCache(0);
    R32(0x1000A010) = (u32)g, R32(0x1000A020) = 9, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
    R64(0x12000090) = 10u << 9, R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u, R64(0x12000000) = 0x8022;
    texto("tela ligada\n");
    for (;;) { R64(0x12001000) = 8; while (!(R32(0x12001000) & 8)) {} }
}
