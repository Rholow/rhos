// RH Updater — serviços do console: psm (bateria), nifm (internet), setsys (firmware),
// spl (emuNAND, item 65007 do exosphère), bpc:ams (payload do reinício) e spsm/applet (reinício).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#ifndef RHL_TESTE_PC
#include <switch.h>
#endif

#include "config.h"
#include "registro.h"
#include "regras.h"
#include "sistema.h"
#include "util.h"

#define PAYLOAD_MAX 0x24000   // IRAM_PAYLOAD_MAX_SIZE do Atmosphère

uint64_t sistema_livre(void)
{
    char raiz[256];
    util_sd(raiz, sizeof raiz, "/");
    struct statvfs st;
    if (statvfs(raiz, &st) != 0)
        return 0;
#ifdef RHL_TESTE_PC
    const char *mb = getenv("RHL_LIVRE_MB");
    if (mb)
        return (uint64_t)strtoull(mb, NULL, 10) << 20;
#endif
    return (uint64_t)st.f_bavail * (uint64_t)st.f_frsize;
}

#ifdef RHL_TESTE_PC
// ------------------------------------------------------------------ PC (testes)

void sistema_iniciar(void) {}
void sistema_fechar(void) {}

static const char *amb(const char *n, const char *padrao)
{
    const char *v = getenv(n);
    return v ? v : padrao;
}

int sistema_bateria(bool *carregando)
{
    *carregando = atoi(amb("RHL_CARREGADOR", "0")) != 0;
    return atoi(amb("RHL_BATERIA", "80"));
}

bool sistema_internet(char *motivo, size_t tam)
{
    if (atoi(amb("RHL_INTERNET", "1")))
        return true;
    snprintf(motivo, tam, "Sem internet: conecte no Wi-Fi");
    return false;
}

bool sistema_firmware(char *txt, size_t tam, uint32_t *num)
{
    snprintf(txt, tam, "%s", amb("RHL_FW", "20.1.0"));
    *num = util_fw_num(txt);
    return *num != 0;
}

int sistema_emunand(void)
{
    return atoi(amb("RHL_EMUNAND", "1"));
}

bool sistema_atmosphere(char *txt, size_t tam)
{
    snprintf(txt, tam, "%s", amb("RHL_AMS", "1.12.3"));
    return txt[0] != '\0';
}

bool sistema_reiniciar_rhboot(char *erro, size_t tam)
{
    char p[512];
    util_sd(p, sizeof p, RHL_PAYLOAD);
    size_t n = 0;
    char *b = util_ler(p, &n, PAYLOAD_MAX);
    bool ok = b && regras_tem_rhbt(b, n);
    free(b);
    if (!ok) {
        snprintf(erro, tam, "O payload.bin não é o RH Boot: reinicie pelo menu do console");
        return false;
    }
    const char *marca = getenv("RHL_REINICIO");
    if (marca) {
        FILE *f = fopen(marca, "w");
        if (f) {
            fprintf(f, "reiniciou no RH Boot\n");
            fclose(f);
        }
    }
    registro("reinício no RH Boot (teste no PC)");
    return true;
}

#else
// ------------------------------------------------------------------ console

static bool g_psm, g_nifm, g_set, g_spl;

void sistema_iniciar(void)
{
    g_psm = R_SUCCEEDED(psmInitialize());
    g_nifm = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    g_set = R_SUCCEEDED(setsysInitialize());
    g_spl = R_SUCCEEDED(splInitialize());
}

void sistema_fechar(void)
{
    if (g_spl) splExit();
    if (g_set) setsysExit();
    if (g_nifm) nifmExit();
    if (g_psm) psmExit();
    g_psm = g_nifm = g_set = g_spl = false;
}

int sistema_bateria(bool *carregando)
{
    *carregando = false;
    if (!g_psm)
        return -1;
    u32 pct = 0;
    PsmChargerType tipo = PsmChargerType_Unconnected;
    if (R_FAILED(psmGetBatteryChargePercentage(&pct)))
        return -1;
    if (R_SUCCEEDED(psmGetChargerType(&tipo)))
        *carregando = tipo != PsmChargerType_Unconnected;
    return (int)pct;
}

