#!/usr/bin/env bash
# Chaves do cache do GitHub Actions: cada parte compilada vale enquanto o código dela for o mesmo (C9-11).
# Imprime "nome=chave", uma por linha (vai direto para o GITHUB_OUTPUT). Lê o último commit, não a pasta.
# Usado pelo build.yml e pelo rhemu.yml: os dois têm de chegar na mesma chave do rhemu.nro.
set -euo pipefail
cd "$(dirname "$0")/.."
tudo() {  # hash do conteúdo dos caminhos no commit atual, sem os .md
  { git ls-tree -r HEAD -- "$@" | grep -vE '\.md$' || true; } | sha256sum | cut -c1-40
}
h() {  # o mesmo, sem os testes: mudar um teste não recompila o app
  { git ls-tree -r HEAD -- "$@" | grep -vE '\.md$|/testes/' || true; } | sha256sum | cut -c1-40
}
git cat-file -e HEAD:rhpack/terceiros.lock   # tem o digest das imagens do devkitPro
imagem() { git show HEAD:rhpack/terceiros.lock | grep -A1 "\"$1\"" | sha256sum | cut -c1-8; }
a64="$(imagem devkitpro/devkita64)" arm="$(imagem devkitpro/devkitarm)"
echo "rhboot=rhpack-rhboot-$arm-$(h rhpack/apps/rhboot tools/compilar.sh)"
# O RH Transfer lê a lista dos consoles do rhemu/consoles.json; o rhpack/apps/comum tem o nuvem_ini.c (D3-12, D3-17).
echo "nros=rhpack-nros-$a64-$(h rhpack/apps/rhlauncher rhpack/apps/rhtransfer rhpack/apps/rhsetup rhpack/apps/comum rhpack/apps/rhuvok \
  rhpack/sd-overlay/switch/rh-launcher rhemu/consoles.json tools/compilar.sh)"
echo "rhemu=rhpack-rhemu-$a64-$(h rhemu/src rhemu/include rhemu/third_party rhemu/patches rhemu/cmake rhemu/pack \
  rhemu/tools rhemu/CMakeLists.txt rhemu/CMakePresets.json tools/compilar.sh)"
echo "testes=rhpack-testes-$(tudo rhpack tools rhemu/consoles.json .github/workflows/build.yml)"
# Os 5 forwarders (D3-5): só o que muda um .nsp. Os scripts e o workflow que os montam, o ícone do RH Launcher, a
# imagem do devkitPro (ícone da libnx), as ferramentas fixadas (nx-hbloader, hactool) e os .nro de terceiros de onde
# vêm os ícones (a tabela APPS do forwarders_ci.py também tem nomes, Title IDs e caminhos dos .nro). O rhemu.nro não
# entra: o forwarder só abre o caminho dele. Nada da chave nem do segredo PROD_KEYS entra na chave do cache.
fwd_lock() {
  python3 -I -c '
import ast, json, subprocess
def mostrar(c):
    r = subprocess.run(["git", "show", "HEAD:" + c], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else ""
lock = json.loads(mostrar("rhpack/terceiros.lock") or "{}")
apps = {}
for no in ast.parse(mostrar("rhpack/tools/forwarders_ci.py")).body:
    if isinstance(no, ast.Assign) and getattr(no.targets[0], "id", "") == "APPS":
        apps = ast.literal_eval(no.value)
icones = sorted(a["icone"][1] for a in apps.values() if a["icone"][0] == "pack")
print(json.dumps({"ferramentas": lock.get("ferramentas", []),
                  "icones": [x for x in lock.get("itens", []) if x.get("nome") in icones]}, sort_keys=True))'
}
echo "forwarders=rhpack-forwarders-$a64-$({ git ls-tree -r HEAD -- rhpack/tools/forwarder.py rhpack/tools/nsp_pack.py \
  rhpack/tools/forwarders_ci.py .github/workflows/forwarders.yml rhpack/apps/rhlauncher/forwarder | grep -vE '\.md$' || true
  fwd_lock; } | sha256sum | cut -c1-40)"
