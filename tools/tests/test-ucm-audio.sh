#!/usr/bin/env bash
# Testa o UCM do áudio da trilha B: o alsaucm real lê tudo (verbo e dispositivos) e, se houver a
# árvore do kernel (RHOS_KERNEL_NX), todo controle usado existe no código.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
command -v alsaucm >/dev/null || { echo "info alsaucm ausente (apt install alsa-utils): teste pulado"; exit 0; }

# raiz mínima do UCM2 (sem placa: o nome aberto vira a pasta)
mkdir -p "$T/ucm2/rhos-teste"
printf 'Syntax 4\nUseCasePath.legacy {\n\tDirectory "${OpenName}"\n\tFile "${OpenName}.conf"\n}\n' > "$T/ucm2/ucm.conf"
cp -r "$ROOT/system/audio/ucm2/." "$T/ucm2/"
cp "$T/ucm2/conf.d/tegra-ape/Nintendo Switch.conf" "$T/ucm2/rhos-teste/rhos-teste.conf"
sed -i 's/hw:\${CardId}/hw:0/' "$T/ucm2/Tegra/nintendo-switch/HiFi.conf"   # sem placa real
u() { ALSA_CONFIG_UCM2="$T/ucm2" alsaucm -c rhos-teste "$@" 2>/dev/null; }

check "alsaucm lê o verbo HiFi"             "HiFi" "$(u list _verbs | awk '/0: /{print $2}')"
check "dispositivos"                        "Headphones Speaker Headset" "$(u list _devices/HiFi | awk '/^ *[0-9]+: /{print $2}' | xargs)"
check "fone e alto-falante em conflito"     "2"    "$(u dump text | grep -c 'ConflictingDevices')"
check "jack do fone (hp-det-gpios)"         "2"    "$(u dump text | grep -c 'JackControl "Headphones Jack"')"
check "fone com prioridade sobre o alto-falante" "200 100" "$(u dump text | grep -oP 'PlaybackPriority \K[0-9]+' | xargs)"

if [ -n "${RHOS_KERNEL_NX:-}" ]; then
  if "$ROOT/tools/audio/verificar-ucm.sh" "$RHOS_KERNEL_NX" "$ROOT/system/audio/ucm2/Tegra/nintendo-switch/HiFi.conf" >/dev/null; then r=ok; else r=falta; fi
  check "todo controle existe no linux-nx"  ok "$r"
else
  echo "info RHOS_KERNEL_NX não definido: conferência contra o código do kernel pulada"
fi
exit $fail
