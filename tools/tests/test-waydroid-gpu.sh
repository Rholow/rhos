#!/usr/bin/env bash
# Testa android/waydroid/rhos-waydroid-gpu com /sys e /dev simulados.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
G="${RHOS_BIN_WAYDROID_GPU:-$ROOT/android/waydroid/rhos-waydroid-gpu}"  # RHOS_BIN_WAYDROID_GPU: outra implementação (o rhos em Rust)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
export RHOS_SYSFS="$T/fs" RHOS_WAYDROID="$T/wd" RHOS_WAYDROID_CMD="$T/waydroid"
printf '#!/bin/sh
echo "$*" >> "%s/chamadas"
' "$T" > "$T/waydroid"; chmod +x "$T/waydroid"
ups() { cat "$T/chamadas" 2>/dev/null | grep -c "^upgrade --offline$" || true; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
val() { python3 -I -c "import configparser,sys; c=configparser.ConfigParser(); c.optionxform=str; c.read(sys.argv[1]); print(c.get(sys.argv[2], sys.argv[3], fallback=''))" "$T/wd/waydroid.cfg" "$1" "$2"; }
no() { mkdir -p "$T/fs/dev/dri" "$T/fs/sys/class/drm/$1/device"; : > "$T/fs/dev/dri/$1"; echo "DRIVER=$2" > "$T/fs/sys/class/drm/$1/device/uevent"; }
reset() { rm -rf "${T:?}/fs" "${T:?}/wd"; mkdir -p "$T/wd"; printf '[waydroid]\narch = arm64\nimages_path = /var/lib/waydroid/images\n\n[properties]\npersist.waydroid.multi_windows = false\npersist.waydroid.width = 1280\n' > "$T/wd/waydroid.cfg"; }

# trilha B: tegra vem ANTES do nouveau (o Waydroid pegaria o errado)
reset; no renderD128 tegra; no renderD129 nouveau
"$G" 2>/dev/null
check "B: drm_device fixado no nouveau (não no tegra)" "/dev/dri/renderD129" "$(val waydroid drm_device)"
check "B: EGL da Mesa"                                   "mesa"                "$(val properties ro.hardware.egl)"
check "B: gralloc gbm da Mesa"                           "minigbm_gbm_mesa"    "$(val properties ro.hardware.gralloc)"
check "B: sem NVK no overlay, Vulkan = lavapipe"         "lvp"                 "$(val properties ro.hardware.vulkan)"
check "config original preservada (arch)"                "arm64"               "$(val waydroid arch)"
check "modo console: cada app em tela cheia (multi_windows)" "true"         "$(val properties persist.waydroid.multi_windows)"
check "propriedade existente preservada"                 "1280"                "$(val properties persist.waydroid.width)"
check "backup do original"                               "sim"                 "$([ -f "$T/wd/waydroid.cfg.rhos-original" ] && echo sim)"
check "mudou: regera as props (waydroid upgrade --offline)" "1"               "$(ups)"
"$G" 2>/dev/null
check "sem mudança: não roda o upgrade de novo"          "1"                   "$(ups)"
mkdir -p "$T/wd/overlay/vendor/lib64/hw"; : > "$T/wd/overlay/vendor/lib64/hw/vulkan.nouveau.so"; "$G" 2>/dev/null
check "B: com overlay NVK, Vulkan = nouveau"             "nouveau"             "$(val properties ro.hardware.vulkan)"
check "backup não é sobrescrito na 2ª vez"               "0"                   "$(grep -c drm_device "$T/wd/waydroid.cfg.rhos-original" || true)"

# trilha principal: só o driver NVIDIA (sem render node do nouveau)
reset; sed -i 's#^arch = arm64$#arch = arm64\ndrm_device = /dev/dri/renderD128#' "$T/wd/waydroid.cfg"; no renderD128 nvgpu
"$G" 2>/dev/null
check "A2: software explícito (SwiftShader)"             "swiftshader"         "$(val properties ro.hardware.egl)"
check "A2: drm_device antigo removido"                   ""                    "$(val waydroid drm_device)"
"$G" --restaurar 2>/dev/null
check "restaurar devolve o original"                     "/dev/dri/renderD128" "$(val waydroid drm_device)"
reset; no renderD128 nouveau; cp "$T/wd/waydroid.cfg" "$T/antes"; "$G" --dry-run 2>/dev/null
check "dry-run não grava"                                "igual"               "$(cmp -s "$T/antes" "$T/wd/waydroid.cfg" && echo igual)"
rm -f "$T/chamadas"; "$G" --dry-run 2>/dev/null
check "dry-run não roda o upgrade"                       "0"                   "$(ups)"
check "status"                                           "trilha=B (nouveau) vulkan=lvp drm=/dev/dri/renderD128" "$("$G" --status)"
printf '[waydroid]\na=1\n[waydroid]\nb=2\n' > "$T/wd/waydroid.cfg"; cp "$T/wd/waydroid.cfg" "$T/antes"
if "$G" 2>/dev/null; then r=aceitou; else r=recusou; fi
check "cfg malformado: recusa sem traceback"        "recusou" "$r"
check "cfg malformado: arquivo intocado"            "igual"   "$(cmp -s "$T/antes" "$T/wd/waydroid.cfg" && echo igual)"
exit $fail
