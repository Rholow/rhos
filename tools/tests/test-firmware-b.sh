#!/usr/bin/env bash
# Testa firmware/rhos-firmware-b.sh sem rede: fontes git locais, lista e manifesto falsos.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
F="$ROOT/firmware/rhos-firmware-b.sh"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }

repo() { # nome -> commit
  local d="$T/src/$1"; mkdir -p "$d"; git -C "$d" init -q
  git -C "$d" config uploadpack.allowFilter true; git -C "$d" config uploadpack.allowAnySHA1InWant true
  shift; while [ $# -gt 0 ]; do mkdir -p "$d/$(dirname "$1")"; printf '%s' "$2" > "$d/$1"; shift 2; done
  git -C "$d" add -A; git -C "$d" -c user.name=t -c user.email=t@t commit -q -m x; git -C "$d" rev-parse HEAD
}
printf 'ABC' > "$T/abc.bin"; objcopy -I binary -O ihex "$T/abc.bin" "$T/abc.ihex"
CA=$(repo fonte-a brcm/x.hcd.ihex "$(cat "$T/abc.ihex")" nvram.txt "boardtype=1")
CB=$(repo fonte-b nvidia/gm20b/a.bin "GPU" outro/ignorado.bin "nao-baixar")
printf -- '- id: fonte-a\n  url: x\n  commit: %s\n\n- id: fonte-b\n  url: x\n  commit: %s\n' "$CA" "$CB" > "$T/manifest.yaml"
h() { printf '%s' "$1" | sha256sum | cut -d' ' -f1; }
lista() { # sha da GPU
  cat > "$T/lista" <<L
# comentário
fonte-a | brcm/x.hcd.ihex | brcm/X.nvidia,fric.hcd | $(h ABC)
fonte-a | nvram.txt       | brcm/n.nvidia,fric.txt | $(h boardtype=1)
fonte-b | nvidia/gm20b/a.bin | nvidia/gm20b/a.bin | $1
L
}
export RHOS_FW_MANIFEST="$T/manifest.yaml" RHOS_FW_LISTA="$T/lista" WORK="$T/cache"
export RHOS_FW_URL_fonte_a="file://$T/src/fonte-a" RHOS_FW_URL_fonte_b="file://$T/src/fonte-b"

lista "$(h GPU)"
"$F" "$T/raiz" 2>/dev/null; r=$?
check "instala tudo com hash certo"          0     "$r"
check "Intel HEX convertido para binário"    ABC   "$(cat "$T/raiz/lib/firmware/brcm/X.nvidia,fric.hcd")"
check "nome da placa (nvidia,fric)"          sim   "$([ -f "$T/raiz/lib/firmware/brcm/n.nvidia,fric.txt" ] && echo sim || echo não)"
check "só os caminhos da lista são baixados" não   "$([ -e "$T/cache/fonte-b/outro/ignorado.bin" ] && echo sim || echo não)"
check "--verificar aprova o instalado"       0     "$("$F" --verificar "$T/raiz" >/dev/null 2>&1; echo $?)"

echo "adulterado" > "$T/raiz/lib/firmware/nvidia/gm20b/a.bin"
check "--verificar pega arquivo alterado"    1     "$("$F" --verificar "$T/raiz" >/dev/null 2>&1; echo $?)"
rm "$T/raiz/lib/firmware/brcm/X.nvidia,fric.hcd"
check "--verificar pega arquivo faltando"    1     "$("$F" --verificar "$T/raiz" >/dev/null 2>&1; echo $?)"

lista "$(h OUTRO)"
if "$F" "$T/raiz2" 2>/dev/null; then r=instalou; else r=recusou; fi
check "hash errado: recusa"                  recusou "$r"
check "hash errado: nada instalado"          não   "$([ -e "$T/raiz2/lib/firmware" ] && echo sim || echo não)"

printf 'fonte-a | ../../etc/passwd | x | %s\n' "$(h ABC)" > "$T/lista"
if "$F" "$T/raiz3" 2>/dev/null; then r=aceitou; else r=recusou; fi
check "caminho com .. recusado"              recusou "$r"
printf 'fonte-a | nvram.txt | /etc/x | %s\n' "$(h ABC)" > "$T/lista"
if "$F" "$T/raiz3" 2>/dev/null; then r=aceitou; else r=recusou; fi
check "destino absoluto recusado"            recusou "$r"
exit $fail
