// RH Transfer — etapa 3.5: tela gráfica com QR Code, servidor da página e recebimento de arquivos.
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

    // Tela acesa e console sem dormir sozinho enquanto o app está aberto (notas 4.9).
    Result rc_mp = appletSetMediaPlaybackState(true);
    if (R_FAILED(rc_mp))
        registro_erro("appletSetMediaPlaybackState", rc_mp);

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

        // O código pode mudar (5 erros seguidos); lê de novo a cada quadro.
        servidor_codigo(codigo);
        TelaInfo info = {
            .servidor_ok = servidor_ok,
            .tem_ip      = tem_ip,
            .ip          = ip,
            .porta       = servidor_porta(),
            .codigo      = codigo,
            .est         = &est,
            .agora       = estado_relogio(),
            .aviso_sair  = aviso_sair != 0,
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
    appletSetMediaPlaybackState(false);
    tela_fechar();
    rede_fechar();
    registro("fim");
    registro_fechar();
    return 0;
}
