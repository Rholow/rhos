// RH Transfer — etapa 3.6: tela gráfica com QR Code, servidor da página, recebimento de arquivos,
// arquivos acima de 4 GB no FAT32 (em partes) e console sem dormir durante o envio.
// Arquitetura completa em rhpack/docs/rhtransfer-notas.md.
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "config.h"
#include "estado.h"
#include "rede.h"
#include "registro.h"
#include "servidor.h"
#include "tela.h"

#define SONO_FOLGA_S 10.0   // o sono só volta 10 s depois do último arquivo (a página manda um por vez)
#define RAPIDO_FOLGA_S 2.0  // o processador volta ao normal 2 s depois (cobre a conferência entre dois arquivos)

// Prompt T (D43-23): processador no modo FastLoad (1785 MHz) durante uma transferência; normal no fim, no erro e
// ao sair. Só registra quando muda (e a recusa, uma vez).
static void processador_rapido(bool sim)
{
    static bool rapido = false, recusou = false;
    if (sim == rapido || !hosversionAtLeast(7, 0, 0))
        return;
    Result rc = appletSetCpuBoostMode(sim ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal);
    if (R_FAILED(rc)) {
        if (!recusou)
            registro_erro("appletSetCpuBoostMode", rc);
        recusou = true;
        if (sim)
            return;   // fica como está; tenta de novo na próxima transferência
    }
    rapido = sim;
    registro("processador: %s", sim ? "rápido (FastLoad, durante a transferência)" : "normal");
}

// Bloqueia (ou libera) o sono automático e o escurecer da tela. Só registra quando muda.
static void bloquear_sono(bool sim)
{
    static bool bloqueado = false;
    if (sim == bloqueado)
        return;
    bloqueado = sim;
    Result rc = appletSetMediaPlaybackState(sim);
    if (R_FAILED(rc))
        registro_erro("appletSetMediaPlaybackState", rc);
    if (hosversionAtLeast(5, 0, 0)) {
        rc = appletSetAutoSleepDisabled(sim);
        if (R_FAILED(rc))
            registro_erro("appletSetAutoSleepDisabled", rc);
    }
    registro("sono: %s", sim ? "bloqueado (transferência em andamento)" : "liberado (fim da transferência)");
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    registro_iniciar();
    registro("início: %s v%s", RHT_NOME, APP_VERSION);

    if (!rede_iniciar())
        registro("rede não iniciou por completo (veja os erros acima)");

    // O servidor sorteia o código (0000–9999) com o gerador do sistema; o código não vai para o log.
    bool servidor_ok = servidor_iniciar(randomGet);
    if (!servidor_ok)
        registro("servidor não iniciou");

    tela_iniciar();

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    char ip[32] = "";
    char ip_antes[32] = "-";   // força registrar o estado na primeira volta
    char codigo[8];
    u64 ultimo_teste = 0;
    bool tem_ip = false;
    bool saiu_pelo_app = false;
    u64 aviso_sair = 0;   // tick do primeiro + durante um envio (0 = sem aviso)
    double ultimo_envio = -1e9;   // estado_relogio() da última vez que havia arquivo chegando ou saindo
    Estado est;

    while (appletMainLoop()) {
        padUpdate(&pad);
        estado_copiar(&est);
        u64 agora = armGetSystemTick();
        if (aviso_sair && armTicksToNs(agora - aviso_sair) > 4000000000ULL)
            aviso_sair = 0;
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) {
            // Durante um envio, o primeiro + só avisa; o segundo (em até 4 s) cancela e sai.
            if (est.recebendo && !aviso_sair) {
                aviso_sair = agora;
            } else {
                registro("saída: botão +%s", est.recebendo ? " (envio em andamento cancelado)" : "");
                saiu_pelo_app = true;
                break;
            }
        }

        // Confere o IP uma vez por segundo (o Wi-Fi pode conectar ou cair com o app aberto).
        if (ultimo_teste == 0 || armTicksToNs(agora - ultimo_teste) >= 1000000000ULL) {
            ultimo_teste = agora;
            tem_ip = rede_ip(ip, sizeof ip);
            if (!tem_ip)
                ip[0] = '\0';
            if (strcmp(ip, ip_antes) != 0) {
                if (tem_ip)
                    registro("IP: %s (porta %d)", ip, servidor_porta());
                else
                    registro("sem Wi-Fi conectado");
                snprintf(ip_antes, sizeof ip_antes, "%s", ip);
            }
        }

        // Console sem dormir e tela acesa durante a transferência (etapa 3.6; no Prompt T também no "Pegar do
        // console"); libera um pouco depois do fim. O processador rápido volta ao normal antes.
        double agora_s = estado_relogio();
        if (est.recebendo || est.baixando)
            ultimo_envio = agora_s;
        bloquear_sono(agora_s - ultimo_envio < SONO_FOLGA_S);
        processador_rapido(agora_s - ultimo_envio < RAPIDO_FOLGA_S);

        // O código pode mudar (5 erros seguidos); lê de novo a cada quadro.
        servidor_codigo(codigo);
        TelaInfo info = {
            .servidor_ok = servidor_ok,
            .tem_ip      = tem_ip,
            .ip          = ip,
            .porta       = servidor_porta(),
            .codigo      = codigo,
            .est         = &est,
            .agora       = agora_s,
            .aviso_sair  = aviso_sair != 0,
            .microsd     = servidor_microsd(),
        };
        tela_desenhar(&info);

        if (tela_pediu_sair()) {
            registro("saída: pedido do sistema");
            saiu_pelo_app = true;
            break;
        }
    }

    if (!saiu_pelo_app)
        registro("saída: o sistema fechou o app");

    servidor_parar();   // antes do socketExit: cancela envio em andamento (apaga o incompleto),
                        // fecha a porta e espera a thread
    bloquear_sono(false);
    processador_rapido(false);
    tela_fechar();
    rede_fechar();
    registro("fim");
    registro_fechar();
    return 0;
}
