// RH-Emu — imagens de disco montadas pelos testes, sem nenhum jogo de verdade: ELF, PS-X EXE, ISO 9660, PARAM.SFO.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

inline void p16(std::vector<uint8_t>& d, size_t o, uint32_t v) { d[o] = (uint8_t)v; d[o + 1] = (uint8_t)(v >> 8); }
inline void p32(std::vector<uint8_t>& d, size_t o, uint32_t v) {
    for (int k = 0; k < 4; k++) d[o + k] = (uint8_t)(v >> (8 * k));
}
inline void b32(std::vector<uint8_t>& d, size_t o, uint32_t v) {
    for (int k = 0; k < 4; k++) d[o + k] = (uint8_t)(v >> (24 - 8 * k));
}
inline void texto(std::vector<uint8_t>& d, size_t o, const std::string& t) { std::memcpy(d.data() + o, t.data(), t.size()); }

// ------------------------------------------------------------------ imagens de teste
// ELF de 32 bits little-endian: um PT_LOAD; IRX (tipo 0xFF80) com a seção .iopmod e o nome do módulo.
inline std::vector<uint8_t> elf(uint32_t entrada, uint32_t carga, uint32_t tam, const std::string& modulo = "") {
    const bool irx = !modulo.empty();
    std::vector<uint8_t> d(irx ? 52 + 32 + 64 + 80 : 52 + 32 + 64, 0);
    texto(d, 0, "\x7F" "ELF");
    d[4] = 1; d[5] = 1; d[6] = 1;
    p16(d, 16, irx ? 0xFF80 : 2);
    p16(d, 18, 8);  // MIPS
    p32(d, 20, 1);
    p32(d, 24, entrada);
    p32(d, 28, 52);
    p16(d, 40, 52); p16(d, 42, 32); p16(d, 44, 1);
    p32(d, 52, 1);         // PT_LOAD
    p32(d, 52 + 4, 0x80);  // offset
    p32(d, 52 + 8, carga);
    p32(d, 52 + 16, tam);
    p32(d, 52 + 20, tam);
    if (irx) {
        const size_t io = 52 + 32;  // .iopmod
        p32(d, io + 4, entrada);
        p32(d, io + 8, 0x1234);
        texto(d, io + 26, modulo);
        const size_t sh = 52 + 32 + 64;
        p32(d, 32, (uint32_t)sh);
        p16(d, 46, 40); p16(d, 48, 2);
        p32(d, sh + 40 + 4, 0x70000080);
        p32(d, sh + 40 + 16, (uint32_t)io);
        p32(d, sh + 40 + 20, 26 + (uint32_t)modulo.size() + 1);
    }
    return d;
}

inline std::vector<uint8_t> psx_exe(uint32_t pc, uint32_t carga) {
    std::vector<uint8_t> d(0x800 + 0x800, 0);
    texto(d, 0, "PS-X EXE");
    p32(d, 0x10, pc);
    p32(d, 0x14, 0x8001F000);
    p32(d, 0x18, carga);
    p32(d, 0x1C, 0x800);
    return d;
}

struct ArqIso { std::string caminho; std::vector<uint8_t> dados; };

