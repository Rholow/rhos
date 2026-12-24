// RH Setup — desenha as telas no PC (uma imagem por situação). Rodado por tela-pc.sh.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#include "assistente.h"
#include "nuvem_srv.h"
#include "registro.h"
#include "tela.h"

static void tecla(char t)
{
    Teclas k = { 0 };
    if (t == 'A') k.a = true;
    if (t == 'v') k.baixo = true;
    if (t == '+') k.mais = true;
    if (t == 'X') k.x = true;
    assist_entrada(&k);
}

// O celular: entra com o código e manda outro cliente (valores de mentira, em pedaços: D3-16).
static int pedir_troca(void)
{
    char cod[8], cookie[64] = "", pedido[1200], resp[4096];
    nsrv_codigo(cod);
    for (int etapa = 0; etapa < 2; etapa++) {
        int s = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)nsrv_porta()) };
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) { close(s); return 1; }
        const char *corpo = etapa == 0 ? cod :
            "identificador=987654321098-zyxwvutsrqponmlkjihgfe9x8y7z.apps.google" "usercontent.com\n"
            "segredo=GOC" "SPX-ZzYyXxWwVvUuTtSsRrQqPpOo\n";
        int n = snprintf(pedido, sizeof pedido, "POST %s HTTP/1.1\r\nCookie: %s\r\nContent-Length: %zu\r\n\r\n%s",
                         etapa == 0 ? "/api/codigo" : "/api/nuvem", cookie, strlen(corpo), corpo);
        send(s, pedido, (size_t)n, MSG_NOSIGNAL);
        ssize_t r, t = 0;
        while (t + 1 < (ssize_t)sizeof resp && (r = recv(s, resp + t, sizeof resp - 1 - (size_t)t, 0)) > 0) t += r;
        resp[t] = '\0';
        close(s);
        char *k = strstr(resp, "Set-Cookie: ");
        if (k) sscanf(k + 12, "%63[^;]", cookie);
    }
    return strstr(resp, " 202 ") ? 0 : 1;
}

static int quadro(const char *pasta, const char *nome)
{
    Vista v;
    assist_vista(&v);
    tela_desenhar(&v);
    char arq[600];
    snprintf(arq, sizeof arq, "%s/%s.bmp", pasta, nome);
    if (!tela_salvar(arq)) { fprintf(stderr, "não salvou %s\n", arq); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    const char *pasta = argv[1], *cena = argv[2];
    registro_iniciar();
    if (!tela_iniciar()) { fprintf(stderr, "tela não iniciou\n"); return 1; }
    assist_iniciar();
    int r = 0;
    if (!strcmp(cena, "completo")) {
        r |= quadro(pasta, "1-tema");
        tecla('v'); tecla('A');
        r |= quadro(pasta, "1b-tema-caixa");
        tecla('A');                          // sai para o NXThemes
        assist_iniciar();                    // volta do NXThemes
        r |= quadro(pasta, "2-perfil");
        tecla('v'); tecla('v'); tecla('A');
        r |= quadro(pasta, "3-app-fixo");
        tecla('v'); tecla('A');
        r |= quadro(pasta, "4-nuvem");
        tecla('A');
        r |= quadro(pasta, "4b-fim");
        tecla('+');
        r |= quadro(pasta, "5-sair-caixa");
    } else if (!strcmp(cena, "sem-temas")) {
        r |= quadro(pasta, "6-sem-temas");
    } else if (!strcmp(cena, "sem-nxthemes")) {
        r |= quadro(pasta, "7-sem-nxthemes");
    } else if (!strcmp(cena, "lite")) {
        assist_ir(2);
        r |= quadro(pasta, "8-perfil-lite");
    } else if (!strcmp(cena, "erista")) {
        assist_ir(2);
        r |= quadro(pasta, "9-perfil-erista");
    } else if (!strcmp(cena, "muitos-apps")) {
        assist_ir(3);
        for (int i = 0; i < 7; i++) tecla('v');
        r |= quadro(pasta, "10-muitos-apps");
    } else if (!strcmp(cena, "nuvem-configurada")) {
        assist_ir(4);
        r |= quadro(pasta, "11-nuvem-ja-configurada");
        // Chega um cliente novo pelo celular: o console pergunta (o teste chama o servidor como a página).
        r |= pedir_troca();
        tecla(' ');
        r |= quadro(pasta, "12-nuvem-pergunta");
        tecla('A');
        r |= quadro(pasta, "13-nuvem-mantido");
    } else if (!strcmp(cena, "so-nuvem")) {
        assist_fim();
        assist_iniciar_nuvem();
        r |= quadro(pasta, "14-nuvem-pelos-ajustes");
    } else if (!strcmp(cena, "sem-wifi")) {
        assist_ir(4);
        r |= quadro(pasta, "15-nuvem-sem-wifi");
    }
    assist_fim();
    tela_fechar();
    return r;
}
