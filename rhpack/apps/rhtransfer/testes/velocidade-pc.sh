#!/usr/bin/env bash
# Teste de velocidade do RH Transfer no PC (Prompt T, D43-20): manda um arquivo de 300 MB por localhost
# para o servidor compilado com -DRHT_TESTE_PC, com
#   - o cartão de mentira lento: cada gravação espera como um microSD de RHT_CARTAO_MBS MB/s (padrão 25);
#   - a "rede" do tamanho de um Wi-Fi: o cliente manda no máximo REDE_MBS MB/s (padrão 20), com buffers de
#     envio e de recepção pequenos como os do Switch (o tempo em que o servidor não lê não volta).
# Mostra os MB/s de cada modo (a linha "medição" do registro: rede, cartão e tempo parado) e confere o arquivo.
# Modos: MODOS="nome:VAR=valor,VAR=valor nome2:..." (padrão: só o atual).
# Uso: testes/velocidade-pc.sh [MB]   (porta 8478)
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
MB="${1:-300}"
REDE_MBS="${REDE_MBS:-20}"
export RHT_CARTAO_MBS="${RHT_CARTAO_MBS:-25}"
export RHT_RCVBUF="${RHT_RCVBUF:-262144}"   # o tcp_rx_buf_size antigo do Switch (256 KiB)
MODOS="${MODOS:-atual:}"

. "$APP/testes/montar-servidor-pc.sh"

SD="$T/sd"
mkdir -p "$SD"
export RHT_SD="$SD" RHT_FS=exfat
U=http://127.0.0.1:8478
pronto() {
  for _ in $(seq 100); do
    [ -s "$T/codigo" ] && (echo > /dev/tcp/127.0.0.1/8478) 2>/dev/null && return
    sleep 0.1
  done
  echo "o servidor não abriu em 10 s"; exit 1
}

echo "Arquivo de $MB MB; rede de no máximo $REDE_MBS MB/s; cartão de $RHT_CARTAO_MBS MB/s; buffer de recepção $RHT_RCVBUF bytes"
falhas=0
resultado=""
for modo in $MODOS; do
  nome="${modo%%:*}"; vars="${modo#*:}"
  rm -f "$T/codigo"
  # shellcheck disable=SC2086
  env ${vars//,/ } bash -c "cd '$T' && ./teste 600 2>log-$nome.txt" &
  PID=$!
  pronto
  J="$T/cookies"
  curl -s --noproxy '*' -c "$J" -o /dev/null -d "$(cat "$T/codigo")" $U/api/codigo
  SESSAO="$(grep rht "$J" | awk '{print $7}')"
  saida="$(python3 -I - "$MB" "$REDE_MBS" "$SESSAO" <<'PY'
import hashlib, os, socket, sys, time
mb, rede, sessao = int(sys.argv[1]), float(sys.argv[2]), sys.argv[3]
total = mb * 1024 * 1024
bloco = os.urandom(1024 * 1024)
s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 65536)   # um enlace, não um buffer de vários MB
s.connect(('127.0.0.1', 8478))
s.sendall(b'PUT /api/enviar?d=jogos&n=velocidade.nsp&sub=1 HTTP/1.1\r\nHost: x\r\nCookie: rht=%s\r\n'
          b'Content-Length: %d\r\n\r\n' % (sessao.encode(), total))
h = hashlib.sha256()
pedaco = 64 * 1024
t0 = time.monotonic()
prox = t0
foi = 0
while foi < total:
    for i in range(0, len(bloco), pedaco):
        p = bloco[i:i + pedaco]
        agora = time.monotonic()
        if agora < prox:
            time.sleep(prox - agora)
        else:
            prox = agora   # o tempo em que o servidor não leu não vira crédito (como no Wi-Fi)
        s.sendall(p)
        prox += len(p) / (rede * 1024 * 1024)
    h.update(bloco)
    foi += len(bloco)
resp = b''
while True:
    r = s.recv(4096)
    if not r:
        break
    resp += r
seg = time.monotonic() - t0
print('%.1f %.1f %s %s' % (seg, mb / seg, h.hexdigest(), b'"ok":true' in resp))
PY
)"
  read -r seg mbs hash ok <<< "$saida"
  touch "$T/parar"; wait $PID
  gravado="$(sha256sum "$SD/rhpack/instalar/velocidade.nsp" | cut -d' ' -f1)"
  rm -f "$SD/rhpack/instalar/velocidade.nsp"
  med="$(grep -o 'medição .*' "$T/log-$nome.txt" | tail -1)"
  if [ "$ok" = True ] && [ "$hash" = "$gravado" ]; then conf=ok; else conf=FALHA; falhas=$((falhas+1)); fi
  echo "$conf    $nome${vars:+ ($vars)}: $MB MB em $seg s = $mbs MB/s (arquivo igual: $([ "$hash" = "$gravado" ] && echo sim || echo não))"
  echo "      $med"
  resultado="$resultado $nome=$mbs"
done
echo "RESULTADO:$resultado"
[ -z "${MINIMO_GANHO:-}" ] || python3 -I - "$resultado" "$MINIMO_GANHO" <<'PY' || falhas=$((falhas+1))
import sys
r = dict(x.split('=') for x in sys.argv[1].split())
antes, depois, minimo = float(r['antes']), float(r['depois']), float(sys.argv[2])
print('ganho: %.2fx (mínimo %.2fx)' % (depois / antes, minimo))
sys.exit(0 if depois / antes >= minimo else 1)
PY
exit $falhas
