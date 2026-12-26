// RH-Emu — PSP: executáveis ~PSP e dados salvos cifrados (D-375, D-376). Tudo só na memória; nada é gravado aberto.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace rhemu::psp {

bool e_psp(std::span<const uint8_t> d);              // começa com ~PSP (ou ~SCE e depois ~PSP)
std::string nome_psp(std::span<const uint8_t> d);    // nome do módulo que está no cabeçalho ~PSP
bool do_nucleo_psp(std::span<const uint8_t> d);      // módulo do modo de núcleo (só o firmware usa)
// Abre um ~PSP: descriptografa, descomprime e devolve o ELF. Vazio = falhou, com o motivo em erro.
std::vector<uint8_t> abrir_psp(std::span<const uint8_t> d, std::string& erro);

// Verdadeiro quando o ELF está inteiro (alguns discos trazem o BOOT.BIN zerado ou cortado).
bool elf_presta(std::span<const uint8_t> d, std::string& erro);

// Cifra dos dados salvos. modo: 1 sem chave do jogo, 3 com chave (firmware antigo), 5 com chave (SDK 2.07 em diante).
using Bloco16 = std::array<uint8_t, 16>;
Bloco16 resumo_save(int modo, std::span<const uint8_t> d, const uint8_t* chave);
// O arquivo no cartão tem 16 bytes a mais, na frente. semente faz o começo mudar a cada gravação.
std::vector<uint8_t> cifrar_save(int modo, std::span<const uint8_t> d, const uint8_t* chave, uint64_t semente, Bloco16& resumo);
// resumo: o que o PARAM.SFO guarda do arquivo; se não bater, devolve falso e deixa o conteúdo aberto em fora mesmo assim.
bool decifrar_save(int modo, std::span<const uint8_t> d, const uint8_t* chave, const uint8_t* resumo, std::vector<uint8_t>& fora);
// Preenche os 128 bytes de SAVEDATA_PARAMS, que começam em onde, com os resumos do próprio PARAM.SFO.
void assinar_sfo(std::vector<uint8_t>& sfo, size_t onde, int modo);

}  // namespace rhemu::psp