// ISO 9660 mínimo: descritor primário no setor base+16, uma pasta por setor, arquivos em seguida.
inline std::vector<uint8_t> montar_iso(const std::vector<ArqIso>& arqs, uint32_t base = 0, const std::vector<uint8_t>& setor0 = {}) {
    std::vector<std::string> pastas = {""};
    for (auto& a : arqs)
        for (size_t p = a.caminho.find('/'); p != std::string::npos; p = a.caminho.find('/', p + 1))
            if (std::find(pastas.begin(), pastas.end(), a.caminho.substr(0, p)) == pastas.end())
                pastas.push_back(a.caminho.substr(0, p));
    std::map<std::string, uint32_t> lba;
    uint32_t prox = 18;
    for (auto& p : pastas) lba[p] = base + prox++;
    std::vector<uint32_t> lba_arq;
    for (auto& a : arqs) {
        lba_arq.push_back(base + prox);
        prox += std::max<uint32_t>(1, (uint32_t)((a.dados.size() + 2047) / 2048));
    }
    std::vector<uint8_t> img((size_t)prox * 2048, 0);
    if (!setor0.empty()) std::memcpy(img.data(), setor0.data(), std::min<size_t>(2048, setor0.size()));
    auto registro = [](std::vector<uint8_t>& d, size_t o, const std::string& nome, uint32_t l, uint32_t tam, bool pasta) {
        const size_t n = 33 + nome.size() + ((nome.size() % 2) == 0 ? 1 : 0);
        d[o] = (uint8_t)n;
        p32(d, o + 2, l);
        b32(d, o + 6, l);
        p32(d, o + 10, tam);
        b32(d, o + 14, tam);
        d[o + 25] = pasta ? 2 : 0;
        d[o + 28] = 1;
        d[o + 32] = (uint8_t)nome.size();
        std::memcpy(d.data() + o + 33, nome.data(), nome.size());
        return n;
    };
    // PVD e terminador
    uint8_t* pvd = img.data() + 16 * 2048;
    pvd[0] = 1;
    std::memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    std::memset(pvd + 8, ' ', 64);
    std::memcpy(pvd + 8, "PLAYSTATION", 11);
    std::memcpy(pvd + 40, "RHEMU_TESTE", 11);
    {
        std::vector<uint8_t> r(34, 0);
        registro(r, 0, std::string(1, '\0'), lba[""], 2048, true);
        std::memcpy(pvd + 156, r.data(), 34);
    }
    uint8_t* fim = img.data() + 17 * 2048;
    fim[0] = 255;
    std::memcpy(fim + 1, "CD001", 5);
    for (auto& p : pastas) {
        std::vector<uint8_t> d(2048, 0);
        size_t o = 0;
        o += registro(d, o, std::string(1, '\0'), lba[p], 2048, true);
        o += registro(d, o, std::string(1, '\1'), lba[""], 2048, true);
        for (size_t i = 0; i < arqs.size(); i++) {
            const auto& c = arqs[i].caminho;
            const auto b = c.find_last_of('/');
            if ((b == std::string::npos ? "" : c.substr(0, b)) == p)
                o += registro(d, o, (b == std::string::npos ? c : c.substr(b + 1)) + ";1", lba_arq[i], (uint32_t)arqs[i].dados.size(), false);
        }
        for (auto& q : pastas) {
            if (q.empty()) continue;
            const auto b = q.find_last_of('/');
            if ((b == std::string::npos ? "" : q.substr(0, b)) == p)
                o += registro(d, o, b == std::string::npos ? q : q.substr(b + 1), lba[q], 2048, true);
        }
        std::memcpy(img.data() + (size_t)(lba[p] - base) * 2048, d.data(), 2048);
    }
    for (size_t i = 0; i < arqs.size(); i++)
        std::memcpy(img.data() + (size_t)(lba_arq[i] - base) * 2048, arqs[i].dados.data(), arqs[i].dados.size());
    return img;
}

// Setores de 2048 -> 2352 (modo 1: dados em 16; modo 2 forma 1: em 24).
inline std::vector<uint8_t> cru(const std::vector<uint8_t>& iso, int modo) {
    std::vector<uint8_t> r(iso.size() / 2048 * 2352, 0);
    for (size_t s = 0; s < iso.size() / 2048; s++) {
        uint8_t* o = r.data() + s * 2352;
        o[0] = 0;
        std::memset(o + 1, 0xFF, 10);
        o[11] = 0;
        o[15] = (uint8_t)modo;
        std::memcpy(o + (modo == 2 ? 24 : 16), iso.data() + s * 2048, 2048);
    }
    return r;
}

inline std::vector<uint8_t> sfo(const std::string& id, const std::string& titulo) {
    const std::string chaves = std::string("DISC_ID\0TITLE\0", 14);
    std::vector<uint8_t> d(20 + 32 + 16 + 64, 0);
    texto(d, 0, std::string("\0PSF", 4));
    p32(d, 4, 0x101);
    p32(d, 8, 20 + 32);
    p32(d, 12, 20 + 32 + 16);
    p32(d, 16, 2);
    // entrada 0: DISC_ID
    p16(d, 20, 0); p16(d, 22, 0x0204); p32(d, 24, (uint32_t)id.size() + 1); p32(d, 28, 16); p32(d, 32, 0);
    // entrada 1: TITLE
    p16(d, 36, 8); p16(d, 38, 0x0204); p32(d, 40, (uint32_t)titulo.size() + 1); p32(d, 44, 64); p32(d, 48, 16);
    texto(d, 52, chaves);
    texto(d, 68, id);
    texto(d, 84, titulo);
    return d;
}
