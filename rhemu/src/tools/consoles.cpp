// RH-Emu — rhemu-consoles: escreve o rhemu/consoles.json, que o RH Pack lê (pastas de jogos, LEIA-ME, conferência),
// a partir da tabela de src/core/sistemas.cpp.
//   rhemu-consoles <saida.json>              grava
//   rhemu-consoles --conferir <consoles.json>  falha (1) se o arquivo do git não bate com a tabela
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "../core/sistemas.hpp"

int main(int argc, char** argv) {
    const std::string j = rhemu::consoles_json();
    if (argc == 3 && std::strcmp(argv[1], "--conferir") == 0) {
        std::ifstream f(argv[2], std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        if (f && s.str() == j) {
            std::printf("consoles.json bate com src/core/sistemas.cpp\n");
            return 0;
        }
        std::printf("FALHOU: %s não bate com src/core/sistemas.cpp. Gere de novo:\n"
                    "  rhemu/build/rhemu-consoles rhemu/consoles.json\nEsperado:\n%s",
                    argv[2], j.c_str());
        return 1;
    }
    if (argc != 2) {
        std::fprintf(stderr, "uso: rhemu-consoles <saida.json> | --conferir <consoles.json>\n");
        return 2;
    }
    std::ofstream f(argv[1], std::ios::binary);
    f << j;
    return f ? 0 : 1;
}
