// RH-Emu — GTE (COP2 do PS1), escrito a partir da documentação pública (psx-spx), S4. O estado mora em
// Contexto::extra para o modo de comparação conferir também o GTE.
#pragma once
#include <cstdint>

namespace rhemu::mips {

struct Gte {
    // dados
    int16_t v[3][3] = {};      // V0..V2: x, y, z
    uint8_t rgbc[4] = {};
    uint16_t otz = 0;
    int16_t ir[4] = {};        // IR0..IR3
    int16_t sxy[3][2] = {};    // fila SXY0..SXY2
    uint16_t sz[4] = {};       // fila SZ0..SZ3
    uint8_t rgb[3][4] = {};    // fila RGB0..RGB2
    uint32_t res1 = 0;
    int32_t mac[4] = {};
    uint32_t lzcs = 0, lzcr = 32;
    // controle
    int16_t rt[3][3] = {}, llm[3][3] = {}, lcm[3][3] = {};
    int32_t tr[3] = {}, bk[3] = {}, fc[3] = {};
    int32_t ofx = 0, ofy = 0;
    uint16_t h = 0;
    int16_t dqa = 0;
    int32_t dqb = 0;
    int16_t zsf3 = 0, zsf4 = 0;
    uint32_t flag = 0;
};

uint32_t gte_ler(const Gte& g, uint32_t reg);  // 0..31 dados (MFC2), 32..63 controle (CFC2)
void gte_esc(Gte& g, uint32_t reg, uint32_t v);
void gte_comando(Gte& g, uint32_t cmd);

}  // namespace rhemu::mips
