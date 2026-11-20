#!/usr/bin/env bash
# Testa system/power/rhos-power (ADR 0003, OC seguro) contra um /sys falso.
# As tabelas incluem frequências acima do teto absoluto (CPU 2091 MHz, GPU 921,6 MHz)
# para provar que nenhuma validação, perfil ou arquivo adulterado passa delas.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# padrão: o rhos em Rust (é o que vai na imagem), chamado pelo nome rhos-power; RHOS_BIN_POWER testa outro
if [ -z "${RHOS_BIN_POWER:-}" ] && [ -x "$ROOT/system/rhos/target/release/rhos" ]; then
  RHOS_BIN_POWER="$(mktemp -d)/rhos-power"; ln -s "$ROOT/system/rhos/target/release/rhos" "$RHOS_BIN_POWER"
fi
P="${RHOS_BIN_POWER:-$ROOT/system/power/rhos-power}"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
export RHOS_SYSFS="$T/fs" RHOS_STATE_DIR="$T/state" RHOS_ETC="$T/etc" RHOS_RUN="$T/run"
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado $2, obtido $3"; fail=1; fi; }

mk() { # dock(0/1) temp(m°C) bateria(%) status
  rm -rf "${T:?}/fs" "${T:?}/state" "${T:?}/etc" "${T:?}/run"; mkdir -p "$T/etc" "$T/run"
  for c in 0 1 2 3; do
    d="$T/fs/sys/devices/system/cpu/cpu$c/cpufreq"; mkdir -p "$d"
    echo "204000 714000 918000 1020000 1224000 1428000 1581000 1785000 1963500 2091000" > "$d/scaling_available_frequencies"
    echo 2091000 > "$d/scaling_max_freq"; echo 204000 > "$d/scaling_min_freq"; echo 1020000 > "$d/scaling_cur_freq"
  done
  g="$T/fs/sys/devices/gpu.0/devfreq/57000000.gpu"; mkdir -p "$g"
  echo "76800000 307200000 384000000 460800000 537600000 614400000 691200000 768000000 844800000 921600000" > "$g/available_frequencies"
  echo 921600000 > "$g/max_freq"; echo 0 > "$g/min_freq"; echo 0 > "$g/cur_freq"
  mkdir -p "$T/fs/sys/kernel/tegra_cpufreq"; echo 1 > "$T/fs/sys/kernel/tegra_cpufreq/overclock"
  mkdir -p "$T/fs/sys/class/switch/dp"; echo "${1:-0}" > "$T/fs/sys/class/switch/dp/state"
  for z in 0:CPU-therm 1:GPU-therm 2:PMIC-Die; do
    n=${z%%:*}; mkdir -p "$T/fs/sys/class/thermal/thermal_zone$n"; echo "${z#*:}" > "$T/fs/sys/class/thermal/thermal_zone$n/type"
    echo "${2:-50000}" > "$T/fs/sys/class/thermal/thermal_zone$n/temp"
  done
  echo 100000 > "$T/fs/sys/class/thermal/thermal_zone2/temp"   # PMIC-Die "falso" a 100 °C: deve ser ignorado
  b="$T/fs/sys/class/power_supply/battery"; mkdir -p "$b"; echo Battery > "$b/type"
  echo "${3:-80}" > "$b/capacity"; echo "${4:-Discharging}" > "$b/status"
}
cpu() { cat "$T/fs/sys/devices/system/cpu/cpu${1:-0}/cpufreq/scaling_max_freq"; }
gpu() { cat "$T/fs/sys/devices/gpu.0/devfreq/57000000.gpu/max_freq"; }
validar() { printf 'CPU_PORTATIL_KHZ=%s\nCPU_DOCK_KHZ=%s\nGPU_PORTATIL_HZ=%s\nGPU_DOCK_HZ=%s\n' "$@" > "$T/etc/oc-validado.conf"; }
temp() { for n in 0 1; do echo "$1" > "$T/fs/sys/class/thermal/thermal_zone$n/temp"; done; }
q() { "$P" "$@" 2>/dev/null; }

