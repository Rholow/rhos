#!/usr/bin/env bash
# Testa o servidor do RH Transfer no PC (Linux), sem o console.
# Compila o servidor (servidor.c, destinos.c, gravar.c, estado.c) com gcc, um log simulado e a
# página embutida, e confere: página, código errado/certo, bloqueio, rota errada, envio de
# arquivos (pequeno, dois seguidos, 5 MB, já existe/substituir, nome e extensão recusados,
# sem espaço, conexão cortada no meio, app fechado no meio) e a porta liberada ao parar.
# Etapa 3.6: FAT32 (.nsp/.xci acima de 4 GB em partes, outros recusados), exFAT e não identificado,
# com limites menores (RHT_LIMITE e RHT_PARTE) para não precisar de arquivos de 4 GB.
# O "microSD" é a pasta $T/sd.
# Uso: testes/servidor-pc.sh   (porta 8478; o .nro não muda com este teste)
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT

python3 - "$APP/data/pagina.html" "$T/pagina_html.h" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write('#pragma once\n#include <stdint.h>\nstatic const uint8_t pagina_html[]={'
    + ','.join(map(str, d)) + '};\nstatic const uint32_t pagina_html_size=%d;\n' % len(d))
PY
cat > "$T/registro.h" <<'H'
#pragma once
#include <stdio.h>
#define registro(...) (fprintf(stderr, "LOG  " __VA_ARGS__), fputc('\n', stderr))
H
cat > "$T/teste.c" <<'C'
// Roda o servidor até aparecer o arquivo ./parar (ou N segundos) e escreve o código atual em
// ./codigo (como a tela faria).
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "servidor.h"
static void aleatorio(void *p, size_t n)
{
  FILE *f = fopen("/dev/urandom", "rb");
  if (!f || fread(p, 1, n, f) != n) abort();
  fclose(f);
}
int main(int c, char **v)
{
  int s = c > 1 ? atoi(v[1]) : 60;
  remove("parar");
  if (!servidor_iniciar(aleatorio))
    return 1;
  for (int i = 0; i < s * 10 && access("parar", F_OK) != 0; i++) {
    char cod[8];
    servidor_codigo(cod);
    FILE *f = fopen("codigo.novo", "w");   // troca de uma vez: o script nunca lê o arquivo vazio
    fputs(cod, f);
    fclose(f);
    rename("codigo.novo", "codigo");
    usleep(100000);
  }
  servidor_parar();
  return 0;
}
C
for f in servidor destinos gravar estado pegar; do cp "$APP/source/$f.c" "$APP/source/$f.h" "$T/"; done
cp "$APP/source/config.h" "$APP/../comum/nuvem_ini.c" "$APP/../comum/nuvem_ini.h" "$T/"
# A lista dos consoles do RH-Emu, do rhemu/consoles.json de verdade (D3-12).
python3 -I "$APP/gerar-consoles.py" "$APP/../../../rhemu/consoles.json" "$T/consoles_rhemu.h"
gcc -Wall -Wextra -O2 -DRHT_TESTE_PC -I"$T" -o "$T/teste" \
    "$T/servidor.c" "$T/destinos.c" "$T/gravar.c" "$T/estado.c" "$T/pegar.c" "$T/nuvem_ini.c" "$T/teste.c" -lpthread

SD="$T/sd"
mkdir -p "$SD/switch"
: > "$SD/switch/sobra.nro.rht-parcial"   # sobra de um envio interrompido: deve sumir ao abrir
export RHT_SD="$SD"
U=http://127.0.0.1:8478
# Espera o servidor novo atender e escrever o código dele (antes de abrir, apague o ./codigo do anterior).
pronto() {
  for _ in $(seq 100); do
    [ -s "$T/codigo" ] && (echo > /dev/tcp/127.0.0.1/8478) 2>/dev/null && return
    sleep 0.1
  done
  echo "o servidor não abriu em 10 s"; exit 1
}
(cd "$T" && ./teste 60 2>log.txt) &
PID=$!
pronto
falhas=0
confere() { # nome esperado obtido
  if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "FALHA $1: esperado $2, veio $3"; falhas=$((falhas+1)); fi; }
c() { curl -s --noproxy '*' -o /dev/null -w '%{http_code}' "$@"; }

