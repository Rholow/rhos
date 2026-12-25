// RH Launcher — switch/MeusApps/: uma cópia de cada .nro do RH Pack, com o nome do app (D3-32).
//
// Os originais ficam onde estão (o Atmosphère, os apps e o RH Updater dependem desses caminhos).
// A cópia é trocada pelo RH Updater logo depois de instalar o original (meusapps_trocar) e conferida
// toda vez que o RH Launcher abre (meusapps_iniciar, numa thread, depois que a lista já aparece).
// Só as cópias desta lista são criadas ou trocadas; nada mais da pasta é apagado nem mudado.
#pragma once
#include <stdbool.h>

#define RHL_MEUSAPPS        "/switch/MeusApps"
#define RHL_MEUSAPPS_PASTA  "MeusApps"                         // nunca listada pelo RH Launcher
#define RHL_MEUSAPPS_ESTADO "/switch/rh-launcher/meusapps.ini" // tamanho e data da última conferência
#define RHL_MEUSAPPS_LEIA   "LEIA-ME.txt"

// Lista única (o rhpack/build.py lê daqui): original (a partir da raiz do microSD) -> nome da cópia.
// Todo .nro que os zips levam tem de estar aqui; o build para se faltar um.
#define RHL_MEUSAPPS_LISTA { \
    { "/hbmenu.nro",                              "RH-Launcher.nro" }, \
    { "/switch/rhemu/rhemu.nro",                  "RH-Emu.nro" }, \
    { "/switch/rh-transfer/rh-transfer.nro",      "RH-Transfer.nro" }, \
    { "/switch/rhsetup/rhsetup.nro",              "RH-Setup.nro" }, \
    { "/switch/opennow/opennow.nro",              "GeForce-NOW.nro" }, \
    { "/switch/green-nx/green-nx.nro",            "Xbox-Cloud-Gaming.nro" }, \
    { "/switch/moonlight/moonlight.nro",          "Moonlight.nro" }, \
    { "/switch/DBI/DBI.nro",                      "DBI.nro" }, \
    { "/switch/JKSV/JKSV.nro",                    "JKSV.nro" }, \
    { "/switch/appstore/appstore.nro",            "Homebrew-App-Store.nro" }, \
    { "/switch/NXThemesInstaller.nro",            "NXThemes-Installer.nro" }, \
    { "/switch/SimpleModDownloader/SimpleModDownloader.nro", "SimpleModDownloader.nro" }, \
    { "/switch/SimpleModManager.nro",             "SimpleModManager.nro" }, \
    { "/switch/PortNX/PortNX.nro",                "PortNX.nro" }, \
    { "/switch/SysDVR-conf.nro",                  "SysDVR-Config.nro" }, \
    { "/switch/Ultrahand-Reload/Ultrahand-Reload.nro", "Ultrahand-Reload.nro" }, \
    { "/switch/daybreak.nro",                     "Daybreak.nro" }, \
    { "/switch/haze.nro",                         "Haze.nro" }, \
    { "/switch/reboot_to_payload.nro",            "Reboot-to-Payload.nro" }, \
}

// Texto do LEIA-ME.txt da pasta (o build.py grava o mesmo; o RH Launcher só grava se faltar).
// Depois destas linhas vem uma linha por cópia: "<cópia>  <-  <original>".
#define RHL_MEUSAPPS_TEXTO { \
    "RH Pack - pasta switch/MeusApps", \
    "===============================", \
    "", \
    "Uma cópia de cada .nro do RH Pack, num lugar só, com o nome do app.", \
    "Os originais continuam onde sempre estiveram (lista abaixo): o Atmosphère, os apps e o", \
    "RH Updater usam esses caminhos. Abra os apps pelo RH Launcher, como sempre; as cópias são", \
    "para achar e guardar os .nro (pelo RH Transfer ou pelo DBI).", \
    "", \
    "As cópias ficam sempre iguais aos originais: o RH Updater troca a cópia quando atualiza um app,", \
    "e o RH Launcher confere todas quando abre (atualizações pela Homebrew App Store, pelo RH Transfer", \
    "ou à mão) e troca a que estiver diferente ou faltando. O que trocou fica no", \
    "switch/rh-launcher/log.txt. Apagou a pasta ou uma cópia? Ela volta na próxima abertura do", \
    "RH Launcher. Outros arquivos que você puser aqui nunca são apagados nem mudados.", \
    "", \
    "Cópia  <-  original", \
}

// Começa a conferência numa thread (chamar depois que a lista já foi desenhada).
void meusapps_iniciar(void);
// Para a conferência (a cópia pela metade é apagada; a antiga fica) e espera a thread.
void meusapps_fechar(void);
// O RH Updater acabou de gravar este arquivo (caminho a partir da raiz, com ou sem "/" no começo):
// se for um original da lista, troca a cópia agora. true = era da lista.
bool meusapps_trocar(const char *rel);
// Confere todas as cópias agora (a thread usa esta; os testes do PC também). Devolve quantas trocou.
int meusapps_conferir(void);
