#!/usr/bin/env bash
# rhos-firmware-b: monta o firmware da trilha B (Bluetooth, Wi-Fi, USB, GPU, VIC, NVDEC) a partir das
# fontes fixadas no manifesto, conferindo o SHA-256 de cada arquivo (firmware/firmware-b.lista).
#
# Uso:
#   firmware/rhos-firmware-b.sh <destino>             grava em <destino>/lib/firmware (ex.: a raiz da imagem)
#   firmware/rhos-firmware-b.sh --verificar <raiz>    só confere o que já está instalado em <raiz>/lib/firmware
#
# Regras: nenhum arquivo vai para o Git (regra 4); nada é gravado fora de <destino>; se um único hash
# não bater, nada é instalado (tudo vai primeiro para uma pasta temporária).
# Testes: RHOS_FW_URL_<id> troca a URL de uma fonte (no id, o que não for letra/número vira "_"); WORK troca o cache.
# Rollback: apagar os arquivos listados em firmware-b.lista de <destino>/lib/firmware.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LISTA="${RHOS_FW_LISTA:-$ROOT/firmware/firmware-b.lista}"
MANIFEST="${RHOS_FW_MANIFEST:-$ROOT/manifest/components.yaml}"
WORK="${WORK:-$ROOT/build/firmware-b}"
log() { echo "rhos-firmware-b: $*" >&2; }

campo() { awk -v id="$1" -v k="$2" '$0=="- id: "id{f=1;next} /^- id:/{f=0} f&&$1==k":"{print $2; exit}' "$MANIFEST"; }
linhas() { grep -v -E '^[[:space:]]*(#|$)' "$LISTA" | sed 's/[[:space:]]*|[[:space:]]*/|/g; s/^[[:space:]]*//; s/[[:space:]]*$//'; }
seguro() { case "$1" in /*|*..*|'') return 1 ;; *) return 0 ;; esac; }

# Baixa só os caminhos pedidos de uma fonte, no commit fixado (git parcial: rápido e sem 429 do "raw").
pega() { # id caminho...
  local id="$1"; shift
  local var url commit d tent; var="RHOS_FW_URL_$(printf %s "$id" | tr -c "A-Za-z0-9_" "_")"
  url="${!var:-$(campo "$id" url)}"; commit="$(campo "$id" commit)"
  [ -n "$url" ] && [ -n "$commit" ] || { log "fonte $id sem url/commit no manifesto"; return 1; }
  d="$WORK/$id"
  if [ "$(git -C "$d" rev-parse HEAD 2>/dev/null)" != "$commit" ]; then
    rm -rf "$d"; mkdir -p "$d"; git -C "$d" init -q; git -C "$d" remote add origin "$url"
    for tent in 1 2 3 4; do
      git -C "$d" fetch -q --depth 1 --filter=blob:none origin "$commit" && break
      [ "$tent" = 4 ] && { log "não consegui baixar $id ($url)"; return 1; }
      sleep $((tent * 5))
    done
  fi
  git -C "$d" sparse-checkout set --no-cone "${@/#//}" >/dev/null
  git -C "$d" checkout -q FETCH_HEAD 2>/dev/null || git -C "$d" checkout -q "$commit"
  [ "$(git -C "$d" rev-parse HEAD)" = "$commit" ] || { log "$id: commit diferente do manifesto"; return 1; }
}

verificar() { # raiz
  local r="$1/lib/firmware" falta=0 n=0 fonte cam dest sha
  while IFS='|' read -r fonte cam dest sha; do
    n=$((n + 1))
    if [ ! -f "$r/$dest" ]; then log "falta: $dest"; falta=1
    elif [ "$(sha256sum "$r/$dest" | cut -d' ' -f1)" != "$sha" ]; then log "hash diferente: $dest"; falta=1; fi
  done < <(linhas)
  [ "$falta" = 0 ] && log "ok: $n arquivos conferidos em $r"
  return "$falta"
}

if [ "${1:-}" = --verificar ]; then verificar "${2:?uso: --verificar <raiz>}"; exit; fi
DEST="${1:?uso: rhos-firmware-b.sh <destino> | --verificar <raiz>}"

# 1) baixa cada fonte uma vez, só com os caminhos que ela fornece
declare -A caminhos=()
while IFS='|' read -r fonte cam dest sha; do
  seguro "$cam" && seguro "$dest" || { log "caminho inválido na lista: $cam -> $dest"; exit 1; }
  case "$sha" in *[!0-9a-f]*|'') log "hash inválido na lista: $dest"; exit 1 ;; esac
  [ "${#sha}" = 64 ] || { log "hash inválido na lista: $dest"; exit 1; }
  caminhos[$fonte]+="$cam "
done < <(linhas)
for fonte in "${!caminhos[@]}"; do
  # shellcheck disable=SC2086 # lista de caminhos sem espaços
  pega "$fonte" ${caminhos[$fonte]}
done

# 2) monta numa pasta temporária, confere tudo e só então instala
TMP="$(mktemp -d "${TMPDIR:-/tmp}/rhos-fw.XXXXXX")"; trap 'rm -rf "$TMP"' EXIT
erro=0
while IFS='|' read -r fonte cam dest sha; do
  src="$WORK/$fonte/$cam"; out="$TMP/lib/firmware/$dest"; mkdir -p "$(dirname "$out")"
  [ -f "$src" ] || { log "não achei $cam em $fonte"; erro=1; continue; }
  case "$cam" in
    *.ihex) objcopy -I ihex -O binary "$src" "$out" ;;   # o kernel 4.9 guarda o firmware em Intel HEX
    *) cp "$src" "$out" ;;
  esac
  got="$(sha256sum "$out" | cut -d' ' -f1)"
  [ "$got" = "$sha" ] || { log "HASH NÃO CONFERE: $dest (esperado $sha, veio $got)"; erro=1; }
done < <(linhas)
[ "$erro" = 0 ] || { log "nada foi instalado em $DEST"; exit 1; }
mkdir -p "$DEST/lib/firmware"
cp -a "$TMP/lib/firmware/." "$DEST/lib/firmware/"
verificar "$DEST"