cod() { cat "$T/codigo"; }
errado() { printf '%04d' $(( (10#$(cod) + 1) % 10000 )); }
confere "GET / entrega a página"   200 "$(c $U/)"
confere "código errado"            403 "$(c -d "$(errado)" $U/api/codigo)"
confere "código com 3 dígitos"     403 "$(c -d 12 $U/api/codigo)"
confere "código certo"             200 "$(c -d "$(cod)" $U/api/codigo)"
confere "cookie de sessão"         sim "$(curl -s --noproxy '*' -D - -o /dev/null -d "$(cod)" $U/api/codigo \
                                         | grep -qiE '^Set-Cookie: rht=[0-9a-f]{16}; Path=/; HttpOnly; SameSite=Strict' && echo sim || echo não)"
antigo="$(cod)"
for i in 1 2 3 4; do c -d "$(errado)" $U/api/codigo >/dev/null; done
confere "5º erro seguido → 429"    429 "$(c -d "$(errado)" $U/api/codigo)"
sleep 0.3
confere "código trocou na tela"    sim "$([ "$(cod)" != "$antigo" ] && echo sim || echo não)"
confere "em espera, nem o certo"   429 "$(c -d "$(cod)" $U/api/codigo)"
sleep 2.2
confere "código antigo não vale"   403 "$(c -d "$antigo" $U/api/codigo)"
confere "após a espera, o novo"    200 "$(c -d "$(cod)" $U/api/codigo)"
confere "GET na rota do código"    405 "$(c $U/api/codigo)"
confere "rota inexistente"         404 "$(c $U/xyz)"

# ---------------------------------------------------------------- envio de arquivos
confere "sobra .rht-parcial apagada ao abrir" sim "$([ ! -e "$SD/switch/sobra.nro.rht-parcial" ] && echo sim || echo não)"
J="$T/cookies"
curl -s --noproxy '*' -c "$J" -o /dev/null -d "$(cod)" $U/api/codigo
E=$U/api/enviar
put() { # arquivo destino nome [sub] → código HTTP
  curl -s --noproxy '*' -b "$J" -o "$T/resp" -w '%{http_code}' -T "$1" "$E?d=$2&n=$3&sub=${4:-0}"; }
head -c 1234 /dev/urandom > "$T/pequeno.nro"
head -c $((5*1024*1024 + 777)) /dev/urandom > "$T/grande.nsp"
printf 'segundo' > "$T/b.nxtheme"
printf 'outro conteúdo' > "$T/outro.nro"
igual() { cmp -s "$1" "$2" && echo sim || echo não; }

confere "envio sem cookie → 401"   401 "$(c -T "$T/pequeno.nro" "$E?d=homebrew&n=x.nro")"
confere "verificar: não existe"    '"existe":false' "$(curl -s --noproxy '*' -b "$J" "$U/api/verificar?d=homebrew&n=pequeno.nro&t=1234" | grep -o '"existe":false')"
confere "arquivo pequeno → 200"    200 "$(put "$T/pequeno.nro" homebrew pequeno.nro)"
confere "resposta com nome e pasta" sim "$(grep -q '"nome":"pequeno.nro","pasta":"/switch/"' "$T/resp" && echo sim || echo não)"
confere "pequeno gravado igual"    sim "$(igual "$T/pequeno.nro" "$SD/switch/pequeno.nro")"
confere "sem .rht-parcial no fim"  0 "$(find "$SD" -name '*.rht-parcial' | wc -l)"
confere "verificar: já existe"     '"existe":true' "$(curl -s --noproxy '*' -b "$J" "$U/api/verificar?d=homebrew&n=pequeno.nro&t=1" | grep -o '"existe":true')"
confere "já existe sem sub → 409"  409 "$(put "$T/outro.nro" homebrew pequeno.nro)"
confere "409 não mexeu no antigo"  sim "$(igual "$T/pequeno.nro" "$SD/switch/pequeno.nro")"
confere "substituir (sub=1) → 200" 200 "$(put "$T/outro.nro" homebrew pequeno.nro 1)"
confere "conteúdo substituído"     sim "$(igual "$T/outro.nro" "$SD/switch/pequeno.nro")"
# Dois de uma vez, um depois do outro (como a página faz).
confere "1º de dois (5 MB) → 200"  200 "$(put "$T/grande.nsp" jogos 'Jogo%20A%20a%C3%A7%C3%A3o.nsp')"
confere "2º de dois → 200"         200 "$(put "$T/b.nxtheme" temas b.nxtheme)"
confere "5 MB gravado igual (UTF-8 no nome)" sim "$(igual "$T/grande.nsp" "$SD/rhpack/instalar/Jogo A ação.nsp")"
confere "pasta /themes/ criada"    sim "$(igual "$T/b.nxtheme" "$SD/themes/b.nxtheme")"
confere "extensão errada → 415"    415 "$(put "$T/b.nxtheme" homebrew b.nxtheme)"
confere ".szs recusado → 415"      415 "$(put "$T/b.nxtheme" temas tema.szs)"
confere "nome com ../ → 400"       400 "$(put "$T/pequeno.nro" homebrew '..%2Fx.nro')"
confere "destino inventado → 400"  400 "$(put "$T/pequeno.nro" sistema x.nro)"
confere "GET em /api/enviar → 405" 405 "$(c -b "$J" "$E?d=homebrew&n=x.nro")"

# Conexão cortada no meio: manda o cabeçalho de 10 MB, 3 MB de dados e fecha.
python3 - "$U" "$(grep rht "$J" | awk '{print $7}')" <<'PY2'
import socket, sys, time
host, porta = sys.argv[1].split('//')[1].split(':')
s = socket.create_connection((host, int(porta)))
s.sendall(b'PUT /api/enviar?d=jogos&n=cortado.nsp HTTP/1.1\r\nHost: x\r\nCookie: rht=%s\r\n'
          b'Content-Length: 10485760\r\n\r\n' % sys.argv[2].encode())
s.sendall(b'\0' * (3 * 1024 * 1024))
time.sleep(0.3)
s.close()
PY2
sleep 0.5
confere "cortado: nada ficou"      0 "$(find "$SD/rhpack" -name 'cortado*' | wc -l)"
confere "cortado: erro no log"     sim "$(grep -q 'erro "cortado.nsp": a conexão caiu' "$T/log.txt" && echo sim || echo não)"

# App fechado no meio de um envio: manda 1 MB e fica parado até o servidor parar.
python3 - "$U" "$(grep rht "$J" | awk '{print $7}')" <<'PY2' &
import socket, sys, time
host, porta = sys.argv[1].split('//')[1].split(':')
s = socket.create_connection((host, int(porta)))
s.sendall(b'PUT /api/enviar?d=jogos&n=parado.nsp HTTP/1.1\r\nHost: x\r\nCookie: rht=%s\r\n'
          b'Content-Length: 10485760\r\n\r\n' % sys.argv[2].encode())
s.sendall(b'\0' * (1024 * 1024))
time.sleep(30)
PY2
PARADO=$!
sleep 0.5
confere "parado: .rht-parcial existe durante o envio" 1 "$(find "$SD/rhpack" -name 'parado.nsp.rht-parcial' | wc -l)"
touch "$T/parar"   # como apertar + no console
wait $PID
kill $PARADO 2>/dev/null || true
confere "parado: apagado ao fechar o app" 0 "$(find "$SD/rhpack" -name 'parado*' | wc -l)"
confere "parado: motivo no log"    sim "$(grep -q 'erro "parado.nsp": o RH Transfer foi fechado' "$T/log.txt" && echo sim || echo não)"
confere "porta liberada ao parar"  sim "$( (echo > /dev/tcp/127.0.0.1/8478) 2>/dev/null && echo não || echo sim)"
echo "--- log ---"; cat "$T/log.txt"
echo "--- sem espaço (RHT_LIVRE=1000) ---"
rm -f "$T/codigo"
RHT_LIVRE=1000 bash -c "cd '$T' && ./teste 60 2>log2.txt" &
PID=$!
pronto
curl -s --noproxy '*' -c "$J" -o /dev/null -d "$(cod)" $U/api/codigo
confere "sem espaço → 507"         507 "$(put "$T/pequeno.nro" homebrew novo.nro)"
confere "mensagem de espaço"       sim "$(grep -q 'Falta espaço no microSD' "$T/resp" && echo sim || echo não)"
touch "$T/parar"
wait $PID

# ---------------------------------------------------------------- acima de 4 GB (etapa 3.6)
# Os limites ficam menores para o teste: "4 GB" = 3 000 000 bytes e partes de 1 000 000 bytes
# (como 0xFFFF0000, não é múltiplo do bloco de 1 MiB: o bloco cai entre duas partes).
export RHT_LIMITE=3000000 RHT_PARTE=1000000
head -c 3500123 /dev/urandom > "$T/grande4.nsp"
head -c 3200000 /dev/urandom > "$T/outro4.nsp"
cp "$T/grande4.nsp" "$T/grande4.nro"
head -c 2999999 /dev/urandom > "$T/limite.nsp"
iniciar() { # log [variáveis...]
  local log=$1; shift
  rm -f "$T/codigo"
  env "$@" bash -c "cd '$T' && ./teste 60 2>$log" &
  PID=$!
  pronto
  curl -s --noproxy '*' -c "$J" -o /dev/null -d "$(cod)" $U/api/codigo
}
ver() { curl -s --noproxy '*' -b "$J" -o "$T/resp" -w '%{http_code}' "$U/api/verificar?d=$1&n=$2&t=$3"; }
juntar() { cat "$1"/[0-9][0-9]; }

echo "--- FAT32 (RHT_FS=fat32) ---"
I="$SD/rhpack/instalar"
mkdir -p "$I/sobra.nsp.rht-parcial" && : > "$I/sobra.nsp.rht-parcial/00"   # pasta de partes interrompida
iniciar log3.txt RHT_FS=fat32
confere "FAT32 registrado no log"     sim "$(grep -q 'microSD: FAT32' "$T/log3.txt" && echo sim || echo não)"
confere "sobra de pasta de partes apagada" sim "$([ ! -e "$I/sobra.nsp.rht-parcial" ] && echo sim || echo não)"
confere "verificar .nsp grande → 200" 200 "$(ver jogos grande4.nsp 3500123)"
confere "verificar diz 4 partes"      sim "$(grep -q '"partes":4' "$T/resp" && echo sim || echo não)"
confere ".nsp grande → 200"           200 "$(put "$T/grande4.nsp" jogos grande4.nsp)"
confere "resposta diz 4 partes"       sim "$(grep -q '"partes":4' "$T/resp" && echo sim || echo não)"
confere "virou pasta com o nome"      sim "$([ -d "$I/grande4.nsp" ] && echo sim || echo não)"
confere "partes 00 a 03"              "00 01 02 03" "$(cd "$I/grande4.nsp" && echo [0-9][0-9])"
confere "tamanho das partes"          "1000000 1000000 1000000 500123" "$(cd "$I/grande4.nsp" && stat -c %s [0-9][0-9] | xargs)"
confere "partes juntas = original"    sim "$(juntar "$I/grande4.nsp" | cmp -s - "$T/grande4.nsp" && echo sim || echo não)"
confere "atributo de concatenação"    sim "$([ -e "$I/grande4.nsp/.rht-concatenacao" ] && echo sim || echo não)"
confere "sem .rht-parcial no fim (FAT32)" 0 "$(find "$SD" -name '*.rht-parcial' | wc -l)"
confere "dividido conta como arquivo (já existe)" '"existe":true' "$(ver jogos grande4.nsp 3500123 >/dev/null; grep -o '"existe":true' "$T/resp")"
confere "dividido sem sub → 409"      409 "$(put "$T/outro4.nsp" jogos grande4.nsp)"
confere "dividido substituído → 200"  200 "$(put "$T/outro4.nsp" jogos grande4.nsp 1)"
confere "substituto: 4 partes novas"  sim "$(juntar "$I/grande4.nsp" | cmp -s - "$T/outro4.nsp" && echo sim || echo não)"
confere ".XCI maiúsculo também divide" 200 "$(put "$T/grande4.nsp" jogos 'Jogo%20B.XCI')"
confere ".XCI em pasta de partes"     sim "$([ -d "$I/Jogo B.XCI" ] && juntar "$I/Jogo B.XCI" | cmp -s - "$T/grande4.nsp" && echo sim || echo não)"
confere "no limite (sem dividir)"     200 "$(put "$T/limite.nsp" jogos limite.nsp)"
confere "no limite: arquivo comum"    sim "$([ -f "$I/limite.nsp" ] && igual "$T/limite.nsp" "$I/limite.nsp")"
confere "verificar .nsz grande → 413" 413 "$(ver jogos grande4.nsz 3500123)"
confere "mensagem do FAT32"           sim "$(grep -q 'Arquivo maior que 4 GB: o microSD em FAT32 não aceita' "$T/resp" && echo sim || echo não)"
confere ".nro grande → 413"           413 "$(put "$T/grande4.nro" homebrew grande4.nro)"
confere "mensagem do FAT32 no envio"  sim "$(grep -q 'Arquivo maior que 4 GB: o microSD em FAT32 não aceita' "$T/resp" && echo sim || echo não)"
confere ".nro grande não gravou"      0 "$(find "$SD/switch" -name 'grande4*' | wc -l)"
# Cortado no meio da 3ª parte: a pasta de partes some inteira.
python3 - "$U" "$(grep rht "$J" | awk '{print $7}')" <<'PY2'
import socket, sys, time
host, porta = sys.argv[1].split('//')[1].split(':')
s = socket.create_connection((host, int(porta)))
s.sendall(b'PUT /api/enviar?d=jogos&n=cortado4.nsp HTTP/1.1\r\nHost: x\r\nCookie: rht=%s\r\n'
          b'Content-Length: 3500123\r\n\r\n' % sys.argv[2].encode())
s.sendall(b'\1' * 2500000)
time.sleep(0.3)
s.close()
PY2
sleep 0.5
confere "dividido cortado: nada ficou" 0 "$(find "$I" -name 'cortado4*' | wc -l)"
touch "$T/parar"
wait $PID
grep 'envio: \(início\|fim\) "grande4' "$T/log3.txt" | head -2

echo "--- exFAT (RHT_FS=exfat) ---"
iniciar log4.txt RHT_FS=exfat
confere "exFAT registrado no log"     sim "$(grep -q 'microSD: exFAT' "$T/log4.txt" && echo sim || echo não)"
confere "exFAT: .nro grande → 200"    200 "$(put "$T/grande4.nro" homebrew grande4.nro)"
confere "exFAT: arquivo comum"        sim "$([ -f "$SD/switch/grande4.nro" ] && igual "$T/grande4.nro" "$SD/switch/grande4.nro")"
confere "exFAT: .nsp grande comum"    200 "$(put "$T/grande4.nsp" jogos exfat.nsp)"
confere "exFAT: .nsp não dividido"    sim "$([ -f "$I/exfat.nsp" ] && grep -q '"partes":0' "$T/resp" && echo sim || echo não)"
touch "$T/parar"
wait $PID

echo "--- não identificado e o Horizon recusa o arquivo comum grande ---"
iniciar log5.txt RHT_FS= RHT_FALHA_COMUM=1
confere "não identificado no log"     sim "$(grep -q 'microSD: não identificado' "$T/log5.txt" && echo sim || echo não)"
confere "conferiu de novo (> 4 GB)"   200 "$(ver jogos x.nsp 3500123)"
confere "log: conferido de novo"      sim "$(grep -q 'conferido de novo' "$T/log5.txt" && echo sim || echo não)"
confere ".nsp: divide mesmo sem saber" 200 "$(put "$T/grande4.nsp" jogos desconhecido.nsp)"
confere "partes juntas = original (2)" sim "$(juntar "$I/desconhecido.nsp" | cmp -s - "$T/grande4.nsp" && echo sim || echo não)"
confere ".nro: tenta, falha, aviso FAT32" 413 "$(put "$T/grande4.nro" homebrew outro4.nro)"
confere "mensagem do FAT32 (2)"       sim "$(grep -q 'microSD em FAT32 não aceita' "$T/resp" && echo sim || echo não)"
touch "$T/parar"
wait $PID

# ---------------------------------------------------------------- Prompt 2 da v0.3 (D3-12 a D3-14)
echo "--- Jogos do RH-Emu, BIOS, nuvem.ini e Pegar do console ---"
unset RHT_LIMITE RHT_PARTE
iniciar log6.txt RHT_FS=exfat
J2="$T/sem-sessao"; : > "$J2"
putc() { # arquivo nome console [sub] → código (destino rhemu)
  curl -s --noproxy '*' -b "$J" -o "$T/resp" -w '%{http_code}' -T "$1" "$E?d=rhemu&n=$2&c=$3&sub=${4:-0}"; }
RJ="$SD/switch/rhemu/jogos"
printf 'NES' > "$T/jogo.nes"; printf 'FILE "a.bin" BINARY' > "$T/disco.cue"; printf 'faixa' > "$T/disco.bin"
printf 'iso' > "$T/disco.iso"; printf 'n64' > "$T/jogo.z64"; printf '3ds' > "$T/jogo.3ds"; printf 'bios' > "$T/scph1001.bin"
confere "GET /api/consoles sem sessão → 401" 401 "$(c $U/api/consoles)"
confere "lista dos consoles (16, do consoles.json)" 16 "$(curl -s --noproxy '*' -b "$J" $U/api/consoles | python3 -I -c 'import json,sys; print(len(json.load(sys.stdin)))')"
confere ".nes sem console: só um aceita → 200" 200 "$(put "$T/jogo.nes" rhemu jogo.nes)"
confere ".nes em switch/rhemu/jogos/nes/" sim "$(igual "$T/jogo.nes" "$RJ/nes/jogo.nes")"
confere ".iso sem console → 400 (PS1, PS2, PSP, DC ou Saturn)" 400 "$(put "$T/disco.iso" rhemu disco.iso)"
confere "a mensagem lista os cinco" sim "$(grep -q 'PlayStation, PlayStation 2, PSP, Dreamcast ou Saturn' "$T/resp" && echo sim || echo não)"
confere "verificar .iso sem console → 400" 400 "$(ver rhemu disco.iso 3)"
confere ".iso para o PS2 → 200" 200 "$(putc "$T/disco.iso" disco.iso ps2)"
confere ".iso em jogos/ps2/" sim "$(igual "$T/disco.iso" "$RJ/ps2/disco.iso")"
confere ".iso para o NES → 415" 415 "$(putc "$T/disco.iso" outro.iso nes)"
confere "console inventado → 415" 415 "$(putc "$T/disco.iso" outro.iso xbox)"
confere ".cue sem console (PS1, DC ou Saturn) → 400" 400 "$(put "$T/disco.cue" rhemu disco.cue)"
confere ".cue para o PS1 → 200" 200 "$(putc "$T/disco.cue" disco.cue ps1)"
confere ".bin sem console → 400 (vai com o .cue)" 400 "$(put "$T/disco.bin" rhemu disco.bin)"
confere "mensagem do .bin" sim "$(grep -q 'vai junto com o .cue' "$T/resp" && echo sim || echo não)"
confere ".bin com o console do .cue → 200" 200 "$(putc "$T/disco.bin" disco.bin ps1)"
confere ".cue e .bin juntos em jogos/ps1/" sim "$(cmp -s "$T/disco.cue" "$RJ/ps1/disco.cue" && cmp -s "$T/disco.bin" "$RJ/ps1/disco.bin" && echo sim || echo não)"
confere ".bin para o PSP (sem .cue) → 415" 415 "$(putc "$T/disco.bin" x.bin psp)"
confere "(em breve) 3DS: verificar avisa" sim "$(ver rhemu jogo.3ds 3 >/dev/null; grep -q '"aviso":"Nintendo 3DS ainda não abre no RH-Emu (em breve)' "$T/resp" && echo sim || echo não)"
confere "(em breve) 3DS: o arquivo vai → 200" 200 "$(put "$T/jogo.3ds" rhemu jogo.3ds)"
confere "(em breve) em jogos/3ds/" sim "$(igual "$T/jogo.3ds" "$RJ/3ds/jogo.3ds")"
# O 3DS é o exemplo de console "(em breve)": fica assim até a v0.4.
confere "Saturn (.cue) → 200 com c=saturn" 200 "$(putc "$T/disco.cue" sat.cue saturn)"
confere "extensão que nenhum console abre → 415" 415 "$(put "$T/jogo.nes" rhemu jogo.xyz)"
confere "BIOS → 200" 200 "$(put "$T/scph1001.bin" bios scph1001.bin)"
confere "BIOS em switch/rhemu/bios/, igual ao enviado" sim "$(igual "$T/scph1001.bin" "$SD/switch/rhemu/bios/scph1001.bin")"
confere "BIOS .nes recusada → 415" 415 "$(put "$T/jogo.nes" bios x.nes)"

# nuvem.ini: o conteúdo nunca vai para o log; nome do .json do Google (com o ID) também não.
# Valores falsos montados aqui, em pedaços: um ID e uma chave inteiros nunca ficam escritos no repositório (D3-16).
FIM=".apps.google""usercontent.com" PRE="GOC""SPX-"
ID="123456789012-abcdefghijklmnopqrstuvwxyz1234$FIM"
SEG="${PRE}AbCdEfGhIjKlMnOpQrStUvWxYz12"
GJ="$T/client_secret_$ID.json"
printf '{"installed":{"client_id":"%s","project_id":"rhos","auth_uri":"https://accounts.google.com/o/oauth2/auth","client_secret":"%s","redirect_uris":["http://localhost"]}}' "$ID" "$SEG" > "$GJ"
printf 'identificador=%s\nsegredo=%strocado-1234567890\n' "$ID" "$PRE" > "$T/nuvem.ini"
printf 'identificador=xyz\nsegredo=%s\n' "$SEG" > "$T/ruim.ini"
NU="$SD/switch/rhemu/nuvem.ini"
printf '; modelo do RH-Emu\nidentificador=\nsegredo=\n' > "$NU"   # o modelo vazio que o RH-Emu cria
confere "nuvem: ID errado → 422" 422 "$(put "$T/ruim.ini" nuvem ruim.ini)"
confere "nuvem: o modelo vazio ficou" sim "$(grep -q '^identificador=$' "$NU" && echo sim || echo não)"
confere "nuvem: .json do Google sobre o modelo vazio → 200" 200 "$(put "$GJ" nuvem "$(basename "$GJ")")"
confere "nuvem: resposta com os 6 últimos do ID" sim "$(grep -q '"final":"yz1234"' "$T/resp" && echo sim || echo não)"
confere "nuvem: as duas linhas gravadas" sim "$(grep -qx "identificador=$ID" "$NU" && grep -qx "segredo=$SEG" "$NU" && echo sim || echo não)"
confere "nuvem: já configurado → 409" 409 "$(put "$T/nuvem.ini" nuvem nuvem.ini)"
confere "nuvem: verificar diz que já existe" '"existe":true' "$(ver nuvem nuvem.ini 100 >/dev/null; grep -o '"existe":true' "$T/resp")"
confere "nuvem: 409 não trocou" sim "$(grep -qx "segredo=$SEG" "$NU" && echo sim || echo não)"
confere "nuvem: trocar com sub=1 → 200" 200 "$(put "$T/nuvem.ini" nuvem nuvem.ini 1)"
confere "nuvem: trocado" sim "$(grep -qx "segredo=${PRE}trocado-1234567890" "$NU" && echo sim || echo não)"
confere "nuvem: grande demais → 413" 413 "$(head -c 20000 /dev/zero | tr '\0' a > "$T/g.ini"; put "$T/g.ini" nuvem g.ini 1)"
confere "nuvem: sem .novo nem .antigo" 0 "$(ls "$SD/switch/rhemu" | grep -c 'nuvem.ini\.')"

# Pegar do console: só a lista fixa, nunca o nuvem.ini nem as contas.
mkdir -p "$SD/rhpack/logs" "$SD/rhpack/relatorio" "$SD/atmosphere/crash_reports/dumps" "$SD/atmosphere/fatal_errors" \
  "$SD/switch/rhemu/nuvem" "$SD/switch/rhemu/conquistas"
printf 'log do emu\n' > "$SD/switch/rhemu/log.txt"; printf 'anterior\n' > "$SD/switch/rhemu/log-anterior.txt"
printf 'cmp\n' > "$SD/switch/rhemu/comparacao-jogo.txt"; printf 'rhboot\n' > "$SD/rhpack/logs/rhboot-emunand.txt"
printf 'medidas\n' > "$SD/switch/rhemu/medidas.txt"; printf 'velocidade\n' > "$SD/switch/rhemu/teste-velocidade.txt"
printf 'som\n' > "$SD/switch/rhemu/teste-som.txt"; head -c $((2*1024*1024)) /dev/urandom > "$SD/switch/rhemu/teste-som.wav"
printf 'rel\n' > "$SD/rhpack/relatorio/relatorio-2026-12-24-1030.txt"
printf 'crash\n' > "$SD/atmosphere/crash_reports/01234_0100000000001000.log"
printf 'dump' > "$SD/atmosphere/crash_reports/dumps/x.log"
printf 'fatal' > "$SD/atmosphere/fatal_errors/report_0123.bin"
printf 'token' > "$SD/switch/rhemu/nuvem/conta.txt"; printf 'token' > "$SD/switch/rhemu/conquistas/conta.txt"
printf 'x' > "$SD/switch/rhemu/rhemu.ini"
mkdir -p "$SD/switch/rh-launcher" "$SD/switch/rhsetup"
printf 'launcher\n' > "$SD/switch/rh-launcher/log.txt"; printf 'setup\n' > "$SD/switch/rhsetup/log.txt"
printf 'x' > "$SD/switch/rh-launcher/updater.ini"; printf 'x' > "$SD/switch/rhsetup/estado.ini"
head -c $((9*1024*1024)) /dev/zero > "$SD/rhpack/relatorio/relatorio-grande.txt"
L="$(curl -s --noproxy '*' -b "$J" $U/api/arquivos)"
confere "arquivos sem sessão → 401" 401 "$(c $U/api/arquivos)"
lista_tem() { echo "$L" | python3 -I -c 'import json,sys; a=[x["a"] for x in json.load(sys.stdin)["arquivos"]]; print("sim" if sys.argv[1] in a else "não")' "$1"; }
for a in switch/rhemu/log.txt switch/rhemu/log-anterior.txt switch/rhemu/comparacao-jogo.txt rhpack/logs/rhboot-emunand.txt \
         rhpack/relatorio/relatorio-2026-12-24-1030.txt atmosphere/crash_reports/01234_0100000000001000.log \
         atmosphere/fatal_errors/report_0123.bin switch/rh-launcher/log.txt switch/rhsetup/log.txt \
         switch/rhemu/medidas.txt switch/rhemu/teste-velocidade.txt \
         switch/rhemu/teste-som.txt switch/rhemu/teste-som.wav; do
  confere "lista tem $a" sim "$(lista_tem $a)"
done
for a in switch/rhemu/nuvem.ini switch/rhemu/nuvem/conta.txt switch/rhemu/conquistas/conta.txt switch/rhemu/rhemu.ini \
         atmosphere/crash_reports/dumps/x.log switch/rhemu/bios/scph1001.bin rhpack/relatorio/relatorio-grande.txt \
         switch/rh-launcher/updater.ini switch/rhsetup/estado.ini; do
  confere "lista NÃO tem $a" não "$(lista_tem $a)"
done
b() { curl -s --noproxy '*' -b "$J" -o "$T/baixado" -D "$T/cab" -w '%{http_code}' "$U/api/baixar?a=$1"; }
confere "baixar log.txt → 200" 200 "$(b switch/rhemu/log.txt)"
confere "baixado igual" sim "$(igual "$SD/switch/rhemu/log.txt" "$T/baixado")"
confere "nome do download rhemu-log.txt" sim "$(grep -qi 'filename="rhemu-log.txt"' "$T/cab" && echo sim || echo não)"
confere "baixar medidas.txt → 200" 200 "$(b switch/rhemu/medidas.txt)"
confere "nome do download rhemu-medidas.txt" sim "$(grep -qi 'filename="rhemu-medidas.txt"' "$T/cab" && echo sim || echo não)"
confere "baixar teste-som.wav → 200" 200 "$(b switch/rhemu/teste-som.wav)"
confere "teste-som.wav baixado igual" sim "$(igual "$SD/switch/rhemu/teste-som.wav" "$T/baixado")"
confere "nome do download rhemu-teste-som.wav" sim "$(grep -qi 'filename="rhemu-teste-som.wav"' "$T/cab" && echo sim || echo não)"
confere "baixar log do RH Setup → 200" 200 "$(b switch/rhsetup/log.txt)"
confere "nome do download rhsetup-log.txt" sim "$(grep -qi 'filename="rhsetup-log.txt"' "$T/cab" && echo sim || echo não)"
confere "baixar relatório → 200" 200 "$(b rhpack/relatorio/relatorio-2026-12-24-1030.txt)"
confere "baixar fatal .bin → 200" 200 "$(b atmosphere/fatal_errors/report_0123.bin)"
for a in switch/rhemu/nuvem.ini switch%2Frhemu%2Fnuvem.ini switch/rhemu/nuvem/conta.txt switch/rhemu/conquistas/conta.txt \
         switch/rhemu/rhemu.ini switch/rhemu/bios/scph1001.bin atmosphere/crash_reports/dumps/x.log \
         switch/rhemu/../rhemu/nuvem.ini rhpack/logs/../../switch/rhemu/nuvem.ini /switch/rhemu/log.txt \
         rhpack/relatorio/relatorio-grande.txt rhpack/relatorio/nao-existe.txt; do
  confere "baixar $a → 404" 404 "$(b "$a")"
done
confere "baixar sem sessão → 401" 401 "$(c "$U/api/baixar?a=switch/rhemu/log.txt")"
touch "$T/parar"
wait $PID
for l in "$T"/log*.txt; do
  confere "sem o ID nem a chave em $(basename "$l")" 0 "$(grep -c -e "$ID" -e "$SEG" -e 'abcdefghijklmnopqrstuvwxyz' -e "$PRE" "$l" || true)"
done
confere "log da nuvem com os 6 últimos" sim "$(grep -q 'nuvem.ini gravado em /switch/rhemu/nuvem.ini (ID terminando em yz1234)' "$T/log6.txt" && echo sim || echo não)"
confere "log do pegar" sim "$(grep -q 'pegar: switch/rhemu/log.txt (11 B) baixado' "$T/log6.txt" && echo sim || echo não)"
exit $falhas
