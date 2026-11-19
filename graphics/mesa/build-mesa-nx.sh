#!/usr/bin/env bash
# RhOS: Mesa da TRILHA B (kernel linux-nx + nouveau) para o Switch OLED, por compilação cruzada.
#   graphics/mesa/build-mesa-nx.sh            # saída: build/mesa-nx/instalado (+ SHA256SUMS)
#
# Mesa 26.2.6 + os 47 patches do L4S (NVK/NAK para Maxwell, nouveau/nvc0, tegra, zink),
# compilada para aarch64 com -mcpu=cortex-a57: Vulkan NVK + gallium nouveau/tegra/zink,
# EGL/GBM/GLES2 e Wayland (a interface é console; sem GLX/X11).
#
# Requer (Ubuntu 24.04 x86_64; testado assim nesta receita):
#   multiarch arm64 (ports.ubuntu.com) com libdrm-dev libexpat1-dev zlib1g-dev libwayland-dev
#   libwayland-egl-backend-dev libzstd-dev libudev-dev libelf-dev libvulkan-dev (todos :arm64),
#   gcc/g++-aarch64-linux-gnu, meson >= 1.4, ninja, glslang-tools, python3-mako/yaml/ply,
#   wayland-protocols, libwayland-bin, rustc + target aarch64-unknown-linux-gnu, bindgen, cbindgen,
#   e para as ferramentas do host (mesa_clc): llvm-18-dev libclang-18-dev libclang-cpp18-dev
#   libclc-18-dev libllvmspirvlib-18-dev llvm-spirv-18 spirv-tools.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
W="${WORK:-$ROOT/build/mesa-nx}"; mkdir -p "$W"
MESA_URL=https://gitlab.com/freedesktop-sdk/mirrors/freedesktop/mesa/mesa.git
MESA_COMMIT=8e87a503ebd91408c88596d1b9eeb5f4c0b2088d   # tag mesa-26.2.6 (conferido no clone)
L4S_URL=https://gitlab.com/l4t-community/gnu-linux/fedora-copr/mesa.git
L4S_COMMIT="$(awk '/^- id: mesa-l4s$/{f=1} f&&/^  commit:/{print $2; exit}' "$ROOT/manifest/components.yaml")"

pega() { # url commit dir
  if [ "$(git -C "$3" rev-parse HEAD 2>/dev/null)" != "$2" ]; then
    rm -rf "$3"; mkdir -p "$3"; git -C "$3" init -q; git -C "$3" remote add origin "$1"
    git -C "$3" fetch -q --depth 1 origin "$2"; git -C "$3" checkout -q FETCH_HEAD
  fi
}
pega "$MESA_URL" "$MESA_COMMIT" "$W/mesa"
pega "$L4S_URL" "$L4S_COMMIT" "$W/l4s"
if [ ! -e "$W/mesa/.rhos-patches" ]; then
  for p in $(grep -E '^Patch10[0-9][0-9]:' "$W/l4s/mesa.spec" | awk '{print $2}'); do git -C "$W/mesa" apply --whitespace=nowarn "$W/l4s/$p"; done
  touch "$W/mesa/.rhos-patches"
fi

# 1) ferramentas do host: mesa_clc e vtn_bindgen2 (o NVK compila shaders internos com elas)
printf "[binaries]\nllvm-config = '/usr/lib/llvm-18/bin/llvm-config'\n" > "$W/native.ini"
[ -x "$W/host/bin/mesa_clc" ] || {
  (cd "$W/mesa" && env -u PKG_CONFIG_LIBDIR meson setup "$W/build-host" --native-file "$W/native.ini" --buildtype=release \
     -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers= -Dglx=disabled -Degl=disabled -Dgbm=disabled -Dgles1=disabled \
     -Dgles2=disabled -Dopengl=false -Dllvm=enabled -Dshared-llvm=enabled -Dmesa-clc=enabled -Dinstall-mesa-clc=true \
     -Dprecomp-compiler=enabled -Dinstall-precomp-compiler=true -Dvalgrind=disabled -Dlibunwind=disabled -Dvideo-codecs= \
     -Dprefix="$W/host")
  ninja -C "$W/build-host" install
}

# 2) Mesa aarch64 (Cortex-A57)
export PATH="$W/host/bin:$HOME/.cargo/bin:$PATH" PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig
[ -f "$W/build/build.ninja" ] || (cd "$W/mesa" && meson setup "$W/build" --cross-file "$ROOT/graphics/mesa/aarch64-cortex-a57.cross" \
  --buildtype=release --prefix=/usr -Dplatforms=wayland -Dgallium-drivers=nouveau,tegra,zink -Dvulkan-drivers=nouveau \
  -Dglx=disabled -Dgbm=enabled -Degl=enabled -Dgles1=disabled -Dgles2=enabled -Dllvm=disabled -Dmesa-clc=system \
  -Dprecomp-compiler=system -Dvalgrind=disabled -Dlibunwind=disabled -Dzstd=enabled -Dvideo-codecs=)
ninja -C "$W/build"
rm -rf "$W/instalado"; DESTDIR="$W/instalado" ninja -C "$W/build" install >/dev/null
"$ROOT/tools/build-a57/verificar-lse.sh" "$W/instalado"
( cd "$W/instalado" && find . -type f -name '*.so*' -print0 | sort -z | xargs -0 sha256sum > ../SHA256SUMS )
echo "[mesa-nx] pronto: $W/instalado"
