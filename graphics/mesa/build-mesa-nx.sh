#!/usr/bin/env bash
# RhOS: Mesa da TRILHA B (kernel linux-nx + nouveau) para o Switch OLED, por compilação cruzada.
#   graphics/mesa/build-mesa-nx.sh            # saída: build/mesa-nx/instalado (+ SHA256SUMS)
#
# Mesa 26.2.6 + os 47 patches do L4S (NVK/NAK para Maxwell, nouveau/nvc0, tegra, zink),
# compilada para aarch64 com -mcpu=cortex-a57: Vulkan NVK + gallium nouveau/tegra/zink,
# EGL/GBM/GLES2, Wayland E X11/GLX: o cliente Steam é X11 (roda no Xwayland). Sem X11 o NVK não tinha
# VK_KHR_xlib_surface e o steamwebhelper/gldriverquery caíam (4º boot no Switch, 20/11/2026).
#
# Requer (Ubuntu 24.04 x86_64; testado assim nesta receita):
#   multiarch arm64 (ports.ubuntu.com) com libdrm-dev libexpat1-dev zlib1g-dev libwayland-dev
#   libwayland-egl-backend-dev libzstd-dev libudev-dev libelf-dev libvulkan-dev libglvnd-dev, e para o X11/GLX
#   libx11-dev libx11-xcb-dev libxext-dev libxfixes-dev libxcb-glx0-dev libxcb-shm0-dev libxcb-dri3-dev
#   libxcb-present-dev libxcb-sync-dev libxshmfence-dev libxxf86vm-dev libxrandr-dev libxcb-randr0-dev
#   libxcb-xfixes0-dev libxcb-keysyms1-dev (todos :arm64),
#   gcc/g++-aarch64-linux-gnu, meson >= 1.4, ninja, glslang-tools, python3-mako/yaml/ply,
#   wayland-protocols, libwayland-bin, rustc + target aarch64-unknown-linux-gnu, bindgen, cbindgen,
#   e para as ferramentas do host (mesa_clc): llvm-18-dev libclang-18-dev libclang-cpp18-dev
#   libclc-18-dev libllvmspirvlib-18-dev llvm-spirv-18 spirv-tools e llvm (llvm-objdump, usado na
#   conferência final: nenhuma instrução LSE nas bibliotecas para o Cortex-A57).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
W="${WORK:-$ROOT/build/mesa-nx}"; mkdir -p "$W"
campo() { awk -v id="$1" -v k="$2" '$0=="- id: "id{f=1;next} /^- id:/{f=0} f&&$1==k":"{print $2; exit}' "$ROOT/manifest/components.yaml"; }
MESA_URL="$(campo mesa-26.2.6 url)"
MESA_COMMIT="$(campo mesa-26.2.6 commit)"   # tag mesa-26.2.6
L4S_URL="$(campo mesa-l4s url)"
L4S_COMMIT="$(campo mesa-l4s commit)"
[ -n "$MESA_COMMIT" ] && [ -n "$L4S_COMMIT" ] || { echo "[mesa-nx] manifesto sem mesa-26.2.6/mesa-l4s" >&2; exit 1; }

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
# Destino: Fedora 44 aarch64 (ADR 0001) -> bibliotecas em /usr/lib64 e EGL/GLES pelo libglvnd do Fedora
# (a Mesa entrega libEGL_mesa; libEGL.so.1/libGLESv2.so.2 próprias colidiriam com o pacote libglvnd).
# shellcheck disable=SC2054  # vírgulas são valores do meson (-Dplatforms=x11,wayland), não separadores
OPCOES=(--buildtype=release --prefix=/usr --libdir=lib64 -Dplatforms=x11,wayland "-Dgallium-drivers=nouveau,tegra,zink"
  -Dvulkan-drivers=nouveau -Dglx=dri -Dglvnd=enabled -Dgbm=enabled -Degl=enabled -Dgles1=disabled -Dgles2=enabled
  -Dllvm=disabled -Dmesa-clc=system -Dprecomp-compiler=system -Dvalgrind=disabled -Dlibunwind=disabled -Dzstd=enabled
  -Dvideo-codecs=)
if [ -f "$W/build/build.ninja" ]; then
  meson setup --reconfigure "$W/build" "$W/mesa" "${OPCOES[@]}" >/dev/null   # opções novas valem sem apagar o build
else
  (cd "$W/mesa" && meson setup "$W/build" --cross-file "$ROOT/graphics/mesa/aarch64-cortex-a57.cross" "${OPCOES[@]}")
fi
ninja -C "$W/build"
rm -rf "$W/instalado"; DESTDIR="$W/instalado" ninja -C "$W/build" install >/dev/null
"$ROOT/tools/build-a57/verificar-lse.sh" "$W/instalado"
( cd "$W/instalado" && find . -type f -name '*.so*' -print0 | sort -z | xargs -0 sha256sum > ../SHA256SUMS )
echo "[mesa-nx] pronto: $W/instalado"
