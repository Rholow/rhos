// RH Setup — nomes e caminhos no microSD.
#pragma once

#define RHS_NOME "RH Setup"
#ifndef APP_VERSION
#define APP_VERSION "0.4.1"
#endif

// Raiz do microSD: "sdmc:" no console; no teste do PC vem de $RHS_SD (uma pasta qualquer).
const char *rhs_sd(void);

// Relativos à raiz do microSD (rhs_sd() + caminho).
#define RHS_PASTA        "/switch/rhsetup"
#define RHS_NRO          "/switch/rhsetup/rhsetup.nro"
#define RHS_ESTADO       "/switch/rhsetup/estado.ini"     // tela, escolhas e concluido=
#define RHS_ABRINDO      "/switch/rhsetup/abrindo"        // criado pelo RH Launcher, apagado aqui
#define RHS_LOG          "/switch/rhsetup/log.txt"
#define RHS_LOG_ANTIGO   "/switch/rhsetup/log.1.txt"
#define RHS_LOG_MAX      (32 * 1024)

// Tela 1: temas
#define RHS_TEMAS        "/themes"
#define RHS_NXTHEMES_ARQ "NXThemesInstaller.nro"

// Tela 1, primeira opção (D3-84): os 5 temas do pack de uma vez, pelo argumento installtheme= do NXThemes
// Installer original (vários caminhos separados por vírgula, D3-83). Mesmos nomes do packages.json (lista "temas";
// o tools/conferir.py confere). RHS_TODOS_DEST: onde o NXThemes 3.0.2 grava cada tela (ThemeTargetList6 em
// SwitchThemesCommon/Common.cpp: qlaunch 0100000000001000 e o seletor de jogador 0100000000001007); o RH Setup
// compara tamanho, data e CRC-32 desses arquivos antes e depois para contar quantos entraram.
#define RHS_TODOS_NOME   "Instalar todos os temas (TOTK Pattern)"
#define RHS_TODOS_N      5
#define RHS_TODOS_ARQ    { "totk-home.nxtheme", "totk-all-apps.nxtheme", "totk-lockscreen.nxtheme", \
                           "totk-player-select.nxtheme", "totk-settings.nxtheme" }
#define RHS_TODOS_TELA   { "Home", "Todos os apps", "Tela de bloqueio", "Seleção de jogador", "Configurações" }
#define RHS_TODOS_DEST   { "/atmosphere/contents/0100000000001000/romfs/lyt/ResidentMenu.szs", \
                           "/atmosphere/contents/0100000000001000/romfs/lyt/Flaunch.szs", \
                           "/atmosphere/contents/0100000000001000/romfs/lyt/Entrance.szs", \
                           "/atmosphere/contents/0100000000001007/romfs/lyt/Psl.szs", \
                           "/atmosphere/contents/0100000000001000/romfs/lyt/Set.szs" }

// Tela 2: Horizon OC (2.6.2: um só config.ini; o perfil global é a seção A111111111111111)
#define RHS_HOC_INI      "/config/horizon-oc/config.ini"
#define RHS_HOC_PERFIS   "/config/horizon-oc/rhpack"      // seguro-oled.ini, desempenho-lite.ini...
#define RHS_HOC_SECAO    "A111111111111111"

// Tela 4: nuvem dos saves (Prompt U, D43-1). O login é um só, o do RH-Emu (o QR do Google): o RH Setup abre o RH-Emu
// com "--nuvem --voltar rhsetup", e o RH-Emu volta com RHS_ARG_VOLTOU. Do conta.txt só se olha se existe.
#define RHS_RHEMU_NRO    "/switch/rhemu/rhemu.nro"
#define RHS_RHEMU_CONTA  "/switch/rhemu/nuvem/conta.txt"
#define RHS_ARG_NUVEM    "--nuvem"              // de um RH Launcher antigo (0.3.3 ou antes, D43-4)
#define RHS_ARG_VOLTOU   "--voltou-da-nuvem"
#define RHS_RHEMU_ARGS_NUVEM     "--nuvem --voltar rhsetup"
#define RHS_RHEMU_ARGS_NUVEM_RHL "--nuvem --voltar rhlauncher"   // o atalho --nuvem de um RH Launcher antigo

// Tela 5: as conquistas (Prompt R, D44-1). A conta do RetroAchievements também é uma só, a do RH-Emu: o RH Setup abre o
// RH-Emu com "--conquistas --voltar rhsetup", e ele volta com RHS_ARG_VOLTOU_RA. Do conta.txt só se olha se existe.
#define RHS_RHEMU_RA_CONTA "/switch/rhemu/conquistas/conta.txt"
#define RHS_ARG_VOLTOU_RA  "--voltou-das-conquistas"
#define RHS_RHEMU_ARGS_RA  "--conquistas --voltar rhsetup"

// Tela 3: app fixo
#define RHS_OVERRIDE     "/atmosphere/config/override_config.ini"
#define RHS_ALBUM_ID     0x010000000000100DULL

#define RHS_MAX_TEMAS    256
#define RHS_MAX_APPS     512
