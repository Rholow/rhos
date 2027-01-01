// RH-Emu — leitor de jogos (S3b, D-66): acha o formato, o sistema e o ponto de entrada de cada jogo.
//
//   * Cartuchos: vetores de início (NES, SNES), desvio inicial (GBA), vetores do 68000 (Mega Drive).
//   * Discos: o executável indicado no disco (PS1: BOOT do SYSTEM.CNF ou PSX.EXE; PS2: BOOT2 do
//     SYSTEM.CNF, mais os módulos .IRX do IOP, soltos ou dentro de um IOPRP*.IMG; PSP: BOOT.BIN/EBOOT.BIN
//     e o PARAM.SFO; Saturn: o "1st read" do cabeçalho; Dreamcast: o arquivo de boot do IP.BIN).
//
// Só lê. A descoberta estática (jit/descoberta) começa nestes endereços; só os sistemas com tradutor de
// entrada pronto (hoje o NES) são pré-convertidos, os outros ficam prontos para as fases seguintes.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::leitor {

struct Entrada {
    std::string nome;      // "reset", "nmi", "irq", "início", "1st read"...
    uint32_t endereco = 0;
};

struct Executavel {
    std::string caminho;   // no disco ("SLUS_203.12", "IOP/SIO2MAN.IRX", "IOPRP300.IMG:CDVDMAN")
    std::string tipo;      // "PS-X EXE", "ELF", "IRX", "binário"
    std::string nome;      // IRX: nome do módulo
    uint32_t entrada = 0, carga = 0, tamanho = 0, gp = 0;
    bool principal = false;
    std::string aviso;     // "criptografado"...
};

struct InfoJogo {
    std::string sistema;   // nes, snes, gb, gbc, gba, sms, gg, md, ps1, ps2, psp, saturn, dc, n64, nds, 3ds (sistemas.hpp)
    std::string formato;   // "iNES", "SNES LoROM", "ISO (2048 bytes por setor)"...
    std::string cpu;       // 2a03, 65816, arm7tdmi, 68000, r3000, ee, allegrex, sh2, sh4
    std::string titulo, serial, regiao;
    std::vector<Entrada> entradas;
    std::vector<Executavel> executaveis;
    std::vector<std::string> avisos;
    bool tem_tradutor = false;  // há tradutor de entrada desta CPU hoje (tabela de sistemas, S4)
};

// Lê o jogo do arquivo (cartucho inteiro na memória; disco por setores). false = erro.
bool ler_jogo(const std::string& caminho, InfoJogo& info, std::string& erro);
// Cartucho já na memória. `ext` = extensão com ponto (".nes", ".sfc"...).
bool ler_cartucho(const std::string& ext, const std::vector<uint8_t>& rom, InfoJogo& info, std::string& erro);
class Disco;
// Só o console de uma imagem de disco, sem ler os executáveis ("" = não deu para saber). Rápido: é para a lista.
std::string sistema_do_disco(const std::string& caminho);
// Só o código do jogo ("SLUS-20312", "ULUS10041", "ADME"...; "" = não tem), sem ler os executáveis: para a lista de otimizações por jogo.
std::string codigo_do_jogo(const std::string& caminho, const std::string& sistema);
// Disco já aberto (testes e ler_jogo).
bool ler_disco(Disco& d, InfoJogo& info, std::string& erro);

// Sistema pela extensão ("" = não é jogo; "disco" = imagem de disco, o sistema vem do conteúdo).
std::string sistema_pela_extensao(const std::string& caminho);
// Texto para o log e para a biblioteca.
std::string descrever(const InfoJogo& info);
// O que fica para cada sistema sem tradutor ("PS1: tradutor MIPS R3000 na S4").
std::string fase_do_tradutor(const std::string& sistema);

}  // namespace rhemu::leitor
