#!/usr/bin/env bash
# RhOS: monta o pacote de instalação para o Windows (pedido do dono, 20/11/2026: instalador .exe como o
# antigo, para gravar o cartão sem depender do PC de build). Saída, numa pasta do Windows:
#
#   RhOS_<versão>/
#     Instalar RhOS.exe        (tools/instalador, Rust, pede administrador)
#     LEIA-ME.txt
#     dados/raiz.ext4 (+ .sha256)   o sistema (image/sd.sh)
#     dados/fat/                    boot do RhOS (bootloader\ini\RhOS-B.ini, switchroot\rhos-b\)
#     dados/hekate/                 Hekate (bootloader\, hekate_ctcaer_*.bin, payload.bin; GPL-2.0)
#     dados/VERSAO
#
#   image/pacote.sh [versão]      # padrão: 3.0-AAAAMMDD-<commit>
# Variáveis: DESTINO (padrão /mnt/c/SGO_Work/release), HEKATE (pasta com bootloader\ e hekate_ctcaer_*.bin).
# Requer: image/sd.sh já rodado (build/sd) e o instalador compilado para Windows
#   (cd tools/instalador && cargo build --release --target x86_64-pc-windows-gnu).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SD="$ROOT/build/sd"
EXE="$ROOT/tools/instalador/target/x86_64-pc-windows-gnu/release/instalar-rhos.exe"
HEKATE="${HEKATE:-/mnt/c/SGO_Work/backup_cartao_2026-11-19}"
DESTINO="${DESTINO:-/mnt/c/SGO_Work/release}"
VERSAO="${1:-3.0-$(date +%Y%m%d)-$(git -C "$ROOT" rev-parse --short HEAD)}"
die() { echo "pacote: $*" >&2; exit 1; }

[ -s "$SD/raiz.ext4" ] && [ -s "$SD/raiz.ext4.sha256" ] || die "falta build/sd (rode image/sd.sh)"
[ -s "$SD/fat/switchroot/rhos-b/bl33.bin" ] || die "falta build/sd/fat"
[ -s "$EXE" ] || die "falta o instalador ($EXE)"
[ -e "$HEKATE/bootloader/sys/l4t" ] || die "pasta do Hekate sem bootloader/sys/l4t: $HEKATE"
ls "$HEKATE"/hekate_ctcaer_*.bin >/dev/null 2>&1 || die "falta hekate_ctcaer_*.bin em $HEKATE"

P="$DESTINO/RhOS_$VERSAO"
rm -rf "$P"; mkdir -p "$P/dados/hekate"
cp "$EXE" "$P/Instalar RhOS.exe"
echo "pacote: copiando o sistema ($(du -h --apparent-size "$SD/raiz.ext4" | cut -f1))..."
cp "$SD/raiz.ext4" "$SD/raiz.ext4.sha256" "$P/dados/"
cp -r "$SD/fat" "$P/dados/fat"
cp -r "$HEKATE/bootloader" "$P/dados/hekate/"
rm -f "$P/dados/hekate/bootloader/ini/RhOS.ini"   # entrada da 2.x
cp "$HEKATE"/hekate_ctcaer_*.bin "$P/dados/hekate/"
[ -s "$HEKATE/payload.bin" ] && cp "$HEKATE/payload.bin" "$P/dados/hekate/"
echo "$VERSAO" > "$P/dados/VERSAO"
# confere a cópia do sistema antes de entregar
( cd "$P/dados" && sha256sum -c raiz.ext4.sha256 >/dev/null ) || die "a cópia de raiz.ext4 não confere"
cat > "$P/LEIA-ME.txt" <<EOF
RhOS $VERSAO para o Nintendo Switch OLED (trilha B)

1. Conecte o microSD no PC (leitor USB/SD).
2. Abra "Instalar RhOS.exe" (o Windows pede permissão de administrador).
3. Escolha o cartão, marque "Entendi" e clique em "Instalar o RhOS".
   ATENÇÃO: tudo no cartão é apagado (o Hekate vem junto e é instalado de novo).
4. Espere a gravação e a conferência (uns 20 a 40 minutos). No fim aparece "instalado e conferido".
5. Ejete o cartão, coloque no Switch e inicie pelo Hekate (entrada RhOS-B).

Para instalar apps Android: copie os arquivos .apk para a pasta rhos\apks do cartão.
O instalador nunca mexe na memória interna (NAND) do Switch.
EOF
# linhas do LEIA-ME com fim de linha do Windows
sed -i 's/$/\r/' "$P/LEIA-ME.txt"
echo "pacote: pronto em $P ($(du -sh "$P" | cut -f1))"
