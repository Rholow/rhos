#!/usr/bin/env bash
# Testa system/platform/rhos-plataforma com /sys, /dev e vulkaninfo falsos.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tools/tests/lib-rhos.sh"
D="${RHOS_BIN_PLATAFORMA:-$(rhos_link rhos-plataforma)}"  # o rhos em Rust (RHOS_BIN_PLATAFORMA: outro)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
export RHOS_SYSFS="$T/fs" RHOS_RUN="$T/run" RHOS_VULKANINFO="$T/vulkaninfo"
campo() { sed -n "s/^$1 = //p" "$T/run/plataforma.toml" | tr -d '"'; }
vk() { # conteúdo do vulkaninfo falso (vazio = falha)
  if [ -z "$1" ]; then printf '#!/bin/sh\nexit 1\n' > "$T/vulkaninfo"
  else printf '#!/bin/sh\n[ "$NVK_I_WANT_A_BROKEN_VULKAN_DRIVER" = 1 ] || { echo "sem GPU"; exit 0; }\ncat <<"X"\n%s\nX\n' "$1" > "$T/vulkaninfo"; fi
  chmod +x "$T/vulkaninfo"
}
mkb() { # render nodes: nome:driver ...
  rm -rf "$T/fs" "$T/run"; mkdir -p "$T/fs/dev/dri"
  for r in "$@"; do n=${r%%:*}; : > "$T/fs/dev/dri/$n"; mkdir -p "$T/fs/sys/class/drm/$n/device"; echo "DRIVER=${r#*:}" > "$T/fs/sys/class/drm/$n/device/uevent"; done
}
NVK='Devices:
========
GPU0:
	apiVersion         = 1.3.335
	deviceType         = PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
	deviceName         = NVK GM20B
	driverName         = NVK
GPU1:
	apiVersion         = 1.4.335
	deviceType         = PHYSICAL_DEVICE_TYPE_CPU
	deviceName         = llvmpipe (LLVM 21)
	driverName         = llvmpipe'
NVIDIA='Devices:
========
GPU0:
	apiVersion         = 4202627 (1.2.131)
	deviceType         = PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
	deviceName         = NVIDIA Tegra X1 (nvgpu)
	driverName         = NVIDIA'
CPU='Devices:
========
GPU0:
	apiVersion         = 1.4.335
	deviceType         = PHYSICAL_DEVICE_TYPE_CPU
	deviceName         = llvmpipe
	driverName         = llvmpipe'

mkb renderD128:tegra-drm renderD129:nouveau; : > "$T/fs/dev/ntsync"; vk "$NVK"; "$D" 2>/dev/null
check "B: trilha pelo render node do nouveau"     B     "$(campo trilha)"
check "B: Vulkan do NVK, não do llvmpipe (1.4)"   1.3   "$(campo vulkan)"
check "B: driver NVK"                             NVK   "$(campo vulkan_driver)"
check "B: ntsync"                                 true  "$(campo ntsync)"

mkb; mkdir -p "$T/fs/sys/devices/gpu.0"; vk "$NVIDIA"; "$D" 2>/dev/null
check "A: trilha pelo nvgpu"                      A     "$(campo trilha)"
check "A: versão no formato antigo (1.2.131)"     1.2   "$(campo vulkan)"
check "A: sem ntsync"                             false "$(campo ntsync)"

mkb renderD128:nouveau; vk "$CPU"; "$D" 2>/dev/null
check "só CPU: sem vulkan no arquivo (mínimo)"    ""    "$(campo vulkan)"
mkb renderD128:nouveau; vk ""; "$D" 2>/dev/null
check "vulkaninfo falhou: sem vulkan no arquivo"  ""    "$(campo vulkan)"
check "vulkaninfo falhou: arquivo existe mesmo assim" B "$(campo trilha)"
mkb renderD128:nouveau; vk "$NVK"
check "--stdout não grava nada"                   não   "$("$D" --stdout >/dev/null 2>&1; [ -e "$T/run/plataforma.toml" ] && echo sim || echo não)"
exit $fail
