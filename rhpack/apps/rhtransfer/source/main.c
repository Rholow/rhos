// RH Transfer — etapa 3.3: endereço, código de 4 dígitos e servidor da página.
// Arquitetura completa em rhpack/docs/rhtransfer-notas.md.
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "config.h"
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

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    char ip[32] = "";
    char ip_antes[32] = "-";   // força registrar o estado na primeira volta
    char endereco[96];
    char codigo[8];
    char linha_codigo[32];
    const char *titulo = RHT_NOME " v" APP_VERSION;
    u64 ultimo_teste = 0;
    bool tem_ip = false;
    bool saiu_pelo_app = false;

    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) {
            registro("saída: botão +");
            saiu_pelo_app = true;
            break;
        }

        // Confere o IP uma vez por segundo (o Wi-Fi pode conectar ou cair com o app aberto).
        u64 agora = armGetSystemTick();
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
        snprintf(linha_codigo, sizeof linha_codigo, "Código: %s", codigo);
        const char *linha2 = linha_codigo;
        if (!servidor_ok) {
            snprintf(endereco, sizeof endereco, "Servidor não iniciou (veja o log)");
            linha2 = "";
        } else if (tem_ip) {
            snprintf(endereco, sizeof endereco, "Endereço: http://%s:%d", ip, servidor_porta());
        } else {
            snprintf(endereco, sizeof endereco, "Sem Wi-Fi conectado");
        }

        const char *linhas[] = { titulo, "", endereco, linha2, "", "Aperte + para sair" };
        tela_desenhar(linhas, sizeof linhas / sizeof linhas[0]);

        if (tela_pediu_sair()) {
            registro("saída: pedido do sistema");
            saiu_pelo_app = true;
            break;
        }
    }

    if (!saiu_pelo_app)
        registro("saída: o sistema fechou o app");

    servidor_parar();   // antes do socketExit: fecha a porta e espera a thread
    tela_fechar();
    rede_fechar();
    registro("fim");
    registro_fechar();
    return 0;
}
