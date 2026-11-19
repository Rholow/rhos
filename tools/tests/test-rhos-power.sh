#!/usr/bin/env bash
# Testa system/power/rhos-power contra um /sys falso, com tabelas que incluem
# frequências de overclock (1963 MHz de CPU, 844,8 MHz de GPU) para provar que os tetos seguram.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
P="$ROOT/system/power/rhos-power"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
export RHOS_SYSFS="$T/fs" RHOS_STATE_DIR="$T/state"
fail=0
check() { # descrição esperado obtido
  if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado $2, obtido $3"; fail=1; fi
}

mk() {
  rm -rf "$T/fs" "$T/state"
  for c in 0 1 2 3; do
    d="$T/fs/sys/devices/system/cpu/cpu$c/cpufreq"; mkdir -p "$d"
    echo "204000 408000 714000 918000 1020000 1224000 1581000 1963000" > "$d/scaling_available_frequencies"
    echo 1963000 > "$d/scaling_max_freq"; echo 1020000 > "$d/scaling_cur_freq"
  done
  g="$T/fs/sys/devices/gpu.0/devfreq/57000000.gpu"; mkdir -p "$g"
  echo "76800000 153600000 307200000 384000000 460800000 537600000 614400000 768000000 844800000" > "$g/available_frequencies"
  echo 844800000 > "$g/max_freq"; echo 0 > "$g/min_freq"; echo 0 > "$g/cur_freq"
  mkdir -p "$T/fs/sys/kernel/tegra_cpufreq"; echo 1 > "$T/fs/sys/kernel/tegra_cpufreq/overclock"
  mkdir -p "$T/fs/sys/class/switch/dp"; echo "${1:-0}" > "$T/fs/sys/class/switch/dp/state"
}
cpu() { cat "$T/fs/sys/devices/system/cpu/cpu${1:-0}/cpufreq/scaling_max_freq"; }
gpu() { cat "$T/fs/sys/devices/gpu.0/devfreq/57000000.gpu/max_freq"; }

mk 0; "$P" apply desempenho 2>/dev/null
check "desempenho portátil: CPU no teto"   1020000   "$(cpu 3)"
check "desempenho portátil: GPU no teto"   460800000 "$(gpu)"
check "overclock do kernel desligado"      0         "$(cat "$T/fs/sys/kernel/tegra_cpufreq/overclock")"

mk 1; "$P" apply desempenho 2>/dev/null
check "desempenho no dock: GPU 768"        768000000 "$(gpu)"
check "desempenho no dock: CPU no teto"    1020000   "$(cpu 0)"

mk 0; "$P" set economia 2>/dev/null
check "economia portátil: CPU"             714000    "$(cpu 1)"
check "economia portátil: GPU"             307200000 "$(gpu)"
check "perfil salvo"                       economia  "$(cat "$T/state/power-profile")"
"$P" apply 2>/dev/null
check "apply sem argumento usa o salvo"    307200000 "$(gpu)"

mk 0; "$P" apply equilibrado 2>/dev/null
check "equilibrado portátil: GPU"          384000000 "$(gpu)"

# perfil adulterado no arquivo de estado cai para o padrão seguro
mk 0; mkdir -p "$T/state"; echo "overclock" > "$T/state/power-profile"; "$P" apply 2>/dev/null
check "estado inválido -> equilibrado"     918000    "$(cpu 0)"

# perfil desconhecido é recusado
mk 0; if "$P" set turbo 2>/dev/null; then check "perfil desconhecido recusado" recusado aceito; else check "perfil desconhecido recusado" recusado recusado; fi

# tabela sem o degrau exato: arredonda para baixo, nunca para cima
mk 0; echo "204000 1000000 1100000" > "$T/fs/sys/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies"
"$P" apply desempenho 2>/dev/null
check "arredonda para baixo"               1000000   "$(cpu 0)"

# dry-run não escreve
mk 0; "$P" --dry-run apply desempenho >/dev/null 2>&1
check "dry-run não escreve"                844800000 "$(gpu)"

exit $fail
