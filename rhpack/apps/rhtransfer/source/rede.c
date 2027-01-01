// RH Transfer — rede.
#include <stdio.h>
#include <stdlib.h>
#include <switch.h>

#include "rede.h"
#include "registro.h"

static bool g_socket = false;
static bool g_nifm = false;

// Prompt T (D43-22): buffers de TCP bem maiores para receber (e mandar, no "Pegar do console"), do maior para o
// menor. Cada um só é tentado se sobrar memória para ele e para o resto do app; se o socketInitialize recusar,
// tenta o próximo, e no fim o padrão da libnx. O registro diz qual ficou.
typedef struct {
    const char *nome;
    SocketInitConfig cfg;
} Config;

#define KIB 1024u
#define MIB (1024u * 1024u)
#define CFG(tx, txmax, rx, rxmax, sb) { \
    .tcp_tx_buf_size = (tx), .tcp_rx_buf_size = (rx), .tcp_tx_buf_max_size = (txmax), .tcp_rx_buf_max_size = (rxmax), \
    .udp_tx_buf_size = 0x2400, .udp_rx_buf_size = 0xA500, .sb_efficiency = (sb), \
    .num_bsd_sessions = 3, .bsd_service_type = BsdServiceType_User }

static const Config g_configs[] = {
    { "grande (rx 1 MiB até 4 MiB, tx 1 MiB até 4 MiB, sb 12)", CFG(1 * MIB, 4 * MIB, 1 * MIB, 4 * MIB, 12) },
    { "média (rx 1 MiB até 4 MiB, tx 512 KiB até 2 MiB, sb 8)", CFG(512 * KIB, 2 * MIB, 1 * MIB, 4 * MIB, 8) },
    { "pequena (rx 512 KiB até 2 MiB, tx 256 KiB até 1 MiB, sb 8)", CFG(256 * KIB, 1 * MIB, 512 * KIB, 2 * MIB, 8) },
    { "a da v0.2.3 (rx 256 KiB até 1 MiB, tx 32 KiB até 256 KiB, sb 8)", CFG(0x8000, 0x40000, 0x40000, 0x100000, 8) },
};

// A memória de transferência que a libnx pede para a configuração (a mesma conta do bsd.c).
static size_t memoria_da(const SocketInitConfig *c)
{
    size_t soma = (size_t)(c->tcp_tx_buf_max_size ? c->tcp_tx_buf_max_size : c->tcp_tx_buf_size) +
                  (c->tcp_rx_buf_max_size ? c->tcp_rx_buf_max_size : c->tcp_rx_buf_size) +
                  c->udp_tx_buf_size + c->udp_rx_buf_size;
    soma = (soma + 0xFFF) & ~(size_t)0xFFF;
    return (size_t)c->sb_efficiency * soma;
}

// Sobra memória para `n` bytes e mais a folga do resto do app (tela, fonte, os 12 MiB dos blocos)?
#define FOLGA_APP (128u * MIB)
static bool cabe(size_t n)
{
    void *p = malloc(n + FOLGA_APP);
    if (!p)
        return false;
    free(p);
    return true;
}

bool rede_iniciar(void)
{
    Result rc = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    bool applet = appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication;
    for (size_t i = 0; i < sizeof g_configs / sizeof g_configs[0]; i++) {
        const Config *c = &g_configs[i];
        size_t mem = memoria_da(&c->cfg);
        if (applet && mem > 32u * MIB) {
            registro("rede: configuração %s pulada (modo applet, pouca memória)", c->nome);
            continue;
        }
        if (!cabe(mem)) {
            registro("rede: configuração %s pulada (não sobram %u MiB)", c->nome, (unsigned)(mem / MIB));
            continue;
        }
        rc = socketInitialize(&c->cfg);
        if (R_SUCCEEDED(rc)) {
            registro("rede: configuração %s (%u MiB de memória)", c->nome, (unsigned)(mem / MIB));
            break;
        }
        registro("rede: configuração %s recusada (rc 0x%X)", c->nome, rc);
    }
    if (R_FAILED(rc)) {
        // Tenta de novo com a configuração padrão da libnx.
        rc = socketInitializeDefault();
        if (R_FAILED(rc))
            registro_erro("socketInitializeDefault", rc);
        else
            registro("rede: configuração padrão da libnx");
    }
    g_socket = R_SUCCEEDED(rc);

    // Wi-Fi com prioridade para a rede sem fio (o "modo de desempenho" que o sistema deixa o app pedir).
    if (hosversionAtLeast(4, 0, 0)) {
        Result w = appletSetWirelessPriorityMode(AppletWirelessPriorityMode_OptimizedForWlan);
        if (R_FAILED(w))
            registro("rede: o sistema não aceitou o Wi-Fi com prioridade (rc 0x%X)", w);
        else
            registro("rede: Wi-Fi com prioridade (OptimizedForWlan)");
    }

    rc = nifmInitialize(NifmServiceType_User);
    if (R_FAILED(rc))
        registro_erro("nifmInitialize", rc);
    g_nifm = R_SUCCEEDED(rc);

    return g_socket && g_nifm;
}

void rede_fechar(void)
{
    if (hosversionAtLeast(4, 0, 0))
        appletSetWirelessPriorityMode(AppletWirelessPriorityMode_Default);
    if (g_nifm)
        nifmExit();
    if (g_socket)
        socketExit();
    g_nifm = g_socket = false;
}

bool rede_ip(char *saida, size_t tam)
{
    if (!g_nifm)
        return false;

    NifmInternetConnectionType tipo;
    NifmInternetConnectionStatus estado;
    u32 sinal = 0;
    if (R_FAILED(nifmGetInternetConnectionStatus(&tipo, &sinal, &estado)))
        return false;   // sem conexão nenhuma

    u32 ip = 0;
    if (R_FAILED(nifmGetCurrentIpAddress(&ip)) || ip == 0)
        return false;

    // O endereço vem na ordem da rede: o primeiro byte é o primeiro número.
    snprintf(saida, tam, "%u.%u.%u.%u",
             ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, (ip >> 24) & 0xFF);
    return true;
}
