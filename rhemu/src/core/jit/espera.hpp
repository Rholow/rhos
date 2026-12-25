// RH-Emu — laços de espera (D-245 a D-247): o bloco, ou o laço de 2 ou 3 blocos, que volta para o próprio começo, só lê
// memória e chips e só escreve em registradores que ele mesmo não lê de volta. A volta seguinte faz exatamente a mesma coisa
// enquanto nada mudar a memória e os chips, e dentro de uma fatia do executor nada muda: o resto da fatia são voltas iguais.
//
// O salto é exato: anda um número inteiro de voltas, sem passar do fim da fatia, e o que sobra roda de verdade. Registradores,
// PC e ciclos saem iguais aos de quem rodou todas as voltas; o jogo só fica mais leve, e a imagem e o som não mudam.
//
// Leitura de chip: só vale a que o console declara em Mapa::fixas (sem efeito e com o mesmo valor até o próximo evento, ou por
// quantos ciclos Mapa::vale disser). Qualquer outra leitura de chip no laço cancela o salto daquela volta.
#pragma once
#include <cstdint>

#include "ir.hpp"

namespace rhemu::jit {

struct Mapa;
struct Contexto;
class Tradutor;

constexpr uint32_t kMaxBlocosLaco = 3, kMaxInstrucoesLaco = 48;

// Tradutor::traduzir e, com Mapa::espera, a procura do laço que começa em `pc`: se achar, o bloco sai com o laço inteiro
// (os blocos dele juntados) e as marcas EsperaIni e aux = 1. O executor e a descoberta (Pré-converter) usam esta.
bool traduzir_bloco(Tradutor& t, uint32_t pc, const Mapa& m, Bloco& b);

inline bool eh_laco(const Bloco& b) { return !b.insts.empty() && b.insts[0].op == Op::EsperaIni; }

// Contexto::pular: chamada na volta de um laço com `espera_viva` diferente de 0.
void pular_espera(Contexto* ctx);

}  // namespace rhemu::jit
