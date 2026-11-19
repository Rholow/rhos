#!/usr/bin/env bash
# RhOS: baixa as fontes-base listadas em manifest/components.yaml, cada uma no commit fixado.
#
# Uso:
#   tools/fetch-sources.sh                 # tudo, exceto "ref" (referências de estudo)
#   tools/fetch-sources.sh --track A2      # só A2 + both
#   tools/fetch-sources.sh --track B       # só B + both
#   tools/fetch-sources.sh --all           # inclui também as referências
#   tools/fetch-sources.sh --only box64    # um componente específico
#   tools/fetch-sources.sh --list          # só lista, não baixa
#   DEST=/outro/lugar tools/fetch-sources.sh
#
# Componentes "proprietary" NUNCA são baixados por este script (regra nº 4): ele só imprime a origem.
# Cada fonte é baixada com profundidade 1 e o commit é conferido depois do download.
# Rollback: apague a pasta sources/<id>; nada fora de $DEST é alterado.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MANIFEST="$ROOT/manifest/components.yaml"
DEST="${DEST:-$ROOT/sources}"
TRACK="default"; ONLY=""; LIST=0

while [ $# -gt 0 ]; do
  case "$1" in
    --track) TRACK="$2"; shift 2 ;;
    --all) TRACK="all"; shift ;;
    --only) ONLY="$2"; shift 2 ;;
    --list) LIST=1; shift ;;
    -h|--help) awk 'NR>1 && /^#/ {sub(/^# ?/, ""); print; next} NR>1 {exit}' "$0"; exit 0 ;;
    *) echo "opção desconhecida: $1" >&2; exit 2 ;;
  esac
done

# Converte o YAML plano em linhas: id|track|type|url|ref|commit
entries() {
  awk '
    function flush() { if (id != "") print id "|" tr "|" ty "|" url "|" ref "|" cm; id=tr=ty=url=ref=cm="" }
    /^- id:/      { flush(); id=$3 }
    /^  track:/   { tr=$2 }
    /^  type:/    { ty=$2 }
    /^  url:/     { sub(/^  url: */, ""); url=$0 }
    /^  ref:/     { r=$2; gsub(/"/, "", r); ref=r }
    /^  commit:/  { cm=$2 }
    END { flush() }
  ' "$MANIFEST"
}

want() { # id track
  local id="$1" tr="$2"
  if [ -n "$ONLY" ]; then [ "$id" = "$ONLY" ]; return; fi
  case "$TRACK" in
    all) return 0 ;;
    default) [ "$tr" != "ref" ] ;;
    A2|B) [ "$tr" = "$TRACK" ] || [ "$tr" = "both" ] ;;
    *) echo "track inválida: $TRACK" >&2; exit 2 ;;
  esac
}

mkdir -p "$DEST"
fail=0
while IFS='|' read -r id tr ty url ref cm; do
  want "$id" "$tr" || continue
  if [ "$ty" = "proprietary" ]; then
    echo "[proprietário] $id: não baixado. Origem: $url (ref $ref)"
    continue
  fi
  if [ "$ty" = "release" ]; then
    echo "[release] $id: binário redistribuível com hash ($cm); baixado pelo componente que o usa. Origem: $url"
    continue
  fi
  if [ "$LIST" = 1 ]; then echo "$id [$tr] $url @ $ref ($cm)"; continue; fi

  dir="$DEST/$id"
  if [ -d "$dir/.git" ] && [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" = "$cm" ]; then
    echo "[ok] $id já está em $cm"; continue
  fi
  echo "[baixando] $id @ $cm"
  mkdir -p "$dir"
  git -C "$dir" init -q
  git -C "$dir" remote remove origin 2>/dev/null || true
  git -C "$dir" remote add origin "$url"
  # Tenta pelo commit; se o servidor não aceitar, busca pela ref e confere.
  if ! git -C "$dir" fetch -q --depth 1 origin "$cm" 2>/dev/null; then
    git -C "$dir" fetch -q --depth 1 origin "$ref"
  fi
  git -C "$dir" checkout -q --detach FETCH_HEAD
  got="$(git -C "$dir" rev-parse HEAD)"
  if [ "$got" != "$cm" ]; then
    echo "[ERRO] $id: esperado $cm, obtido $got (a ref $ref mudou?)" >&2
    fail=1
  else
    echo "[ok] $id verificado"
  fi
done < <(entries)

exit "$fail"
