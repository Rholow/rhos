#!/usr/bin/env bash
# RhOS: monta a imagem bootc da trilha B (Fedora 44 aarch64) a partir dos artefatos do repositório.
#
#   sudo image/build.sh                 # imagem localhost/rhos:b (podman, emulação arm64 por qemu-user)
#   sudo image/build.sh --so-contexto   # só prepara build/image-ctx (para conferir o que entra)
#
# Requer (feitos antes, sem root): kernel/build-nx.sh, graphics/mesa/build-mesa-nx.sh,
# firmware/rhos-firmware-b.sh <pasta> (FIRMWARE=<pasta>), e os binários em Rust para aarch64
# (services/*/target/aarch64-unknown-linux-gnu/release, ui/target/..., system/rhos/target/...). E o .NET 8 SDK para o
# rhos-steam (opção A da Steam). Variáveis: KERNEL_OUT, MESA_OUT, FIRMWARE, DOTNET.
# Nada de proprietário entra no Git; o contexto fica em build/ (ignorado).
# Rollback: podman rmi localhost/rhos:b; apagar build/image-ctx.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
U="${SUDO_USER:-$USER}"; UH="$(getent passwd "$U" | cut -d: -f6)"
KERNEL_OUT="${KERNEL_OUT:-$UH/rhos-build/kernel-nx/saida}"
MESA_OUT="${MESA_OUT:-$UH/rhos-build/mesa-nx/instalado}"
FIRMWARE="${FIRMWARE:-$UH/rhos-stage/root/lib/firmware}"
DOTNET="${DOTNET:-$UH/dotnet/dotnet}"
CTX="$ROOT/build/image-ctx"
TAG="${TAG:-localhost/rhos:b}"
A64=aarch64-unknown-linux-gnu
die() { echo "image: $*" >&2; exit 1; }

# --- conferências antes de qualquer coisa -----------------------------------------------
[ -s "$KERNEL_OUT/Image" ] || die "falta o kernel: rode kernel/build-nx.sh"
MODS="$(ls "$KERNEL_OUT"/modules-*.tar.gz 2>/dev/null | head -1)"; [ -n "$MODS" ] || die "faltam os módulos do kernel"
KVER="$(basename "$MODS" .tar.gz)"; KVER="${KVER#modules-}"
[ -s "$KERNEL_OUT/dtb/tegra210b01-fric.dtb" ] || die "falta o DTB do OLED"
[ -e "$MESA_OUT/usr/lib64/libvulkan_nouveau.so" ] || die "falta a Mesa NVK (graphics/mesa/build-mesa-nx.sh)"
[ -e "$FIRMWARE/nvidia/gm20b/gr/sw_ctx.bin" ] || die "falta o firmware da trilha B (firmware/rhos-firmware-b.sh)"
bin_rust() { local b="$1/target/$A64/release/$2"; [ -x "$b" ] || die "falta $2 para aarch64 (cargo build --release --target $A64 em $1)"; echo "$b"; }
RT="$(bin_rust "$ROOT/services/runtime-manager" rhos-runtime)"
LOJA="$(bin_rust "$ROOT/services/app-center" rhos-loja)"
UI="$(bin_rust "$ROOT/ui" rhos-ui)"
RHOS="$(bin_rust "$ROOT/system/rhos" rhos)"

# --- contexto ---------------------------------------------------------------------------
rm -rf "$CTX"; mkdir -p "$CTX/ctx"/{kernel/modules,firmware,mesa,raiz}
R="$CTX/ctx/raiz"
cp "$ROOT/image/Containerfile" "$CTX/"
cp "$KERNEL_OUT/Image" "$CTX/ctx/kernel/Image"
tar -C "$CTX/ctx/kernel/modules" -xzf "$MODS" --strip-components=3 ./lib/modules/ 2>/dev/null \
  || tar -C "$CTX/ctx/kernel/modules" -xzf "$MODS" --strip-components=2 lib/modules/
[ -d "$CTX/ctx/kernel/modules/$KVER" ] || die "módulos sem a pasta $KVER"
rm -f "$CTX/ctx/kernel/modules/$KVER"/{build,source}
cp -a "$FIRMWARE"/. "$CTX/ctx/firmware/"
cp -a "$MESA_OUT"/. "$CTX/ctx/mesa/"

