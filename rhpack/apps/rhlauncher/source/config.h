// RH Launcher — nomes e caminhos no microSD.
#pragma once

#define RHL_NOME "RH Launcher"
#ifndef APP_VERSION
#define APP_VERSION "0.3.5"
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

// RH Updater (prompt 5)
#define RHL_UPDATER_INI "/switch/rh-launcher/updater.ini"        // componentes e repositórios
#define RHL_FONTE_RH    "/switch/rh-launcher/fonte-rh.ini"       // repositório das partes do RH Pack
#define RHL_VERSOES     "/switch/rh-launcher/versoes.ini"        // versões instaladas
#define RHL_TMP         "/switch/rh-launcher/tmp"                // downloads (apagada no fim)
#define RHL_PENDENTES   "/switch/rh-launcher/pendentes.ini"      // arquivos em uso a trocar
#define RHL_SYSNAND     "/switch/rh-launcher/sysnand_fw.txt"     // gravado pelo RH Boot
#define RHL_FW_PASTA    "/switch/rh-launcher/firmware"           // firmware copiado pelo RH Boot
#define RHL_FW_INI      "/switch/rh-launcher/firmware.ini"
#define RHL_FW_PEDIDO   "/switch/rh-launcher/pedido-firmware.ini" // sinal para o RH Boot copiar
#define RHL_PAYLOAD     "/payload.bin"                           // RH Boot (o modchip carrega este)
#define RHL_REBOOT_PAYLOAD "/atmosphere/reboot_payload.bin"
#define RHL_BATERIA_MIN 30      // abaixo disso, sem carregador, pede o carregador
#define RHL_FOLGA_MB    64      // espaço livre além do que o download precisa

// RH Setup (prompt 6): aberto sozinho na primeira vez (E6-4 em docs/decisoes-v0.1.md).
#define RHL_RHSETUP_NRO     "/switch/rhsetup/rhsetup.nro"
#define RHL_RHSETUP_ESTADO  "/switch/rhsetup/estado.ini"     // concluido=1: não abre mais sozinho
#define RHL_RHSETUP_ABRINDO "/switch/rhsetup/abrindo"        // apagado pelo RH Setup ao sair

// Ajustes → Nuvem do RH-Emu (Prompt U, D43-5): abre o próprio RH-Emu na tela da nuvem (o QR do Google), que volta para
// o RH Launcher. Um login só, o do RH-Emu.
#define RHL_RHEMU_NRO       "/switch/rhemu/rhemu.nro"
#define RHL_RHEMU_NUVEM     "--nuvem --voltar rhlauncher"
// Ajustes → Conquistas do RH-Emu (Prompt R, D44-2): o mesmo para o RetroAchievements, a página de entrar do RH-Emu.
#define RHL_RHEMU_CONQUISTAS "--conquistas --voltar rhlauncher"

// O próprio launcher, na raiz do microSD, nunca entra na lista.
#define RHL_PROPRIO     "hbmenu.nro"

// Apps fixos no topo, nesta ordem (nome do arquivo .nro, sem diferenciar maiúsculas).
#define RHL_FIXO_0_ARQ  "NXThemesInstaller.nro"
#define RHL_FIXO_0_NOME "NXThemes Installer"
#define RHL_FIXO_1_ARQ  "rh-transfer.nro"
#define RHL_FIXO_1_NOME "RH Transfer"
#define RHL_N_FIXOS     2

// Nomes mostrados no lugar do nome do NACP (nome do arquivo .nro, sem diferenciar maiúsculas).
// Os três de streaming vêm em sdmc:/switch/<nome>/<nome>.nro e estão no pesados.txt padrão.
// Os dois de mods (D3-82) ficam em switch/SimpleModDownloader/ e switch/ (caminhos dos projetos).
#define RHL_NOMES_ARQ  { "opennow.nro", "green-nx.nro", "moonlight.nro", "SimpleModDownloader.nro", "SimpleModManager.nro" }
#define RHL_NOMES_NOME { "GeForce NOW", "Xbox Cloud Gaming", "Moonlight (streaming do PC)", "Baixar mods e traduções", \
                         "Gerenciar mods" }
#define RHL_N_NOMES    5

// pesados.txt padrão (o aviso "abra pelo app fixo" quando abertos pelo Álbum).
#define RHL_PESADOS_PADRAO { "OlympusPort.nro", "rhemu.nro", "opennow.nro", "green-nx.nro", "moonlight.nro" }
#define RHL_N_PESADOS_PADRAO 5

#define RHL_MAX_APPS      512
#define RHL_MAX_FAVORITOS 128
#define RHL_MAX_RECENTES  10
#define RHL_MAX_PESADOS   64
