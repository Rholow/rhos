#!/usr/bin/env bash
# Testa tools/importar-legado.sh num repositório temporário com projetos falsos.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
novo_repo() {
  rm -rf "$T/repo"; mkdir -p "$T/repo/tools"; cp "$ROOT/tools/importar-legado.sh" "$T/repo/tools/"
  git -C "$T/repo" init -q; git -C "$T/repo" add -A
  git -C "$T/repo" -c user.name=t -c user.email=t@t commit -q -m base
}
g() { git -C "$T/repo" -c user.name=t -c user.email=t@t "$@"; }
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t

# projeto limpo (+ coisas que devem ser excluídas pelo nome)
P="$T/limpo"; mkdir -p "$P/ui/src" "$P/logs" "$P/out"
echo 'print("RhOS")' > "$P/ui/src/main.py"; echo "aba Início" > "$P/ui/README.md"
echo x > "$P/system.img"; echo x > "$P/app.apk"; echo x > "$P/logs/boot.log"; echo x > "$P/out/build.o"; echo x > "$P/BCM4356A3.hcd"
novo_repo; (cd "$T/repo" && tools/importar-legado.sh "$P" >/dev/null 2>&1); r=$?
check "projeto limpo: termina com sucesso"     0 "$r"
check "branch importa/rhos-2.5.0"              importa/rhos-2.5.0 "$(g branch --show-current)"
check "código entrou"                          sim "$(g show HEAD:legado/ui/src/main.py >/dev/null 2>&1 && echo sim || echo não)"
check "imagem/APK/firmware/log/build ficaram fora" 0 "$(g show --stat --name-only HEAD | grep -cE '\.img|\.apk|\.hcd|boot\.log|build\.o')"
check "nada foi enviado (sem push)"            0 "$(g remote | wc -l | tr -d ' ')"

# projeto com problemas: para e não commita
P="$T/sujo"; mkdir -p "$P/cfg" "$P/bin"
echo 'STEAM_TOKEN = "abcdefghijklmnop123"' > "$P/cfg/conta.conf"
printf '\177ELFxxxx' > "$P/bin/rhos-ui"; head -c 21000000 /dev/zero > "$P/grande.dat"
printf 'PK\003\004apk-disfarcado' > "$P/bin/loja.dat"
novo_repo; set +e; out="$(cd "$T/repo" && tools/importar-legado.sh "$P" 2>&1)"; r=$?; set -e
check "projeto com problemas: para (saída 3)"  3 "$r"
check "acusa a credencial"                     1 "$(echo "$out" | grep -c 'POSSÍVEL CREDENCIAL: .*conta.conf')"
check "acusa o binário ELF"                    1 "$(echo "$out" | grep -c 'BINÁRIO ELF: .*rhos-ui')"
check "acusa o arquivo grande"                 1 "$(echo "$out" | grep -c 'ARQUIVO GRANDE')"
check "acusa o ZIP/APK disfarçado"             1 "$(echo "$out" | grep -c 'ARQUIVO ZIP/APK: .*loja.dat')"
check "nenhum commit novo"                     1 "$(g rev-list --count HEAD)"

# conversas exportadas entram em legado/conversas e são checadas
printf '# Conversa\nO kernel do RhOS...\n' > "$T/chat.md"
novo_repo; (cd "$T/repo" && tools/importar-legado.sh "$T/limpo" --conversa "$T/chat.md" >/dev/null 2>&1); r=$?
check "conversa limpa entra"                   sim "$([ "$r" = 0 ] && g show HEAD:legado/conversas/chat.md >/dev/null 2>&1 && echo sim || echo não)"
printf 'meu e-mail: fulano@exemplo.com\napi_key: "AAAABBBBCCCCDDDD"\n' > "$T/chat2.md"
novo_repo; set +e; out="$(cd "$T/repo" && tools/importar-legado.sh "$T/limpo" --conversa "$T/chat2.md" 2>&1)"; r=$?; set -e
check "conversa com e-mail e chave: para"      3 "$r"
check "acusa o e-mail"                         1 "$(echo "$out" | grep -c 'E-MAIL NA CONVERSA')"
check "acusa a chave"                          1 "$(echo "$out" | grep -c 'POSSÍVEL CREDENCIAL: .*chat2.md')"
check "conversa em formato estranho recusada"  2 "$(cd "$T/repo" && git checkout -q -f master 2>/dev/null || git checkout -q -f main 2>/dev/null; tools/importar-legado.sh "$T/limpo" --conversa "$T/repo/tools/importar-legado.sh" >/dev/null 2>&1; echo $?)"

# não roda com mudanças pendentes
novo_repo; echo x > "$T/repo/sujeira"; set +e; (cd "$T/repo" && tools/importar-legado.sh "$T/limpo" >/dev/null 2>&1); r=$?; set -e
check "recusa com mudanças não commitadas"     1 "$r"
exit $fail
