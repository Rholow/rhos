// RH-Emu — perfis por jogo do PS2 (S6, D-106). Três camadas, a de baixo vence:
//   padrão -> tabela daqui (pelo serial do disco) -> sdmc:/switch/rhemu/config/ps2/<SERIAL>.conf ("chave = valor").
// Chaves do arquivo: ciclos_ee (50 a 150: % dos ciclos do EE por quadro), prender_vu (0 | 1), vu_thread (0 | 1),
// clock_cpu, clock_gpu, clock_mem (MHz, só usados com overclock=1 no rhemu.ini; 0 = não mexe).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>

namespace rhemu::ps2 {

struct Perfil {
    uint32_t ciclos_ee = 100;
    bool prender_vu = true;   // o registrador da VU nunca passa do maior número, como no console
    bool vu_thread = true;    // VU1 e GS numa thread própria
    uint32_t clock_cpu = 1785, clock_gpu = 0, clock_mem = 0;
    std::string de = "padrão";
};

// Só entra aqui o que foi visto funcionando ou medido: hoje, os clocks do God of War (docs/diagnostico.md mostra que ele
// pede placa de vídeo e memória, além da CPU). Nenhum ajuste de precisão foi preciso até agora.
inline Perfil perfil_de_fabrica(const std::string& serial) {
    Perfil p;
    static const char* const pesados[] = {
        "SCUS-97399", "SCES-53133",   // God of War
        "SCUS-97481", "SCES-54206",   // God of War II
    };
    for (const char* s : pesados) if (serial == s) p.clock_gpu = 768, p.clock_mem = 1600, p.de = "tabela do RH-Emu";
    return p;
}
inline void aplicar_perfil(Perfil& p, const std::map<std::string, std::string>& m) {
    const auto n = [&](const char* k, uint32_t& v, uint32_t mn, uint32_t mx) {
        const auto i = m.find(k);
        if (i == m.end()) return;
        const unsigned long x = std::strtoul(i->second.c_str(), nullptr, 10);
        if (x == 0 && mn && std::string(k).rfind("clock", 0) == 0) v = 0;
        else v = x < mn ? mn : x > mx ? mx : (uint32_t)x;
    };
    const auto b = [&](const char* k, bool& v) { const auto i = m.find(k); if (i != m.end()) v = i->second != "0" && i->second != "nao" && i->second != "não"; };
    n("ciclos_ee", p.ciclos_ee, 50, 150);
    b("prender_vu", p.prender_vu), b("vu_thread", p.vu_thread);
    // Só clocks que o próprio Switch tem como padrão em algum modo ou que o Horizon OC e o sys-clk aceitam sem passar do limite do aparelho.
    n("clock_cpu", p.clock_cpu, 1020, 1785), n("clock_gpu", p.clock_gpu, 307, 921), n("clock_mem", p.clock_mem, 1331, 1600);
    if (!m.empty()) p.de = "arquivo do jogo";
}
}  // namespace rhemu::ps2
