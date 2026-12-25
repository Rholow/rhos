// RH-Emu — v0.4, Prompt 1 (D-239): sem o arquivo de tests/externos (tests/baixar-externos.sh não rodou ou não alcançou a
// página), o teste sai com 77, que o ctest conta como pulado, em vez de falhar ou travar numa exceção do std::filesystem.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

inline bool tem_externo(const std::string& caminho) {
    std::error_code ec;
    return std::filesystem::exists(caminho, ec);
}
inline void pular_sem_externo(const std::string& caminho) {
    if (tem_externo(caminho)) return;
    std::printf("pulado: falta %s (rode tests/baixar-externos.sh)\n", caminho.c_str());
    std::fflush(stdout);
    std::exit(77);
}
