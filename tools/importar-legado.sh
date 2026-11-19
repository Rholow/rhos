#!/usr/bin/env bash
# importar-legado.sh: traz o RhOS 2.5.0 do seu PC para legado/ deste repositório, com as checagens
# das regras 3 (nada de credenciais) e 4 (nada de binário proprietário). Roda NO SEU PC.
#
#   git clone https://github.com/Rholow/rhos && cd rhos
#   git checkout cloud/importar-legado        # (ou a main, depois do merge)
#   tools/importar-legado.sh /caminho/do/RhOS-2.5.0 [--conversa chat-gpt.md] [--conversa claude-local.md]
#
# --conversa: conversas exportadas (ChatGPT, Claude do PC...) em .md/.txt/.html/.json. Vão para
#   legado/conversas/ e passam pelas mesmas checagens (conversa costuma ter senha/token colado).
#
# O que faz:
#   1. cria a branch importa/rhos-2.5.0 e copia o projeto para legado/, SEM imagens, APKs,
#      firmwares, builds, logs, caches e arquivos de credencial;
#   2. procura o que não pode subir: senhas/tokens em texto, chaves, ELF/APK/imagens, arquivos > 20 MB;
#   3. se achar algo, PARA e mostra a lista (nada é commitado). Se estiver limpo, faz o commit
#      local e mostra o comando de push. O push é você quem faz.
# Funciona em Linux, macOS e WSL/Git Bash (usa rsync se houver, senão cp + limpeza).
# Rollback: git checkout - && git branch -D importa/rhos-2.5.0 (nada sai do seu PC sem o push).
set -euo pipefail
ORIGEM="${1:?uso: tools/importar-legado.sh /caminho/do/projeto [--conversa arquivo]...}"
[ -d "$ORIGEM" ] || { echo "pasta não existe: $ORIGEM" >&2; exit 2; }
shift
CONVERSAS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --conversa) [ -f "${2:-}" ] || { echo "conversa não encontrada: ${2:-}" >&2; exit 2; }
                case "$2" in *.md|*.txt|*.html|*.json) ;; *) echo "conversa deve ser .md, .txt, .html ou .json: $2" >&2; exit 2 ;; esac
                CONVERSAS+=("$2"); shift 2 ;;
    *) echo "opção desconhecida: $1" >&2; exit 2 ;;
  esac
done
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$ROOT/legado"
LIMITE_MB="${LIMITE_MB:-20}"
cd "$ROOT"
[ -z "$(git status --porcelain)" ] || { echo "há mudanças não commitadas aqui; resolva antes" >&2; exit 1; }
[ -e "$DEST" ] && { echo "legado/ já existe; apague ou use outra branch" >&2; exit 1; }

# 1) cópia sem o que nunca entra
EXCLUI=(.git node_modules target build out dist __pycache__ .cache logs rhos/logs
        '*.img' '*.iso' '*.apk' '*.apks' '*.xapk' '*.obb' '*.zip' '*.7z' '*.rar' '*.tar' '*.tar.*' '*.tgz'
        '*.bin' '*.hcd' '*.fw' '*.ko' '*.dtb' '*.dtbo' 'Image' 'Image.gz' 'uImage' '*.deb' '*.rpm'
        '*.so' '*.so.*' '*.dll' '*.exe' '*.o' '*.a' '*.pyc'
        '*.key' '*.pem' '*.p12' '*.keystore' '*.jks' '.env' '.env.*' 'config.vdf' 'loginusers.vdf' 'ssfn*'
        '*.nmconnection' 'wpa_supplicant*.conf' '*token*' '*secret*' '*credential*' '*.log')
mkdir -p "$DEST"
if command -v rsync >/dev/null; then
  args=(); for e in "${EXCLUI[@]}"; do args+=(--exclude="$e"); done
  rsync -a "${args[@]}" "$ORIGEM"/ "$DEST"/
else
  cp -a "$ORIGEM"/. "$DEST"/
  for e in "${EXCLUI[@]}"; do find "$DEST" -name "$e" -prune -exec rm -rf {} + 2>/dev/null || true; done
fi

if [ "${#CONVERSAS[@]}" -gt 0 ]; then
  mkdir -p "$DEST/conversas"
  for c in "${CONVERSAS[@]}"; do cp "$c" "$DEST/conversas/"; done
fi

# 2) checagens (regras 3 e 4)
problemas="$(mktemp)"; trap 'rm -f "$problemas"' EXIT
grep -rIil -E '(password|passwd|senha|api[_-]?key|secret|token|refresh_token|BEGIN (RSA|OPENSSH|EC|PGP) PRIVATE KEY)[[:space:]]*[:=][[:space:]]*["'"'"']?[A-Za-z0-9/+_.-]{8,}' "$DEST" 2>/dev/null \
  | sed 's|^|POSSÍVEL CREDENCIAL: |' >> "$problemas" || true
# e-mails (dado pessoal) nas conversas: avisa para revisar antes de subir
[ -d "$DEST/conversas" ] && grep -rIl -E '[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}' "$DEST/conversas" 2>/dev/null \
  | sed 's|^|E-MAIL NA CONVERSA (dado pessoal, revisar): |' >> "$problemas" || true
find "$DEST" -type f -size +"${LIMITE_MB}"M | sed 's|^|ARQUIVO GRANDE (> '"$LIMITE_MB"' MB): |' >> "$problemas"
while IFS= read -r -d '' f; do
  case "$(head -c 4 "$f" | od -An -tx1 | tr -d ' \n')" in
    7f454c46) echo "BINÁRIO ELF: $f" ;;
    504b0304) case "$f" in *.docx|*.xlsx|*.odt|*.ods|*.jar) ;; *) echo "ARQUIVO ZIP/APK: $f" ;; esac ;;
    4d5a*)    echo "BINÁRIO WINDOWS: $f" ;;
    414e4452) echo "IMAGEM ANDROID: $f" ;;
  esac
done < <(find "$DEST" -type f -print0) >> "$problemas"

if [ -s "$problemas" ]; then
  echo "=== PARADO: estes arquivos não podem subir (regras 3 e 4) ==="
  cat "$problemas"
  echo
  echo "Revise: apague de legado/ o que for binário/credencial (ou é falso alarme: me avise) e rode:"
  echo "  git add legado && git commit -m 'importa RhOS 2.5.0 (legado)'"
  git checkout -q -b importa/rhos-2.5.0 2>/dev/null || true
  exit 3
fi

# 3) commit local (o push é seu)
git checkout -q -b importa/rhos-2.5.0
git add legado
n="$(git diff --cached --name-only | wc -l | tr -d ' ')"
git commit -q -m "importa RhOS 2.5.0 (legado): código do PC, sem binários nem credenciais"
echo "ok: $n arquivos em legado/, commit local feito na branch importa/rhos-2.5.0."
echo "Confira com: git show --stat HEAD | head -50"
echo "Depois suba com: git push -u origin importa/rhos-2.5.0"
