#!/usr/bin/env bash
# Gera THIRD_PARTY.md a partir de manifest/components.yaml (fonte única da verdade).
#   tools/gen-third-party.sh > THIRD_PARTY.md
set -euo pipefail
M="$(cd "$(dirname "$0")/.." && pwd)/manifest/components.yaml"
cat <<'EOF'
# Componentes de terceiros

Gerado por `tools/gen-third-party.sh` a partir de `manifest/components.yaml`. **Não editar à mão.**
Componentes marcados como proprietários nunca entram no Git; são baixados no build por script com hash.

| Componente | Camada | Trilha | Tipo | Licença | Uso no RhOS | Origem | Commit / ref |
|---|---|---|---|---|---|---|---|
EOF
awk '
  function flush() { if (id != "") printf "| %s | %s | %s | %s | %s | %s | %s | `%s` (%s) |\n", id, ly, tr, ty, lic, role, url, substr(cm,1,12), ref; id="" }
  /^- id:/     { flush(); id=$3 }
  /^  layer:/  { ly=$2 }
  /^  track:/  { tr=$2 }
  /^  type:/   { ty=$2 }
  /^  url:/    { sub(/^  url: */, ""); url=$0 }
  /^  ref:/    { r=$0; sub(/^  ref: */, "", r); gsub(/"/, "", r); ref=r }
  /^  commit:/ { cm=$2 }
  /^  license:/{ l=$0; sub(/^  license: */, "", l); gsub(/\|/, "/", l); lic=l }
  /^  role:/   { o=$0; sub(/^  role: */, "", o); gsub(/\|/, "/", o); role=o }
  END { flush() }
' "$M"