bool sistema_internet(char *motivo, size_t tam)
{
    if (!g_nifm) {
        snprintf(motivo, tam, "Não consegui ver a internet (nifm)");
        return false;
    }
    NifmInternetConnectionType tipo;
    u32 sinal = 0;
    NifmInternetConnectionStatus st;
    Result rc = nifmGetInternetConnectionStatus(&tipo, &sinal, &st);
    if (R_SUCCEEDED(rc) && st == NifmInternetConnectionStatus_Connected)
        return true;
    snprintf(motivo, tam, "Sem internet: conecte no Wi-Fi (Configurações do sistema > Internet)");
    return false;
}

bool sistema_firmware(char *txt, size_t tam, uint32_t *num)
{
    *num = 0;
    if (!g_set)
        return false;
    SetSysFirmwareVersion fw;
    if (R_FAILED(setsysGetFirmwareVersion(&fw)))
        return false;
    snprintf(txt, tam, "%u.%u.%u", fw.major, fw.minor, fw.micro);
    *num = (u32)fw.major << 26 | (u32)fw.minor << 20 | (u32)fw.micro << 16;
    return true;
}

int sistema_emunand(void)
{
    if (!g_spl)
        return -1;
    u64 tipo = 0;
    // 65007 = ExosphereEmummcType (Atmosphère): 0 = sem emuNAND.
    if (R_FAILED(splGetConfig((SplConfigItem)65007, &tipo)))
        return -1;
    return tipo != 0;
}

bool sistema_atmosphere(char *txt, size_t tam)
{
    u64 v = 0;
    // 65000 = ExosphereApiVersion: maior nos bits 56-63, menor 48-55, correção 40-47.
    if (!g_spl || R_FAILED(splGetConfig((SplConfigItem)65000, &v)))
        return false;
    snprintf(txt, tam, "%u.%u.%u", (unsigned)((v >> 56) & 0xFF), (unsigned)((v >> 48) & 0xFF),
             (unsigned)((v >> 40) & 0xFF));
    return true;
}

// bpc:ams do Atmosphère (o mesmo do reboot_to_payload, troposphere/reboot_to_payload/source/ams_bpc.c).
static Result ams_bpc_payload(const void *dados, size_t tam)
{
    Handle h;
    Result rc = svcConnectToNamedPort(&h, "bpc:ams");
    if (R_FAILED(rc))
        return rc;
    Service s;
    serviceCreate(&s, h);
    rc = serviceDispatch(&s, 65001,
        .buffer_attrs = { SfBufferAttr_In | SfBufferAttr_HipcMapAlias },
        .buffers = { { dados, tam } },
    );
    serviceClose(&s);
    return rc;
}

static u8 g_payload[PAYLOAD_MAX] __attribute__((aligned(0x1000)));

bool sistema_reiniciar_rhboot(char *erro, size_t tam)
{
    char p[512];
    util_sd(p, sizeof p, RHL_PAYLOAD);
    FILE *f = fopen(p, "rb");
    size_t n = 0;
    memset(g_payload, 0, sizeof g_payload);
    if (f) {
        n = fread(g_payload, 1, sizeof g_payload, f);
        fclose(f);
    }
    if (!regras_tem_rhbt(g_payload, n)) {
        snprintf(erro, tam, "O payload.bin não é o RH Boot: reinicie pelo menu do console");
        registro("ERRO reinício: payload.bin sem a marca RHBT (%zu bytes)", n);
        return false;
    }
    // Erista: o Atmosphère reinicia direto neste payload. OLED/Lite (Mariko): o Atmosphère
    // ignora e reinicia normal; o modchip carrega o sdmc:/payload.bin (o mesmo RH Boot).
    Result rc = ams_bpc_payload(g_payload, sizeof g_payload);
    if (R_FAILED(rc))
        registro_erro("bpc:ams SetRebootPayload (segue com reinício normal)", rc);
    registro("reiniciando no RH Boot");
    rc = appletRequestToReboot();
    if (R_FAILED(rc)) {
        registro_erro("appletRequestToReboot (usando spsm)", rc);
        if (R_SUCCEEDED(spsmInitialize()))
            spsmShutdown(true);
    }
    // Só chega aqui se o reinício não aconteceu.
    svcSleepThread(5000000000ULL);
    snprintf(erro, tam, "O console não reiniciou: reinicie pelo botão POWER");
    return false;
}
#endif
