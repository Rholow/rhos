// RH-Emu — utilidades do rhemu-core: arquivos (gravação atômica) e hash dos quadros.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu {

bool ler_arquivo(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro);

// Grava em "<caminho>.tmp", força ao disco e troca pelo nome final (o arquivo antigo só some
// quando o novo está inteiro). No Switch, que não troca por cima, o antigo vira "<caminho>.old"
// por um instante; ler_arquivo_atomico usa o ".old" se o final sumiu no meio da troca.
bool gravar_atomico(const std::string& caminho, std::span<const uint8_t> dados, std::string& erro);
bool ler_arquivo_atomico(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro);

bool criar_pastas(const std::string& caminho);
bool existe(const std::string& caminho);
std::string nome_sem_extensao(const std::string& caminho);  // "x/y/God of War.iso" -> "God of War"
std::string juntar(const std::string& a, const std::string& b);

uint64_t xxh3(const void* dados, size_t n);
std::string hex64(uint64_t v);

// Hash dos quadros: xxh3 de cada quadro (só os pixels visíveis, linha a linha, mais largura,
// altura e formato) e um hash acumulado de todos os quadros, na ordem.
class HashQuadros {
 public:
  // Devolve o hash deste quadro (um quadro repetido tem o hash do anterior).
  uint64_t somar(const Quadro& q);
  uint64_t ultimo() const { return ultimo_; }
  uint64_t acumulado() const { return acumulado_; }
  uint64_t quadros() const { return n_; }

 private:
  uint64_t ultimo_ = 0;
  uint64_t acumulado_ = 0;
  uint64_t n_ = 0;
};

}  // namespace rhemu
