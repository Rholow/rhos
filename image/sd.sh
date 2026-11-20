#!/usr/bin/env bash
# RhOS (trilha B): prepara o conteúdo do microSD a partir da imagem bootc e dos arquivos de boot.
#
#   sudo image/sd.sh            # saída em build/sd/: fat/ (arquivos da FAT32) + raiz.ext4 (partição 2)
#
# Layout do cartão (gravado pelo Instalar RhOS.exe no Windows, tools/instalador, ou por dd no Linux):
#   p1 FAT32  "RHOS"      Hekate + bootloader/ini/RhOS-B.ini + switchroot/rhos-b/ (bl31, bl33, boot.scr, oled.dtb)
#   p2 ext4   "RHOS-RAIZ" ostree (bootc), /boot com syslinux.cfg lido pelo sysboot do U-Boot
# O ext4 é criado pequeno (TAMANHO, padrão 11G: com Steam, Proton e Android dentro o sistema ocupa ~8 GB) e cresce até o fim da partição no 1º boot (rhos-crescer).
# Requer: podman com a imagem (image/build.sh), build/boot (image/boot/build-boot.sh), e2fsprogs, root.
# Nada é gravado em disco físico aqui. Rollback: apagar build/sd.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TAG="${TAG:-localhost/rhos:b}"
# 6G: o conteúdo tem ~3,3 GB; o resto do ext4 seria gravado como zeros no cartão (a gravação a ~10 MB/s
# levava ~30 min com 16G). O rhos-crescer ocupa a partição inteira no 1º boot.
TAMANHO="${TAMANHO:-11G}"
OUT="$ROOT/build/sd"
die() { echo "sd: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "precisa de root (sudo)"
[ -d "$ROOT/build/boot/switchroot/rhos-b" ] || die "rode image/boot/build-boot.sh antes"
podman image exists "$TAG" || die "imagem $TAG não existe (image/build.sh)"

rm -rf "$OUT"; mkdir -p "$OUT/fat"
cp -a "$ROOT/build/boot/." "$OUT/fat/"
rm -f "$OUT/fat/SHA256SUMS"

# --- partição 2: ext4 com o ostree ----------------------------------------------------------
# Recursos conservadores: o U-Boot do Switch (base 2019) lê ext4 com extents/64bit, mas não conhece
# metadata_csum_seed nem orphan_file (lição da 2.x: mkfs sem recursos novos).
IMG="$OUT/raiz.ext4"
truncate -s "$TAMANHO" "$IMG"
mkfs.ext4 -q -L RHOS-RAIZ -O ^metadata_csum_seed,^orphan_file,^large_dir -E lazy_itable_init=0,lazy_journal_init=0 "$IMG"
MNT="$(mktemp -d)"
# loop explícito: o "mount -o loop" solta o loop de forma assíncrona e ele ainda gravava no arquivo DEPOIS
# do e2fsck e do sha256 (visto na 1ª gravação: o .sha256 não batia com o arquivo, gravado 0,24 s depois)
LOOP="$(losetup --find --show "$IMG")"
trap 'umount -R "$MNT" 2>/dev/null || true; losetup -d "$LOOP" 2>/dev/null || true; rmdir "$MNT" 2>/dev/null || true' EXIT
mount "$LOOP" "$MNT"
# Implantação feita direto com o ostree (o que o "bootc install to-filesystem" faz por dentro): o bootc
# entra no namespace de montagem do PID 1 (setns), o que falha sob o WSL/qemu (EINVAL). O resultado é a
# mesma implantação ostree de imagem de contêiner, que o "bootc upgrade" reconhece no aparelho.
# Kargs: o "ostree container image deploy" já aplica o /usr/lib/bootc/kargs.d da imagem (conferido: passá-los
# de novo duplicava a linha); aqui só a raiz por LABEL e rw.
KARG_ARGS=(--karg root=LABEL=RHOS-RAIZ --karg rw)
podman run --rm --privileged --security-opt label=disable --arch arm64 \
  -v /var/lib/containers:/var/lib/containers -v "$MNT":/alvo "$TAG" sh -c '
    set -e
    ostree admin init-fs --modern /alvo
    ostree config --repo=/alvo/ostree/repo set sysroot.readonly true
    ostree admin os-init default --sysroot=/alvo
    ostree container image deploy --sysroot /alvo --stateroot default \
      --imgref "ostree-unverified-image:containers-storage:$0" \
      --target-imgref ostree-unverified-registry:ghcr.io/rholow/rhos:b "$@"
  ' "$TAG" "${KARG_ARGS[@]}"

# --- syslinux.cfg para o sysboot do U-Boot (a partir da entrada BLS que o ostree escreveu) ----
# Daqui para a frente o próprio ostree regenera o arquivo a cada bootc upgrade/rollback.
# (o ostree do PC de build pode não existir ou ser de outra versão: usa o da própria imagem)
podman run --rm --arch arm64 -v "$MNT":/alvo "$TAG" sh -c \
  'ostree config --repo=/alvo/ostree/repo set sysroot.bootloader syslinux && ostree config --repo=/alvo/ostree/repo set sysroot.bootprefix true'
ENT="$(ls "$MNT"/boot/loader/entries/*.conf | head -1)"
[ -n "$ENT" ] || die "o ostree não escreveu entrada em /boot/loader/entries"
campo() { sed -n "s/^$1 //p" "$ENT" | head -1; }
LINUX="$(campo linux)"; INITRD="$(campo initrd)"; OPTS="$(campo options)"
case "$LINUX" in /boot/*) ;; *) LINUX="/boot$LINUX"; INITRD="/boot$INITRD" ;; esac
mkdir -p "$MNT/boot/loader"
cat > "$MNT/boot/loader/syslinux.cfg" <<EOF
# gerado por image/sd.sh; o ostree regenera a cada atualização (sysroot.bootloader=syslinux)
DEFAULT rhos
TIMEOUT 0
LABEL rhos
	MENU LABEL RhOS
	KERNEL $LINUX
	INITRD $INITRD
	APPEND $OPTS
EOF
echo "sd: syslinux.cfg:"; cat "$MNT/boot/loader/syslinux.cfg"
grep -q 'ostree=' "$MNT/boot/loader/syslinux.cfg" || die "syslinux.cfg sem ostree="
grep -qF '${rhos_bootargs}' "$MNT/boot/loader/syslinux.cfg" || die "syslinux.cfg sem \${rhos_bootargs}"
[ "$(grep -oF '${rhos_bootargs}' "$MNT/boot/loader/syslinux.cfg" | wc -l)" = 1 ] || die "kargs duplicados no syslinux.cfg"
[ -s "$MNT$LINUX" ] && [ -s "$MNT$INITRD" ] || die "kernel/initramfs do syslinux.cfg não existem"

sync; umount -R "$MNT"
blockdev --flushbufs "$LOOP"; losetup -d "$LOOP"
# até 2 min, pedindo de novo a cada 10 s: com 11 GB o kernel às vezes demora mais de 60 s para soltar
# (a v9 falhou uma vez aqui; na segunda tentativa soltou)
for i in $(seq 1 600); do
  losetup -j "$IMG" | grep -q . || break
  [ $((i % 50)) = 0 ] && { sync; losetup -d "$LOOP" 2>/dev/null || true; }
  sleep 0.2
done
losetup -j "$IMG" | grep -q . && die "o loop de $IMG não soltou"
sync
e2fsck -fy "$IMG" >/dev/null || true
e2fsck -fn "$IMG" >/dev/null || die "ext4 com erro depois da instalação"
antes="$(stat -c %Y.%y "$IMG")"
( cd "$OUT" && sha256sum raiz.ext4 > raiz.ext4.sha256 )
[ "$(stat -c %Y.%y "$IMG")" = "$antes" ] || die "raiz.ext4 mudou durante o sha256"
echo "sd: pronto em $OUT ($(du -h --apparent-size "$IMG" | cut -f1) de ext4, $(du -sh "$OUT/fat" | cut -f1) de FAT)"
