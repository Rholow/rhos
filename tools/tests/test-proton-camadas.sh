#!/usr/bin/env bash
# Testa services/steam-runtime/rhos-proton-camadas num Proton simulado (sem rede):
# aplicar, idempotência, estado, troca de versão e restauração BIT A BIT ao original.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tools/tests/lib-rhos.sh"
C="${RHOS_BIN_PROTON:-$(rhos_link rhos-proton-camadas)}"  # o rhos em Rust (RHOS_BIN_PROTON: outro)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
export RHOS_CAMADAS="$T/camadas"
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
hash_arvore() { (cd "$1" && find . -path ./files/.rhos-original -prune -o \( -type f -o -type l \) -print | sort | while read -r x; do if [ -L "$x" ]; then echo "L $x $(readlink "$x")"; else echo "F $x $(sha256sum < "$x" | cut -c1-16)"; fi; done | sha256sum | cut -c1-16); }

# camadas falsas
for a in x64 x32; do mkdir -p "$T/camadas/dxvk-sarek-1.14.1/build/$a"; for d in d3d11 dxgi d3d9 d3d8 d3d10core; do echo "sarek-$a-$d" > "$T/camadas/dxvk-sarek-1.14.1/build/$a/$d.dll"; done; done
for a in x64 x86; do mkdir -p "$T/camadas/vkd3d-2.3.1/$a"; echo "vkd3d231-$a" > "$T/camadas/vkd3d-2.3.1/$a/d3d12.dll"; done
# Proton falso
P="$T/Proton11"; W="$P/files/lib/wine"
for a in x86_64-windows i386-windows aarch64-windows; do
  mkdir -p "$W/dxvk/$a" "$W/vkd3d-proton/$a"
  for d in d3d11 dxgi d3d9 d3d8 d3d10core openvr_api_dxvk; do echo "orig-$a-$d" > "$W/dxvk/$a/$d.dll"; done
  for d in d3d12 d3d12core; do echo "orig-$a-$d" > "$W/vkd3d-proton/$a/$d.dll"; done
done
mkdir -p "$W/aarch64-unix"; printf 'abc VK_EXT_external_memory_host xyz VK_EXT_external_memory_host\n' > "$W/aarch64-unix/win32u.so"
chmod 444 "$W/aarch64-unix/win32u.so"   # como no Proton real: somente leitura
antes="$(hash_arvore "$P")"

"$C" aplicar "$P" --correcao-vertices 2>/dev/null
check "Sarek x64 no lugar do DXVK"        "sarek-x64-d3d11"   "$(cat "$W/dxvk/x86_64-windows/d3d11.dll")"
check "Sarek x32 no i386"                 "sarek-x32-dxgi"    "$(cat "$W/dxvk/i386-windows/dxgi.dll")"
check "openvr do Proton intacto"          "orig-x86_64-windows-openvr_api_dxvk" "$(cat "$W/dxvk/x86_64-windows/openvr_api_dxvk.dll")"
check "Sarek x64 também no aarch64-windows (jogos x64 no Proton ARM64)" "sarek-x64-d3d11" "$(cat "$W/dxvk/aarch64-windows/d3d11.dll")"
check "VKD3D 2.3.1 também no aarch64-windows" "vkd3d231-x64" "$(cat "$W/vkd3d-proton/aarch64-windows/d3d12core.dll")"
check "VKD3D 2.3.1 como d3d12"            "vkd3d231-x64"      "$(cat "$W/vkd3d-proton/x86_64-windows/d3d12.dll")"
check "VKD3D 2.3.1 também como d3d12core" "vkd3d231-x86"      "$(cat "$W/vkd3d-proton/i386-windows/d3d12core.dll")"
check "correção de vértices"              "0"                 "$(grep -c -a 'memory_host' "$W/aarch64-unix/win32u.so" || true)"
check "win32u.so continua somente leitura" "444" "$(stat -c %a "$W/aarch64-unix/win32u.so")"
check "tamanho do win32u.so preservado"   "$(printf 'abc VK_EXT_external_memory_host xyz VK_EXT_external_memory_host\n' | wc -c)" "$(wc -c < "$W/aarch64-unix/win32u.so")"

"$C" aplicar "$P" --correcao-vertices 2>/dev/null   # idempotente: o backup não pode virar o patch
"$C" aplicar "$P" --vkd3d original 2>/dev/null
check "sem --correcao-vertices: win32u.so volta ao original" "2" "$(grep -a -o memory_host "$W/aarch64-unix/win32u.so" | wc -l)"
check "voltar só o VKD3D"                 "orig-x86_64-windows-d3d12" "$(cat "$W/vkd3d-proton/x86_64-windows/d3d12.dll")"
check "Sarek continua"                    "sarek-x64-d3d11"   "$(cat "$W/dxvk/x86_64-windows/d3d11.dll")"
check "estado mostra Sarek (x86_64 e aarch64)" "2"              "$("$C" estado "$P" | grep -c 'dxvk-sarek-1.14.1')"

"$C" restaurar "$P" 2>/dev/null
check "restauração bit a bit"             "$antes"            "$(hash_arvore "$P")"
check "sem sobras do backup"              "nao"               "$([ -e "$P/files/.rhos-original" ] && echo sim || echo nao)"
if "$C" aplicar "$T" 2>/dev/null; then r=aceitou; else r=recusou; fi
check "pasta que não é Proton é recusada" "recusou"           "$r"
rm -rf "$T/camadas"; if "$C" aplicar "$P" 2>/dev/null; then r=aceitou; else r=recusou; fi
check "sem camadas baixadas, recusa"      "recusou"           "$r"
exit $fail
