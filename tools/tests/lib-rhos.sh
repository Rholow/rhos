#!/usr/bin/env bash
# Para os testes de shell: o binário rhos em Rust (system/rhos) chamado pelos nomes antigos, como a imagem
# faz (/usr/libexec/rhos/<nome> -> rhos). Uso, depois de definir ROOT:
#   . "$ROOT/tools/tests/lib-rhos.sh"; P="$(rhos_link rhos-power)"
# Compila o rhos do PC se ainda não existir (cargo build --release). RHOS_BIN: usa outro binário rhos.
rhos_link() {
  local bin="${RHOS_BIN:-$ROOT/system/rhos/target/release/rhos}"
  if [ ! -x "$bin" ]; then
    (cd "$ROOT/system/rhos" && cargo build --release -q) >&2 || { echo "lib-rhos: não compilei o rhos" >&2; return 1; }
  fi
  [ -n "${RHOS_LINKS:-}" ] || RHOS_LINKS="$(mktemp -d)"
  ln -sf "$bin" "$RHOS_LINKS/$1"
  echo "$RHOS_LINKS/$1"
}
