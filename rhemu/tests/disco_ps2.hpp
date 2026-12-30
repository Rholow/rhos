// RH-Emu — a ISO do nosso disco de teste do PS2 (S6): o programa do EE (dados/ps2-disco.c), o módulo de som e o SYSTEM.CNF.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "dados/ps2-disco.hpp"

namespace disco_ps2 {
inline void le_be(uint8_t* p, uint32_t v) { for (int k = 0; k < 4; k++) p[k] = (uint8_t)(v >> 8 * k), p[7 - k] = p[k]; }
inline std::vector<uint8_t> entrada(const std::string& nome, uint32_t lba, uint32_t tam, bool pasta) {
    std::vector<uint8_t> r((33 + nome.size() + 1) & ~size_t(1));
    r[0] = (uint8_t)r.size(), le_be(&r[2], lba), le_be(&r[10], tam);
    r[18] = 126, r[19] = r[20] = 1, r[25] = pasta ? 2 : 0, r[28] = r[31] = 1, r[32] = (uint8_t)nome.size();
    std::memcpy(&r[33], nome.data(), nome.size());
    return r;
}
inline std::vector<uint8_t> montar_iso(const uint32_t* prog = kPs2Disco, size_t palavras = std::size(kPs2Disco), const std::vector<uint8_t>& extra = {},
                                       const uint32_t* som = kPs2Som, size_t som_palavras = std::size(kPs2Som)) {
    const std::string cnf = "BOOT2 = cdrom0:\\RHPS_000.01;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n";
    const auto bytes = [](const uint32_t* w, size_t n) { std::vector<uint8_t> b(4 * n); std::memcpy(b.data(), w, b.size()); return b; };
    std::vector<std::pair<std::string, std::vector<uint8_t>>> arqs = {
        {"RHPS_000.01;1", bytes(prog, palavras)}, {"SOM.IRX;1", bytes(som, som_palavras)}, {"SYSTEM.CNF;1", {cnf.begin(), cnf.end()}}};
    if (!extra.empty()) arqs.insert(arqs.begin(), {"DISCO.BIN;1", extra});
    std::vector<uint8_t> d(128 * 2048), dir(2048);
    size_t o = 0;
    uint32_t lba = 24;
    const auto por = [&](const std::vector<uint8_t>& e) { std::copy(e.begin(), e.end(), dir.begin() + (long)o), o += e.size(); };
    por(entrada(std::string(1, '\0'), 20, 2048, true)), por(entrada(std::string(1, '\1'), 20, 2048, true));
    for (const auto& [n, c] : arqs) {
        por(entrada(n, lba, (uint32_t)c.size(), false));
        std::copy(c.begin(), c.end(), d.begin() + lba * 2048);
        lba += (uint32_t)(c.size() + 2047) / 2048;
    }
    std::copy(dir.begin(), dir.end(), d.begin() + 20 * 2048);
    uint8_t* v = &d[16 * 2048];
    v[0] = 1, std::memcpy(v + 1, "CD001", 5), v[6] = 1, std::memset(v + 8, ' ', 64), std::memcpy(v + 8, "PLAYSTATION", 11), std::memcpy(v + 40, "RHEMU", 5);
    le_be(v + 80, 128), v[120] = v[123] = v[124] = v[127] = 1, v[129] = v[130] = 8;
    const auto raiz = entrada(std::string(1, '\0'), 20, 2048, true);
    std::copy(raiz.begin(), raiz.end(), v + 156);
    v[2048] = 255, std::memcpy(v + 2049, "CD001", 5), v[2054] = 1;
    return d;
}
}  // namespace disco_ps2
