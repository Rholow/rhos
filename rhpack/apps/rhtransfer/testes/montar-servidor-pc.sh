# Usado por servidor-pc.sh e velocidade-pc.sh (source): compila o servidor do RH Transfer para o PC em $T/teste.
# Precisa de APP (a pasta do app) e T (uma pasta temporária).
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
