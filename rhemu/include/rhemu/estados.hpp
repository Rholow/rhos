// RH-Emu — saves do cartucho e estados (save states), nos mesmos nomes do rhos-emu
// (recursos.md #20 e #21):
//   saves/<sistema>/<jogo>.srm
//   estados/<sistema>/<jogo>.state      (slot 1)
//   estados/<sistema>/<jogo>.N.state    (slots 2 a 4)
//   estados/<sistema>/<jogo>.auto.state ("Continuar de onde parei")
// Gravação sempre atômica (temporário + troca + sync). O estado ganha um cabeçalho com o nome do
// núcleo e o xxh3 dos dados; um estado sem cabeçalho (os do RhOS antigo) é lido como está.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu {

constexpr int SlotAuto = 0;  // slots 1..4 e o automático

struct LocalJogo {
  std::string raiz = ".";   // pasta base (sdmc:/switch/rhemu no Switch; a pasta do app no PC)
  std::string sistema;      // ex.: "ps2"
  std::string jogo;         // nome do arquivo do jogo sem extensão
};

std::string caminho_save(const LocalJogo& l);
std::string caminho_estado(const LocalJogo& l, int slot);

// Empacota/desempacota o estado com o cabeçalho do RH-Emu.
// S7: `anexo` vai depois dos dados, com o seu próprio xxh3 (o andamento das conquistas); vazio = nenhum.
std::vector<uint8_t> empacotar_estado(const std::string& nucleo, std::span<const uint8_t> dados, std::span<const uint8_t> anexo = {});
// Devolve false se o cabeçalho existe e o xxh3 não confere (arquivo corrompido).
bool desempacotar_estado(std::span<const uint8_t> arquivo, std::vector<uint8_t>& dados,
                         std::string& nucleo, std::string& erro, std::vector<uint8_t>* anexo = nullptr);

// D-233: o arquivo tem o cabeçalho RHES e o xxh3 confere (o .tmp que ficou de uma troca interrompida só vale assim).
bool estado_inteiro(std::span<const uint8_t> arquivo);

bool salvar_estado(Core& c, const LocalJogo& l, int slot, std::string& erro, std::span<const uint8_t> anexo = {});
bool carregar_estado(Core& c, const LocalJogo& l, int slot, std::string& erro, std::vector<uint8_t>* anexo = nullptr);
bool salvar_estado_arquivo(Core& c, const std::string& caminho, std::string& erro, std::span<const uint8_t> anexo = {});
bool carregar_estado_arquivo(Core& c, const std::string& caminho, std::string& erro, std::vector<uint8_t>* anexo = nullptr);

// Save do cartucho: grava só se mudou desde a última gravação (o rhos-emu gravava a cada 30 s e
// ao sair; quem chama decide quando).
class SaveCartucho {
 public:
  bool carregar(Core& c, const LocalJogo& l, std::string& erro);
  bool gravar_se_mudou(Core& c, const LocalJogo& l, std::string& erro);

 private:
  uint64_t hash_gravado_ = 0;
};

}  // namespace rhemu
