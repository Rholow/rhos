#!/usr/bin/env bash
# Testa o rhos oc-validar (Rust) com /sys falso e estresse simulado.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tools/tests/lib-rhos.sh"
V="${RHOS_BIN_OC:-$(rhos_link rhos-oc-validar)}"  # o rhos em Rust (RHOS_BIN_OC: outro)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
export RHOS_SYSFS="$T/fs" RHOS_STATE_DIR="$T/state" RHOS_ETC="$T/etc" RHOS_RUN="$T/run" RHOS_POLL=0.1 DURACAO=2
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
mk() {
  rm -rf "${T:?}/fs" "${T:?}/state" "${T:?}/etc" "${T:?}/run"
  for c in 0 1; do d="$T/fs/sys/devices/system/cpu/cpu$c/cpufreq"; mkdir -p "$d"
    echo "204000 1020000 1224000 1428000 1581000 1785000 1963500 2091000" > "$d/scaling_available_frequencies"
    echo 1020000 > "$d/scaling_max_freq"; echo 204000 > "$d/scaling_min_freq"; done
  mkdir -p "$T/fs/sys/class/switch/dp"; echo "${1:-1}" > "$T/fs/sys/class/switch/dp/state"
  mkdir -p "$T/fs/sys/class/thermal/thermal_zone0"; echo CPU-therm > "$T/fs/sys/class/thermal/thermal_zone0/type"; echo 50000 > "$T/fs/sys/class/thermal/thermal_zone0/temp"
  b="$T/fs/sys/class/power_supply/battery"; mkdir -p "$b"; echo Battery > "$b/type"; echo "${2:-Charging}" > "$b/status"; echo 90 > "$b/capacity"
}
key() { sed -n "s/^$1=//p" "$T/etc/oc-validado.conf" 2>/dev/null; }
# dmesg falso: o que estiver em $T/dmesg (o estresse pode acrescentar linhas)
printf '#!/bin/sh\ncat "%s/dmesg" 2>/dev/null\n' "$T" > "$T/dmesg.sh"; chmod +x "$T/dmesg.sh"; export RHOS_DMESG="$T/dmesg.sh"

# dock: tudo passa até o teto 1963,5 -> teto = 1785 (margem de 1 degrau); 2091 nem é testado
mk 1; CPU_STRESS="true" "$V" cpu 2>/dev/null
check "dock, tudo aprovado: teto com margem" 1785000 "$(key CPU_DOCK_KHZ)"
check "1963,5 testado, 2091 nunca"           "1963500 -" "$(grep -q 'testando 1963500' "$T"/state/oc-validacao/*.log && echo 1963500 || echo falta) $(grep -q 'testando 2091000' "$T"/state/oc-validacao/*.log && echo 2091000 || echo -)"
check "lock removido ao final"               nao     "$([ -e "$T/run/oc-validate.lock" ] && echo sim || echo nao)"

# estresse falha a partir de 1581: aprovados 1224,1428 -> teto 1224
mk 1; CPU_STRESS='sh -c "[ \$(cat $RHOS_SYSFS/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq) -lt 1581000 ]"' "$V" cpu 2>/dev/null
check "falha em 1581: teto 1224"             1224000 "$(key CPU_DOCK_KHZ)"
check "reprovação registrada"                1       "$(grep -c 'reprovado: cpu dock 1581000' "$T/state/oc-reprovado.log")"
# rodar de novo não testa de 1581 para cima
CPU_STRESS="true" "$V" cpu 2>/dev/null
check "não sobe além do reprovado"           1224000 "$(key CPU_DOCK_KHZ)"

# temperatura de aborto
mk 1; CPU_STRESS='sh -c "echo 90000 > $RHOS_SYSFS/sys/class/thermal/thermal_zone0/temp; sleep 1"' "$V" cpu 2>/dev/null || true
check "temperatura alta reprova o 1º degrau"  1020000 "$(key CPU_DOCK_KHZ)"
check "motivo térmico registrado"            1       "$(grep -c 'temperatura' "$T/state/oc-reprovado.log")"

# portátil sem carregador: recusa
mk 0 Discharging; if CPU_STRESS=true "$V" cpu 2>/dev/null; then r=rodou; else r=recusou; fi
check "portátil sem carregador recusa"       recusou "$r"
# portátil com carregador: teto absoluto 1581 -> aprovados 1224,1428,1581 -> 1428
mk 0 Charging; CPU_STRESS=true "$V" cpu 2>/dev/null
check "portátil: respeita teto 1581, margem" 1428000 "$(key CPU_PORTATIL_KHZ)"
# o rhos-power usa o valor validado
"$(rhos_link rhos-power)" set desempenho >/dev/null 2>&1 || true   # sem GPU no /sys falso: aviso esperado
check "rhos-power aplica o validado"         1428000 "$(cat "$T/fs/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq")"
# EMC sem controle configurado: recusa
mk 1; if "$V" emc 2>/dev/null; then r=rodou; else r=recusou; fi
check "EMC sem controle configurado recusa"  recusou "$r"
# trilha B: dock pelo conector DP do DRM, RAM pelo debugfs do tegra210-emc
mkb() {
  mk 0 Charging; rm -rf "$T/fs/sys/class/switch"
  mkdir -p "$T/fs/sys/class/drm/card0-DP-1"; echo "$1" > "$T/fs/sys/class/drm/card0-DP-1/status"
  e="$T/fs/sys/kernel/debug/emc"; mkdir -p "$e"; echo "204000000 1600000000 1866000000 2133000000 2400000000" > "$e/available_rates"; echo 1600000000 > "$e/max_rate"
}
mkb connected; CPU_STRESS=true "$V" cpu 2>/dev/null
check "B: dock detectado pelo DRM"           1785000 "$(key CPU_DOCK_KHZ)"
mkb connected; EMC_STRESS=true "$V" emc 2>/dev/null
check "B: RAM validada sem power.conf, margem" 1866000000 "$(key EMC_HZ)"   # aprovados 1866, 2133 -> margem 1866; 2400 nunca
check "B: 2400 nunca testado"                nao "$(grep -q 'testando 2400000000' "$T"/state/oc-validacao/*.log && echo sim || echo nao)"

# dmesg: erro antigo (do boot) não reprova; erro novo durante o degrau reprova
mk 1; echo "nouveau 57000000.gpu: firmware error (do boot)" > "$T/dmesg"; CPU_STRESS="true" "$V" cpu 2>/dev/null
check "erro antigo no dmesg não reprova"     1785000 "$(key CPU_DOCK_KHZ)"
mk 1; : > "$T/dmesg"
CPU_STRESS='sh -c "[ \$(cat $RHOS_SYSFS/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq) -lt 1428000 ] || echo \"nouveau: mmu fault\" >> '"$T"'/dmesg"' "$V" cpu 2>/dev/null
check "erro novo no dmesg reprova o degrau"  1020000 "$(key CPU_DOCK_KHZ)"   # aprovado só 1224 -> sem margem: fábrica
check "motivo dmesg registrado"              1       "$(grep -c 'reprovado: cpu dock 1428000 (erro no dmesg)' "$T/state/oc-reprovado.log")"
rm -f "$T/dmesg"

exit $fail
