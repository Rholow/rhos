// RH Transfer — rede.
#include <stdio.h>
#include <switch.h>

#include "rede.h"
#include "registro.h"

static bool g_socket = false;
static bool g_nifm = false;

bool rede_iniciar(void)
{
    // Buffers maiores que o padrão para receber arquivos grandes (notas 4.4).
    static const SocketInitConfig cfg = {
        .tcp_tx_buf_size     = 0x8000,
        .tcp_rx_buf_size     = 0x40000,   // 256 KiB
        .tcp_tx_buf_max_size = 0x40000,
        .tcp_rx_buf_max_size = 0x100000,  // 1 MiB
        .udp_tx_buf_size     = 0x2400,
        .udp_rx_buf_size     = 0xA500,
        .sb_efficiency       = 8,
        .num_bsd_sessions    = 3,
        .bsd_service_type    = BsdServiceType_User,
    };

    Result rc = socketInitialize(&cfg);
    if (R_FAILED(rc)) {
        registro_erro("socketInitialize", rc);
        // Tenta de novo com a configuração padrão da libnx.
        rc = socketInitializeDefault();
        if (R_FAILED(rc))
            registro_erro("socketInitializeDefault", rc);
        else
            registro("socket iniciado com a configuração padrão");
    }
    g_socket = R_SUCCEEDED(rc);

    rc = nifmInitialize(NifmServiceType_User);
    if (R_FAILED(rc))
        registro_erro("nifmInitialize", rc);
    g_nifm = R_SUCCEEDED(rc);

    return g_socket && g_nifm;
}

void rede_fechar(void)
{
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
