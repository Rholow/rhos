#!/usr/bin/env bash
# Testa services/steam-runtime/rhos-steam-cliente com um CDN falso (file://) e lista falsa.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
C="${RHOS_BIN_STEAM_CLIENTE:-$ROOT/services/steam-runtime/rhos-steam-cliente}"  # outra implementação (o rhos em Rust)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
export RHOS_STEAM_CDN="file://$T/cdn" RHOS_STEAM_ROOT="$T/Steam" RHOS_CACHE="$T/cache" RHOS_STEAM_LISTA="$T/lista"
mkdir -p "$T/cdn"
zipa() { # arquivo-no-cdn caminho-dentro conteúdo [caminho-extra]
  python3 -I -c '
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1], "w")
# igual aos zips da Valve: feitos num sistema "MS-DOS" (create_system 0), tudo em 0666
i = zipfile.ZipInfo(sys.argv[2]); i.external_attr = 0o100666 << 16; i.create_system = 0
z.writestr(i, sys.argv[3])
for extra in sys.argv[4:]: z.writestr(extra, "x")
z.close()' "$T/cdn/$1" "$2" "$3" "${@:4}"
}
linha() { printf '%s | %s | %s | %s\n' "$1" "$2" "$(sha256sum "$T/cdn/$2" | cut -d' ' -f1)" "$(stat -c %s "$T/cdn/$2")"; }
zipa steam_linuxarm64.zip.aaa steamrtarm64/steam '#!/bin/sh'
zipa bins_linuxarm64.zip.bbb linuxarm64/steamclient.so 'ELF'
# separador "\" como nos zips reais (ex.: "steamrtarm64\libs\libcurl.so", pasta "steamrtarm64\libs/")
python3 -I -c '
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1], "w")
for nome, dados in (("steamrtarm64\\libs/", b""), ("steamrtarm64\\libs\\libcurl.so", b"\x7fELF-lib"), ("steamrtarm64\\builddate.txt", b"2026")):
    i = zipfile.ZipInfo(nome); i.create_system = 0
    i.external_attr = ((0o40000 if nome.endswith("/") else 0o100666) << 16)
    z.writestr(i, dados)
z.close()' "$T/cdn/bins_linuxarm64_linuxarm64.zip.ccc"
{ echo "# teste"; linha steam_linuxarm64 steam_linuxarm64.zip.aaa; linha bins_linuxarm64 bins_linuxarm64.zip.bbb; linha bins_linuxarm64_linuxarm64 bins_linuxarm64_linuxarm64.zip.ccc; } > "$T/lista"

"$C" instalar 2>/dev/null
check "entrada do cliente instalada"             "#!/bin/sh" "$(cat "$T/Steam/steamrtarm64/steam")"
check "entrada executável (script, mesmo com 0666 no zip)" sim "$([ -x "$T/Steam/steamrtarm64/steam" ] && echo sim || echo não)"
check "pacote de bins extraído"                  ELF "$(cat "$T/Steam/linuxarm64/steamclient.so")"
check "separador \\ vira pasta"                   sim "$([ -f "$T/Steam/steamrtarm64/libs/libcurl.so" ] && echo sim || echo não)"
check "nenhum nome com \\ no disco"               0   "$(find "$T/Steam" -name '*\\*' | wc -l)"
check "ELF fica executável"                      755 "$(stat -c %a "$T/Steam/steamrtarm64/libs/libcurl.so")"
check "dado fica 644 (nunca 666)"                644 "$(stat -c %a "$T/Steam/steamrtarm64/builddate.txt")"
check "atualização bloqueada (steam.cfg)"        1   "$(grep -c '^BootStrapperInhibitAll=enable' "$T/Steam/steam.cfg")"
check "canal fixado em publicbeta"               publicbeta "$(cat "$T/Steam/package/beta")"
check "estado: bloqueado"                        0   "$("$C" estado >/dev/null 2>&1; echo $?)"
check "conferir o cache sem rede"                0   "$("$C" conferir >/dev/null 2>&1; echo $?)"

# pacote adulterado no CDN: recusa e não escreve nada novo
rm -rf "$T/Steam" "$T/cache"; printf 'lixo' >> "$T/cdn/bins_linuxarm64.zip.bbb"
if "$C" instalar 2>/dev/null; then r=aceitou; else r=recusou; fi
check "SHA-256 diferente da lista: recusa"       recusou "$r"
check "nada instalado antes de conferir tudo"    não "$([ -e "$T/Steam" ] && echo sim || echo não)"

# zip com caminho perigoso
zipa bins_linuxarm64.zip.bbb linuxarm64/ok 'x' '../../fora.txt'
{ echo "# teste"; linha bins_linuxarm64 bins_linuxarm64.zip.bbb; } > "$T/lista"
if "$C" instalar 2>/dev/null; then r=aceitou; else r=recusou; fi
check "zip com ../ recusado"                     recusou "$r"
check "nada escrito fora"                        não "$([ -e "$T/fora.txt" ] && echo sim || echo não)"

printf 'x | ../x | %064d | 1\n' 0 > "$T/lista"
check "lista com nome perigoso recusada"         1 "$("$C" instalar >/dev/null 2>&1; echo $?)"
check "estado sem instalação avisa"              1 "$(RHOS_STEAM_ROOT="$T/nada" "$C" estado >/dev/null 2>&1; echo $?)"
# a lista real do repositório é bem formada (35 pacotes da build 1776387948)
check "lista real: 35 pacotes válidos"           35 "$(grep -cE '^[a-z0-9_]+ \| [A-Za-z0-9_.]+ \| [0-9a-f]{64} \| [0-9]+$' "$ROOT/services/steam-runtime/cliente-steam-1776387948.lista")"
exit $fail