inst() { install -D -m "$1" "$2" "$R$3"; }   # modo origem destino
# Ferramentas do sistema: o binário rhos em Rust responde pelos nomes antigos (links), no lugar dos scripts
# bash/python (pedido do dono, 20/11/2026: "tudo em Rust"). Cada um passa nos mesmos casos de tools/tests
# que o script (docs/rust/plano.md); os scripts continuam no repositório como referência e rollback
# (RHOS_SCRIPTS=1 volta a instalá-los).
RUST_NOMES="rhos-memory rhos-power rhos-plataforma rhos-io-escalonador
            rhos-proton-camadas rhos-steam-cliente rhos-cage rhos-sessao rhos-crescer
            rhos-steam-abrir rhos-collect-logs rhos-coleta-cartao rhos-oc-validar"
if [ "${RHOS_SCRIPTS:-0}" = 1 ]; then
  for s in system/memory/rhos-memory system/power/rhos-power system/platform/rhos-plataforma \
           system/perf/rhos-io-escalonador \
           services/steam-runtime/rhos-proton-camadas services/steam-runtime/rhos-steam-cliente; do
    inst 755 "$ROOT/$s" "/usr/libexec/rhos/$(basename "$s")"
  done
  inst 755 "$ROOT/services/steam-runtime/rhos-steam-abrir" /usr/libexec/rhos/rhos-steam-abrir
  inst 755 "$ROOT/tools/collect-logs.sh" /usr/libexec/rhos/rhos-collect-logs
fi
inst 644 "$ROOT/services/steam-runtime/cliente-steam-1776387948.lista" /usr/share/rhos/cliente-steam-1776387948.lista
inst 644 "$ROOT/services/steam-runtime/rhos-steam.env" /usr/share/rhos/rhos-steam.env
inst 644 "$ROOT/system/video/mpv.conf" /usr/share/rhos/mpv/mpv.conf
# units, slices, regras
for u in system/memory/rhos-memory.service system/platform/rhos-plataforma.service system/power/rhos-power.service \
         system/power/rhos-power-guard.service system/memory/oomd/rhos-android.slice system/memory/oomd/rhos-jogo.slice \
         system/memory/oomd/rhos-ui.slice; do
  inst 644 "$ROOT/$u" "/usr/lib/systemd/system/$(basename "$u")"
done
inst 644 "$ROOT/system/memory/oomd/10-rhos-oomd.conf" /usr/lib/systemd/oomd.conf.d/10-rhos-oomd.conf
inst 644 "$ROOT/system/memory/zram-generator.conf" /usr/lib/systemd/zram-generator.conf
inst 644 "$ROOT/system/memory/earlyoom" /etc/default/earlyoom
inst 644 "$ROOT/system/perf/60-rhos-io.rules" /usr/lib/udev/rules.d/60-rhos-io.rules
inst 644 "$ROOT/system/power/90-rhos-power-dock.rules" /usr/lib/udev/rules.d/90-rhos-power-dock.rules
inst 644 "$ROOT/system/perf/60-rhos-rede.conf" /usr/lib/sysctl.d/60-rhos-rede.conf
inst 644 "$ROOT/system/perf/journald-rhos.conf" /usr/lib/systemd/journald.conf.d/60-rhos.conf
inst 644 "$ROOT/system/platform/90-rhos-nvk.conf" /usr/lib/environment.d/90-rhos-nvk.conf
# áudio: UCM do Switch OLED na trilha B + WirePlumber
mkdir -p "$R/usr/share/alsa/ucm2"; cp -a "$ROOT/system/audio/ucm2"/. "$R/usr/share/alsa/ucm2/"
inst 644 "$ROOT/system/audio/wireplumber/90-rhos-audio.conf" /usr/share/wireplumber/wireplumber.conf.d/90-rhos-audio.conf
# binários em Rust
inst 755 "$RT" /usr/bin/rhos-runtime
inst 755 "$LOJA" /usr/bin/rhos-loja
inst 755 "$UI" /usr/bin/rhos-ui
inst 755 "$RHOS" /usr/libexec/rhos/rhos   # ferramentas do sistema em Rust (docs/rust/plano.md)
# rhos-steam (.NET 8, opção A da Steam): framework-dependent para linux-arm64 (o runtime vem do Fedora)
if [ -x "$DOTNET" ]; then
  # o publish roda como o dono do repositório (os obj/ são dele); a saída precisa ser dele também
  install -d -o "$U" "$CTX/rhos-steam"
  sudo -u "$U" env DOTNET_ROOT="$(dirname "$DOTNET")" DOTNET_CLI_TELEMETRY_OPTOUT=1 "$DOTNET" publish \
    "$ROOT/services/steam-services/src/RhOS.SteamServices.Cli" -c Release -r linux-arm64 --self-contained false \
    -o "$CTX/rhos-steam" -v quiet -nologo || die "dotnet publish do rhos-steam falhou"
  [ -s "$CTX/rhos-steam/rhos-steam.dll" ] || die "o publish do rhos-steam não gerou rhos-steam.dll"
  mkdir -p "$R/usr/lib/rhos-steam"; cp -a "$CTX/rhos-steam"/. "$R/usr/lib/rhos-steam/"; rm -f "$R/usr/lib/rhos-steam/"*.pdb
  printf '#!/bin/sh\nexec /usr/bin/dotnet /usr/lib/rhos-steam/rhos-steam.dll "$@"\n' > "$R/usr/bin/rhos-steam"
  chmod 755 "$R/usr/bin/rhos-steam"
