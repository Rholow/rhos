#!/usr/bin/env bash
# RhOS: monta a "caixa" do Android Translation Layer (ATL) para rodar APKs NATIVAMENTE (decisão do dono,
# 20/11/2026: "só nativo", sem Android por baixo). O ATL roda cada APK como um programa Linux comum; vem
# pronto e compilado para aarch64 no Alpine edge/testing (o art_standalone quebra fácil ao compilar), então
# a caixa é um rootfs Alpine mínimo SÓ com o ATL e as bibliotecas dele, usado pelo rhos apk via bubblewrap
# (tela, som, rede e uma pasta própria por app; nada mais do sistema).
#
#   sudo image/atl.sh        # saída: ~/rhos-build/atl/atl-rootfs.tar.zst (+ pacotes.txt com as versões)
#
# Requer podman com emulação arm64 (qemu-user, como o image/build.sh). Rollback: apagar ~/rhos-build/atl.
set -euo pipefail
U="${SUDO_USER:-$USER}"; UH="$(getent passwd "$U" | cut -d: -f6)"
OUT="${OUT:-$UH/rhos-build/atl}"
IMG="docker.io/library/alpine:edge"
mkdir -p "$OUT"
nome="rhos-atl-$$"
podman rm -f "$nome" >/dev/null 2>&1 || true
# fontes (o ATL desenha com GTK4), Mesa (GL/EGL para o GTK; a GPU de verdade vem depois, com a nossa
# Mesa) e o ATL com o runtime Android dele (art_standalone, bionic_translation, OpenSL ES)
podman run --name "$nome" --arch arm64 "$IMG" sh -euc '
  echo https://dl-cdn.alpinelinux.org/alpine/edge/testing >> /etc/apk/repositories
  apk add --no-cache android-translation-layer mesa-dri-gallium mesa-egl mesa-gles font-noto font-dejavu \
      libpulse dbus-libs ca-certificates
  apk info -v | sort > /pacotes.txt
  android-translation-layer --help >/dev/null
'
podman cp "$nome:/pacotes.txt" "$OUT/pacotes.txt"
podman export "$nome" | zstd -T0 -10 -q -o "$OUT/atl-rootfs.tar.zst" -f
podman rm -f "$nome" >/dev/null
chown -R "$U" "$OUT"
echo "atl: caixa pronta em $OUT ($(du -h "$OUT/atl-rootfs.tar.zst" | cut -f1); $(wc -l < "$OUT/pacotes.txt") pacotes)"
grep -E "^(android-translation-layer|art_standalone|bionic_translation)" "$OUT/pacotes.txt" || true
