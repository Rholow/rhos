#!/usr/bin/env bash
# RhOS (PC de build): qemu-user aarch64 9.2.1 no lugar do 8.2 do Ubuntu 24.04, para montar a imagem bootc.
# O 8.2 não implementa a chamada openat2 (syscall 437), que o bootc usa: "bootc container lint" falha com
# ENOSYS e o "bootc install" (image/sd.sh) pode falhar do mesmo jeito.
#
#   sudo tools/build-host/qemu-aarch64-novo.sh            # baixa (pacotes oficiais do Ubuntu, SHA-256), instala e registra
#   sudo tools/build-host/qemu-aarch64-novo.sh --desfazer # volta ao qemu do sistema
#
# Instala em /usr/local/lib/rhos-qemu e registra por /etc/binfmt.d/qemu-aarch64.conf (vale também depois de
# reiniciar o WSL, por cima do /usr/lib/binfmt.d do pacote). Não mexe nos arquivos do pacote qemu-user-static.
# Não rode com um "podman build" aarch64 em andamento (troca o intérprete dos processos novos).
set -euo pipefail
VER="9.2.1+ds-1ubuntu5.2"
BASE="https://archive.ubuntu.com/ubuntu/pool/universe/q/qemu"
DEB="qemu-user_${VER}_amd64.deb"
SHA="8890604ef0670330305679a86454f7b39b9108bbadbeee985942c59b776c00ca"
DIR=/usr/local/lib/rhos-qemu
CONF=/etc/binfmt.d/qemu-aarch64.conf
[ "$(id -u)" = 0 ] || { echo "precisa de root" >&2; exit 1; }
REG=/proc/sys/fs/binfmt_misc
registrar() { # interpretador
  [ -e "$REG/qemu-aarch64" ] && echo -1 > "$REG/qemu-aarch64"
  printf ':qemu-aarch64:M::\\x7f\\x45\\x4c\\x46\\x02\\x01\\x01\\x00\\x00\\x00\\x00\\x00\\x00\\x00\\x00\\x00\\x02\\x00\\xb7\\x00:\\xff\\xff\\xff\\xff\\xff\\xff\\xff\\x00\\xff\\xff\\xff\\xff\\xff\\xff\\xff\\xff\\xfe\\xff\\xff\\xff:%s:OPF\n' "$1" > "$2"
}
if [ "${1:-}" = --desfazer ]; then
  rm -f "$CONF"; rm -rf "$DIR"
  systemctl restart systemd-binfmt 2>/dev/null || true
  grep interpreter "$REG/qemu-aarch64"; exit 0
fi
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
curl -fsSL --proto '=https' -o "$t/$DEB" "$BASE/$DEB"
echo "$SHA  $t/$DEB" | sha256sum -c --quiet -
dpkg-deb -x "$t/$DEB" "$t/x"
install -D -m 755 "$t/x/usr/bin/qemu-aarch64" "$DIR/qemu-aarch64"
# o nome terminado em -binfmt-P faz o qemu preservar o argv[0] (flag P do binfmt), como o do pacote
ln -sfn qemu-aarch64 "$DIR/aarch64-binfmt-P"
registrar "$DIR/aarch64-binfmt-P" "$CONF"
cat "$CONF" > "$REG/register"
grep -E "interpreter|flags" "$REG/qemu-aarch64"
"$DIR/qemu-aarch64" --version | head -1
