#!/usr/bin/env bash
# Desenha a tela gráfica do RH Transfer no PC (Linux), sem o console, e confere o QR Code.
# Compila source/tela.c + qrcodegen com -DRHT_TESTE_PC (SDL2 + SDL2_ttf do sistema, fonte de
# $RHT_FONTE ou DejaVu Sans no lugar da fonte do console), grava uma imagem por situação e lê o
# QR da imagem com o OpenCV (como o test_qr.sh do RhOS), conferindo se o link é o esperado.
# Precisa: gcc, libsdl2-dev, libsdl2-ttf-dev, python3 com opencv-python-headless.
# Uso: testes/tela-pc.sh [pasta-das-imagens]   (padrão: uma pasta temporária, apagada no fim)
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
SAIDA="${1:-$T/imagens}"
mkdir -p "$SAIDA"
export RHT_FONTE="${RHT_FONTE:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}"

cat > "$T/registro.h" <<'H'
#pragma once
#include <stdio.h>
#define registro(...) (fprintf(stderr, "LOG  " __VA_ARGS__), fputc('\n', stderr))
H
cat > "$T/teste.c" <<'C'
#include <stdio.h>
#include <string.h>
#include "tela.h"

static void linha(Estado *e, const char *l)
{
    memmove(e->linhas[1], e->linhas[0], (ESTADO_LINHAS - 1) * ESTADO_LINHA_MAX);
    snprintf(e->linhas[0], ESTADO_LINHA_MAX, "%s", l);
    if (e->n_linhas < ESTADO_LINHAS) e->n_linhas++;
}

static int quadro(const TelaInfo *t, const char *pasta, const char *nome)
{
    char arq[512];
    tela_desenhar(t);
    snprintf(arq, sizeof arq, "%s/%s.bmp", pasta, nome);
    if (!tela_salvar(arq)) { fprintf(stderr, "não salvou %s\n", arq); return 1; }
    printf("%s\n", arq);
    return 0;
}