else
  echo "image: aviso: sem .NET SDK ($DOTNET); a imagem sai sem o rhos-steam" >&2
fi
# arquivos próprios da imagem (sessão console, usuário, kargs, dracut)
cp -a "$ROOT/image/files"/. "$R/"
if [ "${RHOS_SCRIPTS:-0}" != 1 ]; then
  for n in $RUST_NOMES; do rm -f "$R/usr/libexec/rhos/$n"; ln -s rhos "$R/usr/libexec/rhos/$n"; done
fi

# Apps Android nativos: a caixa do ATL (image/atl.sh) em /usr/lib/rhos/atl, usada pelo rhos apk (bubblewrap)
ATL="${ATL:-$UH/rhos-build/atl/atl-rootfs.tar.zst}"
[ -s "$ATL" ] || die "falta a caixa do ATL ($ATL): rode image/atl.sh"
mkdir -p "$R/usr/lib/rhos/atl"
tar --zstd -xf "$ATL" -C "$R/usr/lib/rhos/atl" --exclude='./dev/*' --exclude='dev/*'
[ -x "$R/usr/lib/rhos/atl/usr/bin/android-translation-layer" ] || die "a caixa do ATL não tem o android-translation-layer"
# pontos de montagem do bwrap (a caixa é só leitura no aparelho): a lista sai do próprio rhos apk (binário do PC)
RHOS_PC="$ROOT/system/rhos/target/release/rhos"
[ -x "$RHOS_PC" ] || die "falta o rhos do PC para preparar a caixa do ATL (cargo build --release em system/rhos)"
"$RHOS_PC" apk preparar-caixa "$R/usr/lib/rhos/atl" || die "não deu para preparar a caixa do ATL"
echo "image: caixa do ATL: $(du -sh "$R/usr/lib/rhos/atl" | cut -f1)"

# Steam, Proton, camadas DirectX e Android JÁ DENTRO da imagem (image/pre.sh baixa e confere no PC):
# o 1º boot só confere e extrai, sem internet. SEM_PRE=1 monta sem eles (o 1º boot baixa, como antes).
PRE="${PRE:-$UH/rhos-build/pre}"
if [ "${SEM_PRE:-0}" != 1 ]; then
  [ -d "$PRE/steam" ] && [ -d "$PRE/proton" ] || die "faltam os arquivos do 1º boot em $PRE: rode image/pre.sh (ou SEM_PRE=1)"
  n_lista="$(grep -cv '^#' "$ROOT/services/steam-runtime/cliente-steam-1776387948.lista" || true)"
  n_steam="$(find "$PRE/steam" -maxdepth 1 -type f ! -name '*.parcial' | wc -l)"
  [ "$n_steam" -eq "$n_lista" ] || die "pre/steam tem $n_steam pacotes, a lista tem $n_lista: rode image/pre.sh"
  mkdir -p "$R/usr/share/rhos/pre/steam" "$R/usr/share/rhos/pre/proton"
  find "$PRE/steam" -maxdepth 1 -type f ! -name '*.parcial' -exec cp {} "$R/usr/share/rhos/pre/steam/" \;
  find "$PRE/proton" -maxdepth 1 -type f ! -name '*.parcial' -exec cp {} "$R/usr/share/rhos/pre/proton/" \;
  echo "image: dentro da imagem: $(du -sh "$R/usr/share/rhos/pre" | cut -f1) de Steam/Proton"
fi

echo "image: contexto pronto em $CTX (kernel $KVER, $(find "$R" -type f | wc -l) arquivos do RhOS)"
[ "${1:-}" = "--so-contexto" ] && exit 0
[ "$(id -u)" = 0 ] || die "o podman build precisa de root (sudo)"
podman build --arch arm64 --build-arg "KVER=$KVER" -t "$TAG" "$CTX"
echo "image: pronta: $TAG"
