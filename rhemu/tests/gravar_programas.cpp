// RH-Emu — grava os programas do "Teste de velocidade" (os nossos, de tests/dados) numa pasta, os mesmos que o app monta
// no console (v0.4, Prompt 1, D-237). O tools/medir-desempenho.sh mede estes arquivos para a estimativa.
// Uso: rhemu-programas <pasta>
#include <cstdio>

#include "../src/app/velocidade.hpp"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "uso: rhemu-programas <pasta>\n");
    return 2;
  }
  for (const auto& p : rhemu::app::programas_de_teste(argv[1]))
    std::printf("%s\t%s\t%s\t%s\n", p.console.c_str(), p.nome.c_str(), p.video3d.empty() ? "-" : p.video3d.c_str(), p.arquivo.c_str());
  return 0;
}
