// RH Launcher — nomes e caminhos no microSD.
#pragma once

#define RHL_NOME "RH Launcher"
#ifndef APP_VERSION
#define APP_VERSION "0.1.0"
#endif

// Raiz do microSD: "sdmc:" no console; no teste do PC vem de $RHL_SD (uma pasta qualquer).
const char *rhl_sd(void);

// Relativos à raiz do microSD (rhl_sd() + caminho).
#define RHL_SWITCH      "/switch"
#define RHL_PASTA       "/switch/rh-launcher"
#define RHL_INI         "/switch/rh-launcher/rhlauncher.ini"
#define RHL_PESADOS     "/switch/rh-launcher/pesados.txt"
#define RHL_LOG         "/switch/rh-launcher/log.txt"
#define RHL_LOG_ANTIGO  "/switch/rh-launcher/log.1.txt"
#define RHL_LOG_MAX     (32 * 1024)

// O próprio launcher, na raiz do microSD, nunca entra na lista.
#define RHL_PROPRIO     "hbmenu.nro"

// Apps fixos no topo, nesta ordem (nome do arquivo .nro, sem diferenciar maiúsculas).
#define RHL_FIXO_0_ARQ  "NXThemesInstaller.nro"
#define RHL_FIXO_0_NOME "NXThemes Installer"
#define RHL_FIXO_1_ARQ  "rh-transfer.nro"
#define RHL_FIXO_1_NOME "RH Transfer"
#define RHL_N_FIXOS     2

#define RHL_MAX_APPS      512
#define RHL_MAX_FAVORITOS 128
#define RHL_MAX_RECENTES  10
#define RHL_MAX_PESADOS   64
