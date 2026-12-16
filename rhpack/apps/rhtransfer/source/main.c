// RH Transfer — etapa 3.4: endereço, código, servidor da página e recebimento de arquivos.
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

// "12,3 MB" (vírgula decimal, como no Brasil).
static void formatar_tamanho(u64 b, char *s, size_t tam)
{
    static const char *u[] = { "B", "KB", "MB", "GB", "TB" };
    double v = (double)b;
    int i = 0;
    while (v >= 1024 && i < 4) {
        v /= 1024;
        i++;
    }
    if (i == 0)
        snprintf(s, tam, "%llu B", (unsigned long long)b);
    else
        snprintf(s, tam, "%.1f %s", v, u[i]);
    char *ponto = strchr(s, '.');
    if (ponto)
        *ponto = ',';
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

    // Tela acesa e console sem dormir sozinho enquanto o app está aberto (notas 4.9).
    Result rc_mp = appletSetMediaPlaybackState(true);
    if (R_FAILED(rc_mp))
        registro_erro("appletSetMediaPlaybackState", rc_mp);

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
    u64 aviso_sair = 0;   // tick do primeiro + durante um envio (0 = sem aviso)
    Estado est;
    char l_arquivo[ESTADO_LINHA_MAX + 48], l_progresso[96], l_titulo_lista[48];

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

        // Arquivo chegando agora e os últimos resultados (estado compartilhado com o servidor).
        const char *progresso = "";
        if (est.recebendo) {
            char a[24], b[24], v[24];
            formatar_tamanho(est.recebido, a, sizeof a);
            formatar_tamanho(est.total, b, sizeof b);
            int pct = est.total ? (int)(est.recebido * 100 / est.total) : 100;
            snprintf(l_arquivo, sizeof l_arquivo, "Recebendo: %s para %s", est.nome, est.pasta);
            if (est.segundos > 0.5) {
                formatar_tamanho((u64)(est.recebido / est.segundos), v, sizeof v);
                snprintf(l_progresso, sizeof l_progresso, "%s de %s (%d%%), %s/s", a, b, pct, v);
            } else {
                snprintf(l_progresso, sizeof l_progresso, "%s de %s (%d%%)", a, b, pct);
            }
            progresso = l_progresso;
        } else {
            snprintf(l_arquivo, sizeof l_arquivo, "Nenhum arquivo chegando agora.");
        }
        if (est.n_linhas)
            snprintf(l_titulo_lista, sizeof l_titulo_lista, "Recebidos: %d   Falhas: %d", est.ok, est.falhas);
        else
            l_titulo_lista[0] = '\0';

        const char *rodape = aviso_sair
            ? "Envio em andamento: aperte + de novo para cancelar e sair"
            : "Aperte + para sair";
        const char *linhas[TELA_MAX_LINHAS];
        int n = 0;
        linhas[n++] = titulo;
        linhas[n++] = "";
        linhas[n++] = endereco;
        linhas[n++] = linha2;
        linhas[n++] = "";
        linhas[n++] = l_arquivo;
        linhas[n++] = progresso;
        linhas[n++] = "";
        linhas[n++] = l_titulo_lista;
        for (int i = 0; i < ESTADO_LINHAS; i++)
            linhas[n++] = i < est.n_linhas ? est.linhas[i] : "";
        linhas[n++] = rodape;
        tela_desenhar(linhas, n);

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
