/*
 * RH Boot: cores e logo da tela inicial. Tudo o que é visual e da marca fica aqui.
 * Cores em 0xRRGGBB.
 */

#ifndef _RHBOOT_TEMA_H_
#define _RHBOOT_TEMA_H_

// Fundo e superfícies.
#define RH_COR_FUNDO          0x16161A  // fundo da tela
#define RH_COR_CARTAO         0x24242B  // cartão sem seleção
#define RH_COR_CARTAO_SEL     0x2E3440  // cartão selecionado
#define RH_COR_CARTAO_TOQUE   0x3A4150  // cartão enquanto é tocado
#define RH_COR_BORDA          0x3A3A44  // borda do cartão sem seleção
#define RH_COR_LINHA          0x3A3A44  // linhas que separam topo e rodapé

// Destaque (cartão selecionado, ícones, logo, caixa marcada).
#define RH_COR_DESTAQUE       0x00C2D6

// Texto.
#define RH_COR_TEXTO          0xFFFFFF  // títulos
#define RH_COR_TEXTO_2        0xA8A8B3  // linhas de apoio, rodapé
#define RH_COR_TEXTO_ESCURO   0x16161A  // texto sobre o destaque (logo, letras dos botões)

// Botões pequenos ("Avançado").
#define RH_COR_BOTAO          0x24242B
#define RH_COR_BOTAO_TOQUE    0x3A4150

// Janela "Criar emuNAND": barra de progresso e avisos.
#define RH_COR_BARRA_FUNDO    0x3A3A44  // trilho da barra
#define RH_COR_BARRA          0x00C2D6  // copiando
#define RH_COR_BARRA_VERIFICA 0x5BD66A  // conferindo a cópia do backup
#define RH_COR_ATENCAO        0xFFC83C  // "não desligue", falta espaço
#define RH_COR_ERRO           0xFF5A50  // erros

// Logo: um quadrado arredondado na cor de destaque com o texto abaixo.
#define RH_LOGO_TEXTO         "RH"
#define RH_LOGO_TAMANHO       44        // lado do quadrado, em pixels
#define RH_LOGO_RAIO          10
#define RH_NOME               "RH Boot"

// Ícones dos cartões (fonte hekate_symbol_120 do próprio hekate).
#define RH_ICONE_NAND         "\xC3"    // armazenamento
#define RH_ICONE_EMUNAND      "\xC2"    // átomo (Atmosphère)

#endif
