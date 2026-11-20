#!/usr/bin/env bash
# Testa rhos-cage, rhos-sessao e rhos-crescer (image/files/usr/libexec/rhos) com programas falsos.
# RHOS_BIN_CAGE / RHOS_BIN_SESSAO / RHOS_BIN_CRESCER: testa outra implementação (o rhos em Rust, por
# links com esses nomes).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
L="$ROOT/image/files/usr/libexec/rhos"
CAGE_BIN="${RHOS_BIN_CAGE:-$L/rhos-cage}"
SESSAO_BIN="${RHOS_BIN_SESSAO:-$L/rhos-sessao}"
CRESCER_BIN="${RHOS_BIN_CRESCER:-$L/rhos-crescer}"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
falso() { printf '#!/bin/sh\n%s\n' "$2" > "$T/$1"; chmod +x "$T/$1"; }
unset WLR_RENDERER

# ---------------------------------------------------------------- rhos-cage
# cage falso: anota as opções e o renderizador, avança o relógio (cage-dura) e sai com cage-rc
# shellcheck disable=SC2016 # expande dentro do cage falso
falso cage 'echo "$* | ${WLR_RENDERER:-}" > "$T/cage.log"
d="$(cat "$T/cage-dura" 2>/dev/null || echo 0)"; echo "$(( $(cut -d. -f1 "$T/uptime") + d )).00 1.00" > "$T/uptime"
exit "$(cat "$T/cage-rc" 2>/dev/null || echo 1)"'
sed -i "s|\$T|$T|g" "$T/cage"
export RHOS_CAGE="$T/cage" RHOS_SESSAO_DIR="$T/sessao" RHOS_ETC="$T/etc" RHOS_UPTIME="$T/uptime" RHOS_SESSAO_BIN=/x/rhos-sessao
mkdir -p "$T/sessao" "$T/etc"
cage() { echo "100.50 1.00" > "$T/uptime"; set +e; "$CAGE_BIN" 2>"$T/cage.err"; rc=$?; set -e; }

cage
check "cage 1ª vez: opções do kiosk"              "-s -d -m last -- /x/rhos-sessao | " "$(cat "$T/cage.log")"
check "cage 1ª vez: queda rápida conta"           1   "$(cat "$T/sessao/falhas")"
check "cage: código de saída do cage"             1   "$rc"
cage
check "cage 2ª vez: log detalhado (-D)"           "-s -d -m last -D -- /x/rhos-sessao | " "$(cat "$T/cage.log")"
check "cage 2ª vez: conta 2"                      2   "$(cat "$T/sessao/falhas")"
cage
check "cage 3ª vez: renderizador por software"    "-s -d -m last -D -- /x/rhos-sessao | pixman" "$(cat "$T/cage.log")"
grep -q "usando o renderizador por software" "$T/cage.err" && a=sim || a=não
check "cage 3ª vez: avisa no journal"             sim "$a"
echo 40 > "$T/cage-dura"; echo 0 > "$T/cage-rc"; cage
check "cage de pé por 40 s: zera a contagem"      0   "$(cat "$T/sessao/falhas")"
check "cage de pé: sai com 0"                     0   "$rc"
grep -q "saiu com 0 depois de 40s" "$T/cage.err" && a=sim || a=não
check "cage: duração no journal"                  sim "$a"
rm -f "$T/cage-dura"; echo 3 > "$T/cage-rc"; echo lixo > "$T/sessao/falhas"; cage
check "cage: contagem inválida vale 0"            1   "$(cat "$T/sessao/falhas")"
check "cage: repassa o código 3"                  3   "$rc"
echo 0 > "$T/sessao/falhas"; : > "$T/etc/sessao-software"; cage
check "cage: software forçado pela marca"         "-s -d -m last -- /x/rhos-sessao | pixman" "$(cat "$T/cage.log")"
rm -f "$T/etc/sessao-software"; rm -rf "$T/sessao"; mkdir -p "$T/xdg"; XDG_RUNTIME_DIR="$T/xdg" cage
check "cage: sem /run/rhos/sessao usa o XDG"      1   "$(cat "$T/xdg/falhas")"
unset RHOS_CAGE RHOS_SESSAO_DIR RHOS_UPTIME RHOS_SESSAO_BIN

