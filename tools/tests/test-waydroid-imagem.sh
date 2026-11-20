#!/usr/bin/env bash
# Testa android/waydroid/rhos-waydroid-imagem com canais OTA falsos (file://) e waydroid falso.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
W="${RHOS_BIN_WAYDROID_IMAGEM:-$ROOT/android/waydroid/rhos-waydroid-imagem}"  # outra implementação (o rhos em Rust)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
export RHOS_OTA="file://$T/ota" RHOS_WD_EXTRA="$T/extra" RHOS_ETC="$T/etc" RHOS_CACHE="$T/cache" RHOS_WAYDROID="$T/waydroid"
printf '#!/bin/sh\necho "$*" >> "%s/waydroid.log"\n' "$T" > "$T/waydroid"; chmod +x "$T/waydroid"

zipa() { # nome img conteúdo [extra]
  local d="$T/z/$1"; rm -rf "$d"; mkdir -p "$d"; printf '%s' "$3" > "$d/$2"
  (cd "$d" && python3 -I -c "import zipfile,sys; z=zipfile.ZipFile(sys.argv[1],'w'); z.write(sys.argv[2]); [z.writestr(n,'x') for n in sys.argv[3:]]; z.close()" "$T/ota/$1" "$2" ${4:+"$4"})
  sha256sum "$T/ota/$1" | cut -d' ' -f1
}
canal() { # arquivo json entradas...
  mkdir -p "$(dirname "$T/ota/$1")"; printf '{"response":[%s]}' "$2" > "$T/ota/$1"
}
ent() { printf '{"datetime":%s,"filename":"%s","id":"%s","url":"file://%s/ota/%s","version":"%s"}' "$1" "$2" "$3" "$T" "$2" "$4"; }
mkdir -p "$T/ota"
S20=$(zipa sys20.zip system.img "SYS20"); S21=$(zipa sys21.zip system.img "SYS21"); V20=$(zipa ven20.zip vendor.img "VEN20")
canal system/lineage/waydroid_arm64/GAPPS.json "$(ent 100 sys20.zip "$S20" 20.0),$(ent 200 sys21.zip "$S21" 21.0)"
canal vendor/waydroid_arm64/MAINLINE.json "$(ent 100 ven20.zip "$V20" 20.0)"

"$W" instalar 2>/dev/null
check "instala a LineageOS 20 (ignora a 21 mais nova)" "SYS20" "$(cat "$T/extra/images/system.img")"
check "vendor junto"                                   "VEN20" "$(cat "$T/extra/images/vendor.img")"
check "fixa a escolha (sha256)"                        "$S20"  "$(sed -n 's/^SYSTEM_SHA256=//p' "$T/etc/waydroid-imagem.conf")"
check "chama waydroid init -f"                         "init -f" "$(cat "$T/waydroid.log")"

S20b=$(zipa sys20b.zip system.img "SYS20B")
canal system/lineage/waydroid_arm64/GAPPS.json "$(ent 300 sys20b.zip "$S20b" 20.0),$(ent 100 sys20.zip "$S20" 20.0)"
"$W" instalar 2>/dev/null
check "reinstalar usa a fixada, não a nova do canal"   "SYS20" "$(cat "$T/extra/images/system.img")"
"$W" atualizar 2>/dev/null
check "atualizar pega a nova da versão 20"             "SYS20B" "$(cat "$T/extra/images/system.img")"
check "a anterior fica para rollback"                  "SYS20" "$(cat "$T/extra/images.anterior/system.img")"
"$W" restaurar 2>/dev/null
check "restaurar volta a anterior"                     "SYS20" "$(cat "$T/extra/images/system.img")"
check "restaurar volta também a fixação"           "$S20"  "$(sed -n 's/^SYSTEM_SHA256=//p' "$T/etc/waydroid-imagem.conf")"

# hash errado no canal: nada muda
printf 'outro' >> "$T/ota/sys20b.zip"; rm -rf "$T/cache"
if "$W" atualizar 2>/dev/null; then r=aceitou; else r=recusou; fi
check "SHA-256 diferente do canal: recusa"             "recusou" "$r"
check "imagem instalada intacta"                       "SYS20" "$(cat "$T/extra/images/system.img")"
check "sem pastas temporárias sobrando"                "0" "$(find "$T/extra" -maxdepth 1 -name 'images.novo.*' | wc -l)"

# zip com caminho perigoso
SP=$(zipa sysp.zip system.img "SYSP" "../../fora.txt")
canal system/lineage/waydroid_arm64/GAPPS.json "$(ent 400 sysp.zip "$SP" 20.0)"
if "$W" atualizar 2>/dev/null; then r=aceitou; else r=recusou; fi
check "zip com ../ recusado"                           "recusou" "$r"
check "nada escrito fora"                              "não" "$([ -e "$T/fora.txt" ] && echo sim || echo não)"

# canal sem a versão 20
canal system/lineage/waydroid_arm64/GAPPS.json "$(ent 500 sys21.zip "$S21" 21.0)"
if "$W" atualizar 2>/dev/null; then r=aceitou; else r=recusou; fi
check "canal sem LineageOS 20: recusa com aviso"       "recusou" "$r"
check "URL http (sem s) recusada fora dos testes"      "recusou" "$(RHOS_OTA=http://exemplo "$W" atualizar >/dev/null 2>&1 && echo aceitou || echo recusou)"
exit $fail