echo "== fábrica e ausência de validação"
mk 0; q apply
check "padrão é nintendo: CPU"                   1020000   "$(cpu)"
check "padrão é nintendo: GPU portátil"          460800000 "$(gpu)"
check "modo overclock do kernel desligado"       0         "$(cat "$T/fs/sys/kernel/tegra_cpufreq/overclock")"
mk 0; q set desempenho
check "desempenho SEM validação = boost de fábrica no teto do portátil (CPU)" 1581000 "$(cpu)"
check "desempenho SEM validação = fábrica (GPU)" 460800000 "$(gpu)"
mk 1; q set desempenho
check "desempenho SEM validação, dock: GPU 768"  768000000 "$(gpu)"

echo "== com validação"
mk 0; validar 1428000 1785000 537600000 844800000; q set desempenho
check "desempenho portátil validado: CPU"        1428000   "$(cpu 2)"
check "desempenho portátil validado: GPU"        537600000 "$(gpu)"
mk 1; validar 1428000 1785000 537600000 844800000; q set desempenho
check "desempenho dock validado: CPU"            1785000   "$(cpu)"
check "desempenho dock validado: GPU"            844800000 "$(gpu)"
mk 1; validar 1428000 1785000 537600000 844800000; q set equilibrado
check "equilibrado dock: CPU (meio, p/ baixo)"   1224000   "$(cpu)"     # (1020+1785)/2=1402,5 -> 1224
check "equilibrado dock: GPU (meio, p/ baixo)"   768000000 "$(gpu)"     # (768+844,8)/2=806,4 -> 768
mk 0; validar 1428000 1785000 537600000 844800000; q set nintendo
check "nintendo ignora validação"                1020000   "$(cpu)"
mk 0; validar 1428000 1785000 537600000 844800000; q set economia
check "economia: CPU"                            714000    "$(cpu)"
check "economia: GPU"                            307200000 "$(gpu)"

echo "== teto absoluto (validação adulterada)"
mk 0; validar 3000000 3000000 2000000000 2000000000; q set desempenho
check "portátil: CPU presa em 1581"              1581000   "$(cpu)"
check "portátil: GPU presa em 537,6"             537600000 "$(gpu)"
mk 1; validar 3000000 3000000 2000000000 2000000000; q set desempenho
check "dock: CPU presa em 1963 (degrau 1963500)" 1963500   "$(cpu)"
check "dock: GPU presa em 844,8"                 844800000 "$(gpu)"
mk 0; printf 'CPU_PORTATIL_KHZ=$(reboot)\nGPU_PORTATIL_HZ=abc\n' > "$T/etc/oc-validado.conf"; q set desempenho
check "valor não numérico é ignorado (fica o boost de fábrica)" 1581000 "$(cpu)"

echo "== travas"
mk 1 80000; validar 1428000 1785000 537600000 844800000; q set desempenho; q guard --once
check "trava térmica: cai para nintendo (CPU)"   1020000   "$(cpu)"
check "trava térmica: dock GPU 768"              768000000 "$(gpu)"
check "PMIC-Die a 100 °C não dispara sozinho"    sim       "$(mk 1 50000; q guard --once; [ -e "$T/run/guard-termica" ] && echo não || echo sim)"
mk 1 80000; validar 1428000 1785000 537600000 844800000; q set desempenho; q guard --once
temp 60000; RHOS_NOW=1000 q guard --once; RHOS_NOW=1010 q guard --once
check "esfriou só 10 s: trava continua"          1020000   "$(cpu)"
RHOS_NOW=1031 q guard --once
check "esfriou 31 s: volta ao desempenho"        1785000   "$(cpu)"
mk 0 50000 15 Discharging; validar 1428000 1785000 537600000 844800000; q set desempenho; q guard --once
check "bateria 15 % sem carregar: nintendo"      1020000   "$(cpu)"
mk 0 50000 15 Charging; validar 1428000 1785000 537600000 844800000; q set desempenho; q guard --once
check "bateria 15 % carregando: OC permitido"    1428000   "$(cpu)"

echo "== validação travada e outros"
mk 0; mkdir -p "$T/state"; echo "cpu portatil 1581000" > "$T/state/oc-em-teste"; q apply
check "degrau travado vira reprovado"            1         "$(grep -c 'travou: cpu portatil 1581000' "$T/state/oc-reprovado.log")"
check "marcador removido"                        nao       "$([ -e "$T/state/oc-em-teste" ] && echo sim || echo nao)"
mk 0; mkdir -p "$T/state"; echo "turbo" > "$T/state/power-profile"; q apply
check "perfil salvo inválido -> nintendo"        1020000   "$(cpu)"
mk 0; if q set turbo; then r=aceito; else r=recusado; fi
check "perfil desconhecido recusado"             recusado  "$r"
mk 0; "$P" --dry-run apply desempenho >/dev/null 2>&1
check "dry-run não escreve"                      921600000 "$(gpu)"