int main(int argc, char **argv)
{
    const char *pasta = argc > 1 ? argv[1] : ".";
    if (!tela_iniciar()) return 1;
    Estado e;
    memset(&e, 0, sizeof e);
    TelaInfo t = { .servidor_ok = true, .tem_ip = false, .ip = "", .porta = 8478,
                   .codigo = "4817", .est = &e, .agora = 1000, .aviso_sair = false,
                   .microsd = "" };
    int erros = 0;

    erros += quadro(&t, pasta, "1-sem-wifi");

    t.tem_ip = true; t.ip = "192.168.0.23"; t.microsd = "FAT32";
    erros += quadro(&t, pasta, "2-pronto");

    // Arquivo de 500 MB chegando: 30%, 18 s (8,3 MB/s)
    e.recebendo = true;
    snprintf(e.nome, sizeof e.nome, "Jogo de Teste com Nome Comprido [0100000000010000][v0].nsp");
    snprintf(e.rotulo, sizeof e.rotulo, "Jogos para instalar");
    snprintf(e.pasta, sizeof e.pasta, "/rhpack/instalar/");
    e.total = 500ull * 1024 * 1024;
    e.recebido = e.total * 3 / 10;
    e.segundos = 18;
    e.vel = 12.4 * 1024 * 1024;   // ao vivo (últimos ~3 s), diferente da média de 8,3 MB/s (Prompt T)
    erros += quadro(&t, pasta, "3-recebendo");

    // Acabou: aviso "Concluído" no rodapé e linha verde nos últimos
    e.recebendo = false;
    e.ok = 1;
    linha(&e, "Concluído: Jogo de Teste com Nome Comprido [0... em /rhpack/instalar/");
    e.fim_n = 1; e.fim_ok = true; e.fim_em = 999;
    snprintf(e.fim_nome, sizeof e.fim_nome, "Jogo de Teste com Nome Comprido [0100000000010000][v0].nsp");
    snprintf(e.fim_detalhe, sizeof e.fim_detalhe, "em /rhpack/instalar/ (2 partes, 12,4 MB/s)");
    erros += quadro(&t, pasta, "4-concluido");

    // Segundo arquivo já chegando enquanto o aviso do primeiro ainda aparece
    e.recebendo = true;
    snprintf(e.nome, sizeof e.nome, "app.nro");
    snprintf(e.rotulo, sizeof e.rotulo, "Homebrew");
    snprintf(e.pasta, sizeof e.pasta, "/switch/");
    e.total = 3 * 1024 * 1024; e.recebido = 512 * 1024; e.segundos = 0.3; e.vel = 0;
    erros += quadro(&t, pasta, "5-segundo-chegando");

    // Falha
    e.recebendo = false; e.falhas = 1;
    linha(&e, "Falhou: app.nro (a conexão caiu ou o envio foi cancelado; incompleto apagado)");
    linha(&e, "Recusado: tema.szs (Temas aceita só .nxtheme)");
    e.fim_n = 3; e.fim_ok = false; e.fim_em = 999.5;
    snprintf(e.fim_nome, sizeof e.fim_nome, "app.nro");
    snprintf(e.fim_detalhe, sizeof e.fim_detalhe, "(a conexão caiu ou o envio foi cancelado; incompleto apagado)");
    erros += quadro(&t, pasta, "6-falhou");

    // Aviso passou (6 s); + apertado durante um envio
    t.agora = 1010;
    erros += quadro(&t, pasta, "7-ocioso-com-historico");
    e.recebendo = true;
    t.aviso_sair = true;
    erros += quadro(&t, pasta, "8-aviso-sair");

    // Código novo (5 erros): o QR muda junto
    t.aviso_sair = false; e.recebendo = false; t.codigo = "0093"; t.ip = "10.0.0.105"; t.porta = 8479;
    t.microsd = "exFAT";
    erros += quadro(&t, pasta, "9-codigo-novo");

    // Prompt 2 da v0.3: jogo do RH-Emu chegando (o rótulo é o console) e o histórico com o pegar (a nuvem saiu no Prompt T)
    t.codigo = "4817"; t.ip = "192.168.0.23"; t.porta = 8478;
    e.recebendo = true;
    snprintf(e.nome, sizeof e.nome, "Jogo de Teste (USA).cue");
    snprintf(e.rotulo, sizeof e.rotulo, "PlayStation");
    snprintf(e.pasta, sizeof e.pasta, "/switch/rhemu/jogos/ps1/");
    e.total = 2048; e.recebido = 1024; e.segundos = 0.2;
    linha(&e, "Concluído: Jogo de Teste (USA).bin em /switch/rhemu/jogos/ps1/ (11,2 MB/s)");
    linha(&e, "Baixado: rhemu-log.txt");
    linha(&e, "Baixado: relatorio-2026-12-24-1030.txt");
    erros += quadro(&t, pasta, "11-rhemu-pegar");

    t.servidor_ok = false;
    erros += quadro(&t, pasta, "10-sem-servidor");
    tela_fechar();
    return erros;
}
C
cp "$APP/source/tela.c" "$APP/source/tela.h" "$APP/source/estado.h" "$T/"
cp "$APP/third_party/qrcodegen/qrcodegen.c" "$APP/third_party/qrcodegen/qrcodegen.h" "$T/"
gcc -Wall -Wextra -O2 -DRHT_TESTE_PC -I"$T" $(pkg-config --cflags sdl2 SDL2_ttf) -o "$T/teste" \
    "$T/tela.c" "$T/qrcodegen.c" "$T/teste.c" $(pkg-config --libs sdl2 SDL2_ttf) -lm
SDL_VIDEODRIVER=dummy "$T/teste" "$SAIDA" > "$T/lista.txt"

python3 - "$SAIDA" <<'PY'
import sys, os, cv2
pasta = sys.argv[1]
falhas = 0
def confere(nome, esperado):
    global falhas
    img = cv2.imread(os.path.join(pasta, nome + '.bmp'))
    cv2.imwrite(os.path.join(pasta, nome + '.png'), img)
    texto, _, _ = cv2.QRCodeDetector().detectAndDecode(img)
    ok = texto == esperado
    falhas += not ok
    print(('ok    ' if ok else 'FALHA ') + nome + ': QR lido = ' + repr(texto) + ('' if ok else ' (esperado ' + repr(esperado) + ')'))
for n, esp in [('2-pronto', 'http://192.168.0.23:8478/?c=4817'),
               ('3-recebendo', 'http://192.168.0.23:8478/?c=4817'),
               ('9-codigo-novo', 'http://10.0.0.105:8479/?c=0093'),
               ('11-rhemu-pegar', 'http://192.168.0.23:8478/?c=4817'),
               ('1-sem-wifi', ''), ('10-sem-servidor', '')]:
    confere(n, esp)
for f in sorted(os.listdir(pasta)):
    if f.endswith('.bmp'):
        cv2.imwrite(os.path.join(pasta, f[:-4] + '.png'), cv2.imread(os.path.join(pasta, f)))
        os.remove(os.path.join(pasta, f))
print('imagens em', pasta)
sys.exit(1 if falhas else 0)
PY
