// RH-Emu — os consoles que a biblioteca conhece (S4, item 6): nome, sigla, pasta no microSD, extensões de
// arquivo, CPU e o que já roda. A biblioteca, o leitor, as pastas criadas no microSD e as mensagens usam esta
// tabela só.
//
// Pastas no microSD (raiz sdmc:/switch/rhemu/): jogos/<pasta>/, saves/<pasta>/, estados/<pasta>/. Discos
// (PS1, PS2, PSP, Saturn, Dreamcast) ficam também soltos em jogos/: o sistema vem do conteúdo do disco.
#pragma once
#include <string>
#include <vector>

namespace rhemu {

struct Sistema {
    const char* id;          // "gb"
    const char* nome;        // "Game Boy"
    const char* sigla;       // "GB"
    const char* pasta;       // "gb"
    const char* extensoes;   // ".gb" (separadas por espaço; ".bin" só vale na pasta do sistema)
    const char* cpu;         // "sm83"
    bool disco;              // imagem de disco (o sistema vem do conteúdo)
    bool tradutor;           // a CPU já tem tradutor de entrada no RH-Emu
    bool nucleo;             // já tem núcleo jogável (vídeo, som e controle)
    const char* fase;        // o que falta, para a biblioteca ("núcleo na S4b")
    const char* aviso = "";  // o que o dono precisa saber, no LEIA-ME do RH Pack (consoles.json)
};

const std::vector<Sistema>& sistemas();
const Sistema* sistema_por_id(const std::string& id);
// Sistema do arquivo: pela pasta (jogos/<pasta>/) quando a extensão é desse sistema ou .bin, senão pela
// extensão. "disco" = imagem de disco (o leitor vê o sistema pelo conteúdo); vazio = não é jogo.
std::string sistema_do_caminho(const std::string& caminho);
// "jogos/snes/ (.sfc .smc), jogos/nes/ (.nes), …" para as mensagens.
std::string pastas_e_extensoes(bool so_com_nucleo);
// Extensões que o RH-Emu abre de verdade: as da tabela menos as que o leitor ainda não lê (P-16) e o .exe
// solto do PS1 (programa de teste, não jogo).
std::vector<std::string> extensoes_que_abrem(const Sistema& s);
// O rhemu/consoles.json que o RH Pack lê (C9-14 do rhpack): gerado daqui pela ferramenta rhemu-consoles.
std::string consoles_json();

}  // namespace rhemu