echo "== trilha B (linux-nx: nouveau, tegra210-emc, dock pelo DRM)"
mkb() { # dock(0/1)
  rm -rf "${T:?}/fs" "${T:?}/state" "${T:?}/etc" "${T:?}/run"; mkdir -p "$T/etc" "$T/run"
  for c in 0 1 2 3; do
    d="$T/fs/sys/devices/system/cpu/cpu$c/cpufreq"; mkdir -p "$d"
    echo "204000 714000 1020000 1224000 1428000 1581000 1785000 1963500 2091000" > "$d/scaling_available_frequencies"
    echo 2091000 > "$d/scaling_max_freq"; echo 204000 > "$d/scaling_min_freq"
  done
  g="$T/fs/sys/class/devfreq/57000000.gpu"; mkdir -p "$g" "$T/fs/sys/class/devfreq/6000c800.actmon"
  echo "76800000 153600000 230400000 307200000 384000000 460800000 537600000 614400000 691200000 768000000 844800000 921600000" > "$g/available_frequencies"
  echo 921600000 > "$g/max_freq"; echo 0 > "$g/min_freq"
  e="$T/fs/sys/kernel/debug/emc"; mkdir -p "$e"
  echo "204000000 1331200000 1600000000 1866000000 2133000000 2400000000" > "$e/available_rates"; echo 2400000000 > "$e/max_rate"
  mkdir -p "$T/fs/sys/class/drm/card0-DSI-1" "$T/fs/sys/class/drm/card0-DP-1"
  echo connected > "$T/fs/sys/class/drm/card0-DSI-1/status"
  if [ "${1:-0}" = 1 ]; then echo connected; else echo disconnected; fi > "$T/fs/sys/class/drm/card0-DP-1/status"
  mkdir -p "$T/fs/sys/class/thermal/thermal_zone0"; echo cpu-thermal > "$T/fs/sys/class/thermal/thermal_zone0/type"; echo 50000 > "$T/fs/sys/class/thermal/thermal_zone0/temp"
  b="$T/fs/sys/class/power_supply/max170xx_battery"; mkdir -p "$b"; echo Battery > "$b/type"; echo 80 > "$b/capacity"; echo Discharging > "$b/status"
}
gpub() { cat "$T/fs/sys/class/devfreq/57000000.gpu/max_freq"; }
emcb() { cat "$T/fs/sys/kernel/debug/emc/max_rate"; }
mkb 0; q apply
check "B nintendo portátil: CPU"                 1020000    "$(cpu)"
check "B nintendo portátil: GPU (nouveau)"       460800000  "$(gpub)"
check "B nintendo: RAM presa na fábrica (1600)"  1600000000 "$(emcb)"
mkb 1; q apply
check "B dock pelo conector DP: GPU 768"         768000000  "$(gpub)"
mkb 1; validar 3000000 3000000 2000000000 2000000000; echo "EMC_HZ=9999999999" >> "$T/etc/oc-validado.conf"; q set desempenho
check "B dock adulterado: CPU presa em 1963,5"   1963500    "$(cpu)"
check "B dock adulterado: GPU presa em 844,8"    844800000  "$(gpub)"
check "B adulterado: RAM presa em 2133"          2133000000 "$(emcb)"
mkb 0; validar 3000000 3000000 2000000000 2000000000; q set desempenho
check "B portátil adulterado: CPU presa em 1581" 1581000    "$(cpu)"
check "B portátil adulterado: GPU presa em 537,6" 537600000 "$(gpub)"
mkb 0; printf 'EMC_HZ=1866000000\n' > "$T/etc/oc-validado.conf"; q set equilibrado
check "B equilibrado: RAM no meio, p/ baixo"     1600000000 "$(emcb)"   # (1600+1866)/2=1733 -> 1600
q set desempenho
check "B desempenho: RAM no validado"            1866000000 "$(emcb)"
mkb 0; check "B sem modo overclock do kernel: nada criado" nao "$(q apply; [ -e "$T/fs/sys/kernel/tegra_cpufreq/overclock" ] && echo sim || echo nao)"

exit $fail
