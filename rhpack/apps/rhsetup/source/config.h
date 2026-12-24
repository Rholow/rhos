// RH Setup — nomes e caminhos no microSD.
#pragma once

#define RHS_NOME "RH Setup"
#ifndef APP_VERSION
#define APP_VERSION "0.2.0"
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

// Tela 2: Horizon OC (2.6.2: um só config.ini; o perfil global é a seção A111111111111111)
#define RHS_HOC_INI      "/config/horizon-oc/config.ini"
#define RHS_HOC_PERFIS   "/config/horizon-oc/rhpack"      // seguro-oled.ini, desempenho-lite.ini...
#define RHS_HOC_SECAO    "A111111111111111"

// Tela 3: app fixo
#define RHS_OVERRIDE     "/atmosphere/config/override_config.ini"
#define RHS_ALBUM_ID     0x010000000000100DULL

#define RHS_MAX_TEMAS    256
#define RHS_MAX_APPS     512
