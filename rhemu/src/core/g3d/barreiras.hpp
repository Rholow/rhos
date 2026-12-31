// RH-Emu — D-561: conserta as barreiras dos sombreadores compilados pelo UAM, antes de irem para a placa.
//
// Na placa do Switch quem compila diz a ordem: uma instrução de tempo variável (ler a memória) liga uma barreira, e a que vai
// escrever nos registradores dela espera essa barreira. A barreira só passa a valer um ciclo depois; por isso a leitura tem de
// parar pelo menos 2 ciclos quando a próxima já espera por ela. O UAM (o nv50_ir do Mesa) sabe disso dentro de um bloco, mas não
// no fim dele: quando faz a conta, a primeira instrução do bloco seguinte ainda não tem a espera marcada. Sai 1 ciclo, a próxima
// não espera nada e escreve em cima do endereço que a leitura ainda ia usar.
// No GS do PS2 (gs.comp) isso está na leitura da matriz do pontilhado: a seguinte grava `y & 1` na metade alta do endereço, e a
// placa vai ler 0x0_017b0000 em vez de 0x5_017b0000. Foi o erro que o dono viu, e ele derrubava a placa toda.
// Aqui a parada sobe para 2 onde falta. Custa um ciclo em um a dois lugares por sombreador.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rhemu::g3d {

// `dksh` é o arquivo inteiro do sombreador de cálculo. Devolve quantas instruções mudaram, ou -1 se não é um .dksh conhecido.
// Só lê e grava palavras de 8 bytes alinhadas: serve direto na memória de código da placa.
inline int consertar_barreiras(uint8_t* dksh, size_t tam) {
    const auto r32 = [&](size_t o) { uint32_t v; std::memcpy(&v, dksh + o, 4); return v; };
    if (tam < 24 || r32(0) != 0x48534B44) return -1;   // "DKSH"
    const size_t controle = r32(8), codigo = r32(12), prog = r32(16);
    if (r32(20) != 1 || prog + 64 > controle || controle + codigo > tam || r32(prog) != 5) return -1;   // um programa só, de cálculo
    size_t fim = codigo;
    if (r32(prog + 16)) fim = r32(prog + 12) < fim ? r32(prog + 12) : fim;   // depois do código vêm as constantes
    // Grupos de 32 bytes: uma palavra com três campos de 21 bits (parada 0-3, 4 = pode ir junto, barreira de escrita 5-7,
    // de leitura 8-10, espera 11-16) e as três instruções.
    int mudou = 0;
    const size_t n = fim / 32 * 3;
    const auto grupo = [&](size_t k) { uint64_t v; std::memcpy(&v, dksh + controle + k / 3 * 32, 8); return v; };
    for (size_t k = r32(prog + 4) / 32 * 3; k + 1 < n; k++) {
        uint64_t g = grupo(k);
        const unsigned d = (unsigned)(k % 3) * 21;
        const uint32_t c = (uint32_t)(g >> d) & 0x1FFFFF, w = (uint32_t)(grupo(k + 1) >> ((k + 1) % 3 * 21)) >> 11 & 63;
        const uint32_t esc = c >> 5 & 7, lei = c >> 8 & 7;
        if ((c & 15) >= 2 || !((esc < 6 && w >> esc & 1) || (lei < 6 && w >> lei & 1))) continue;
        g = (g & ~((uint64_t)0x1F << d)) | (uint64_t)2 << d;
        std::memcpy(dksh + controle + k / 3 * 32, &g, 8);
        mudou++;
    }
    return mudou;
}

}  // namespace rhemu::g3d