# ---------------------------------------------------------------- rhos-sessao
falso wlr-randr "if [ \$# -eq 0 ]; then printf 'DSI-1 \"Panel\"\n  Enabled: yes\nDP-1 \"TV\"\n  Enabled: yes\n'; else echo \"\$*\" >> $T/randr.log; fi"
falso systemctl "echo \"\$*\" >> $T/systemctl.log; exit \$(cat $T/systemctl-rc 2>/dev/null || echo 0)"
falso dbus-up "echo \"\$*\" >> $T/dbus.log"
falso rhos-ui "echo ui >> $T/ui.log"
export RHOS_WLR_RANDR="$T/wlr-randr" RHOS_SYSTEMCTL="$T/systemctl" RHOS_DBUS_UPDATE="$T/dbus-up" RHOS_UI="$T/rhos-ui"
sessao() { rm -f "$T"/randr.log "$T"/systemctl.log "$T"/dbus.log "$T"/ui.log; set +e; "$SESSAO_BIN" 2>"$T/sessao.err"; rc=$?; set -e; }

sessao
check "sessao: gira só o painel DSI (90)"         "--output DSI-1 --transform 90" "$(cat "$T/randr.log")"
check "sessao: ambiente para o systemd do usuário" "--user import-environment WAYLAND_DISPLAY DISPLAY XDG_RUNTIME_DIR XDG_SESSION_TYPE" "$(cat "$T/systemctl.log")"
check "sessao: ambiente para o D-Bus"             "--systemd WAYLAND_DISPLAY DISPLAY XDG_SESSION_TYPE" "$(cat "$T/dbus.log")"
check "sessao: abre a rhos-ui"                    ui  "$(cat "$T/ui.log")"
check "sessao: sai como a rhos-ui"                0   "$rc"
echo 'RHOS_GIRO=270' > "$T/etc/sessao.conf"; sessao
check "sessao: giro do sessao.conf"               "--output DSI-1 --transform 270" "$(cat "$T/randr.log")"
rm -f "$T/etc/sessao.conf"; echo 1 > "$T/systemctl-rc"; sessao
grep -q "não exportei o ambiente" "$T/sessao.err" && a=sim || a=não
check "sessao: avisa se o systemctl falhar"       sim "$a"
check "sessao: abre a rhos-ui mesmo assim"        ui  "$(cat "$T/ui.log")"
rm -f "$T/systemctl-rc"; RHOS_WLR_RANDR="$T/nao-existe" sessao
check "sessao: sem wlr-randr ainda abre a UI"     ui  "$(cat "$T/ui.log")"
unset RHOS_WLR_RANDR RHOS_SYSTEMCTL RHOS_DBUS_UPDATE RHOS_UI RHOS_ETC

# ---------------------------------------------------------------- rhos-crescer
falso findmnt "case \"\$3\" in /sysroot) [ -s $T/fm-sysroot ] && cat $T/fm-sysroot || exit 1 ;; /) cat $T/fm-raiz ;; esac"
falso resize2fs "echo \"\$*\" >> $T/resize.log; exit \$(cat $T/resize-rc 2>/dev/null || echo 0)"
export RHOS_VAR="$T/var" RHOS_FINDMNT="$T/findmnt" RHOS_RESIZE2FS="$T/resize2fs"
crescer() { rm -f "$T/resize.log"; set +e; "$CRESCER_BIN" >"$T/crescer.out" 2>"$T/crescer.err"; rc=$?; set -e; }

echo /dev/mmcblk0p2 > "$T/fm-sysroot"; echo composefs > "$T/fm-raiz"; crescer
check "crescer: aumenta o dispositivo do /sysroot" /dev/mmcblk0p2 "$(cat "$T/resize.log")"
[ -s "$T/var/raiz-crescida" ] && a=sim || a=não
check "crescer: grava a marca"                    sim "$a"
check "crescer: sai com 0"                        0   "$rc"
crescer
[ -e "$T/resize.log" ] && a=sim || a=não
check "crescer: com a marca não faz nada"         não "$a"
rm -rf "${T:?}/var"; : > "$T/fm-sysroot"; echo /dev/mmcblk0p9 > "$T/fm-raiz"; crescer
check "crescer: sem /sysroot usa a raiz"          /dev/mmcblk0p9 "$(cat "$T/resize.log")"
rm -rf "${T:?}/var"; echo composefs > "$T/fm-raiz"; crescer
[ -e "$T/resize.log" ] && a=sim || a=não
check "crescer: raiz que não é disco não mexe"    não "$a"
check "crescer: e não é erro"                     0   "$rc"
[ -e "$T/var/raiz-crescida" ] && a=sim || a=não
check "crescer: nem grava a marca"                não "$a"
echo /dev/mmcblk0p2 > "$T/fm-sysroot"; echo 1 > "$T/resize-rc"; crescer
[ "$rc" -ne 0 ] && a=erro || a=ok
check "crescer: resize2fs que falha é erro"       erro "$a"
[ -e "$T/var/raiz-crescida" ] && a=sim || a=não
check "crescer: sem marca (tenta no próximo boot)" não "$a"

exit $fail
