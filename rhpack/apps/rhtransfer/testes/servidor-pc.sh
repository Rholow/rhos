#!/usr/bin/env bash
# Testa o servidor do RH Transfer no PC (Linux), sem o console.
# Compila source/servidor.c com gcc, um log simulado e a página embutida,
# e confere: página, código errado/certo, bloqueio, rota errada e parada.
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
// Roda o servidor por N segundos e escreve o código atual em ./codigo (como a tela faria).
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
  int s = c > 1 ? atoi(v[1]) : 3;
  if (!servidor_iniciar(aleatorio))
    return 1;
  for (int i = 0; i < s * 10; i++) {
    char cod[8];
    servidor_codigo(cod);
    FILE *f = fopen("codigo", "w");
    fputs(cod, f);
    fclose(f);
    usleep(100000);
  }
  servidor_parar();
  return 0;
}
C
cp "$APP/source/servidor.c" "$APP/source/servidor.h" "$APP/source/config.h" "$T/"
gcc -Wall -Wextra -O2 -DRHT_TESTE_PC -I"$T" -o "$T/teste" "$T/servidor.c" "$T/teste.c" -lpthread

(cd "$T" && ./teste "${1:-6}" 2>log.txt) &
PID=$!
sleep 0.5
U=http://127.0.0.1:8478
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
wait $PID
confere "porta liberada ao parar"  sim "$( (echo > /dev/tcp/127.0.0.1/8478) 2>/dev/null && echo não || echo sim)"
echo "--- log ---"; cat "$T/log.txt"
exit $falhas
