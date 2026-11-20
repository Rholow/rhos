#!/usr/bin/env bash
# RhOS: validação de OC seguro, degrau por degrau, NO PRÓPRIO APARELHO (ADR 0003).
#
#   sudo tools/oc-validate.sh cpu            # valida a CPU no modo atual (portátil ou dock)
#   sudo tools/oc-validate.sh gpu
#   sudo tools/oc-validate.sh emc            # RAM: só se EMC_CAP_FILE estiver em /etc/rhos/power.conf
#   DURACAO=600 sudo tools/oc-validate.sh cpu
#
# Como funciona:
#   1. Para cada frequência da tabela do kernel acima da fábrica e até o teto absoluto,
#      em ordem crescente, fixa min=max nessa frequência e roda um teste de estresse.
#   2. ANTES de cada degrau grava "dominio modo freq" em /var/lib/rhos/oc-em-teste + sync.
#      Se o aparelho travar, no próximo boot o rhos-power registra esse degrau como reprovado.
#   3. Para no primeiro erro: falha do estresse, travamento ou temperatura >= TEMP_ABORTA.
#   4. O teto gravado em /etc/rhos/oc-validado.conf é o último degrau aprovado MENOS UM degrau.
#   5. Ao sair (normal, erro ou Ctrl+C), volta ao perfil salvo pelo rhos-power.
#
# Requisitos: stress-ng (CPU), glmark2 ou GPU_STRESS (GPU), memtester (RAM).
# No portátil, exige carregador conectado (a bateria não é parâmetro de estabilidade).
# Rollback: apagar /etc/rhos/oc-validado.conf desliga todo OC.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
POWER="${RHOS_POWER:-$ROOT/system/power/rhos-power}"
[ -x "$POWER" ] || POWER=/usr/libexec/rhos/rhos-power
SYS="${RHOS_SYSFS:-}/sys"
STATE_DIR="${RHOS_STATE_DIR:-/var/lib/rhos}"
ETC="${RHOS_ETC:-/etc/rhos}"
RUN="${RHOS_RUN:-/run/rhos}"
DOM="${1:-}"
DURACAO="${DURACAO:-300}"            # segundos por degrau
TEMP_ABORTA="${TEMP_ABORTA:-85000}"  # m°C: aborta o degrau (reprovado por temperatura)
CPU_STRESS="${CPU_STRESS:-stress-ng --cpu 4 --cpu-method matrixprod --verify --timeout ${DURACAO}s}"
GPU_STRESS="${GPU_STRESS:-glmark2-es2 --run-forever}"
EMC_STRESS="${EMC_STRESS:-memtester 1024M 1}"
DMESG="${RHOS_DMESG:-dmesg}"     # testes trocam o comando

# Mesmos números do rhos-power (ADR 0003)
F_CPU=1020000; F_GPU_P=460800000; F_GPU_D=768000000; F_EMC=1600000000
A_CPU_P=1581000; A_CPU_D=1963500; A_GPU_P=537600000; A_GPU_D=844800000; A_EMC=2133000000

MARK="$STATE_DIR/oc-em-teste"; FAIL_LOG="$STATE_DIR/oc-reprovado.log"
LOCK="$RUN/oc-validate.lock"; VALID="$ETC/oc-validado.conf"
OUTDIR="$STATE_DIR/oc-validacao"; mkdir -p "$OUTDIR" "$RUN" "$ETC"
REL="$OUTDIR/$(date +%Y%m%d-%H%M%S)-$DOM.log"
say() { echo "oc-validate: $*" | tee -a "$REL" >&2; }

case "$DOM" in cpu|gpu|emc) ;; *) awk 'NR>1 && /^#/ {sub(/^# ?/, ""); print; next} NR>1 {exit}' "$0"; exit 2 ;; esac
[ -e "$LOCK" ] && { say "outra validação já está rodando ($LOCK)"; exit 1; }

docked() { # 4.9: classe switch "dp" · linux-nx: conector DRM DP-*
  if [ -r "$SYS/class/switch/dp/state" ]; then [ "$(cat "$SYS/class/switch/dp/state")" = 1 ]; return; fi
  local c; for c in "$SYS"/class/drm/card*-DP-*/status; do [ "$(cat "$c" 2>/dev/null)" = connected ] && return 0; done; return 1
}
if docked; then MODO=dock; else MODO=portatil; fi
charging() {
  local d; for d in "$SYS"/class/power_supply/*; do
    [ "$(cat "$d/type" 2>/dev/null)" = Battery ] || continue
    case "$(cat "$d/status" 2>/dev/null)" in Charging|Full) return 0 ;; esac
  done; return 1
}
if [ "$MODO" = portatil ] && ! charging && [ -z "${RHOS_IGNORA_CARREGADOR:-}" ]; then
  say "conecte o carregador para validar no modo portátil"; exit 1
fi

max_temp() {
  local z t ty b=0
  for z in "$SYS"/class/thermal/thermal_zone*; do
    ty="$(cat "$z/type" 2>/dev/null || true)"
    case "$ty" in *PMIC*|*pmic*|*fan*|*Fan*|*battery*|*Battery*|*charger*) continue ;; esac
    t="$(cat "$z/temp" 2>/dev/null || echo 0)"; case "$t" in *[!0-9]*) continue ;; esac
    [ "$t" -gt "$b" ] && b="$t"
  done; echo "$b"
}

# Domínio -> arquivos e limites
gpu_dir="$SYS/devices/gpu.0/devfreq/57000000.gpu"           # 4.9 (nvgpu)
[ -d "$gpu_dir" ] || gpu_dir="$SYS/class/devfreq/57000000.gpu"  # linux-nx (nouveau)
conf_path() { [ -r "$ETC/power.conf" ] || return 0; sed -n -E "s/^$1=(\/sys\/[^[:space:]]+).*/\1/p" "$ETC/power.conf" | tail -1; }
emc_cap="$(conf_path EMC_CAP_FILE)"
emc_tab="$(conf_path EMC_TABLE_FILE)"
if [ -z "$emc_cap" ] && [ -e "$SYS/kernel/debug/emc/max_rate" ]; then   # linux-nx: tegra210-emc
  emc_cap="/sys/kernel/debug/emc/max_rate"; emc_tab="${emc_tab:-/sys/kernel/debug/emc/available_rates}"
fi
case "$DOM:$MODO" in
  cpu:portatil) TAB="$SYS/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies"; PISO=$F_CPU; TETO=$A_CPU_P; KEY=CPU_PORTATIL_KHZ; STRESS="$CPU_STRESS" ;;
  cpu:dock)     TAB="$SYS/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies"; PISO=$F_CPU; TETO=$A_CPU_D; KEY=CPU_DOCK_KHZ; STRESS="$CPU_STRESS" ;;
  gpu:portatil) TAB="$gpu_dir/available_frequencies"; PISO=$F_GPU_P; TETO=$A_GPU_P; KEY=GPU_PORTATIL_HZ; STRESS="$GPU_STRESS" ;;
  gpu:dock)     TAB="$gpu_dir/available_frequencies"; PISO=$F_GPU_D; TETO=$A_GPU_D; KEY=GPU_DOCK_HZ; STRESS="$GPU_STRESS" ;;
  emc:*)        [ -n "$emc_cap" ] || { say "EMC_CAP_FILE não configurado em $ETC/power.conf: OC de RAM ainda não é possível"; exit 1; }
                TAB="${RHOS_SYSFS:-}$emc_tab"; PISO=$F_EMC; TETO=$A_EMC; KEY=EMC_HZ; STRESS="$EMC_STRESS" ;;
esac
[ -r "$TAB" ] || { say "tabela de frequências não encontrada: $TAB"; exit 1; }

pin() { # fixa o domínio numa frequência
  local f="$1" d
  case "$DOM" in
    cpu) for d in "$SYS"/devices/system/cpu/cpu[0-9]*/cpufreq; do
           echo "$f" > "$d/scaling_max_freq"; echo "$f" > "$d/scaling_min_freq"; done ;;
    gpu) echo "$f" > "$gpu_dir/max_freq"; echo "$f" > "$gpu_dir/min_freq" ;;
    emc) echo "$f" > "${RHOS_SYSFS:-}$emc_cap" ;;
  esac
}
unpin() { # devolve o piso mínimo para a tabela
  local d
  case "$DOM" in
    cpu) for d in "$SYS"/devices/system/cpu/cpu[0-9]*/cpufreq; do
           echo "$(awk '{print $1}' "$d/scaling_available_frequencies")" > "$d/scaling_min_freq"; done ;;
    gpu) echo 0 > "$gpu_dir/min_freq" ;;
  esac
}
cleanup() { unpin 2>/dev/null || true; rm -f "$LOCK"; "$POWER" apply >/dev/null 2>&1 || true; }
trap cleanup EXIT INT TERM

# Já reprovado antes? Não sobe a partir dele.
limite_reprovado() {
  [ -r "$FAIL_LOG" ] || { echo ""; return; }
  grep -o -E "travou: $DOM $MODO [0-9]+|reprovado: $DOM $MODO [0-9]+" "$FAIL_LOG" | awk '{print $NF}' | sort -n | head -1
}
LIM="$(limite_reprovado)"

DEGRAUS="$(tr ' ' '\n' < "$TAB" | grep -E '^[0-9]+$' | sort -n | awk -v p="$PISO" -v t="$TETO" '$1>p && $1<=t')"
[ -n "$LIM" ] && DEGRAUS="$(echo "$DEGRAUS" | awk -v l="$LIM" '$1<l')"
[ -n "$DEGRAUS" ] || { say "nenhum degrau acima da fábrica para testar (teto $TETO, reprovado em ${LIM:-nenhum})"; exit 0; }

: > "$LOCK"
say "domínio=$DOM modo=$MODO degraus=$(echo $DEGRAUS) duração=${DURACAO}s aborta>=${TEMP_ABORTA} m°C"
aprovados=()
for f in $DEGRAUS; do
  # só as mensagens do kernel geradas DURANTE este degrau contam (um erro antigo do boot ou de outro
  # degrau não pode reprovar um degrau estável)
  linhas_antes="$($DMESG 2>/dev/null | wc -l || true)"   # sem permissão de ler: 0 (não derruba)
  echo "$DOM $MODO $f" > "$MARK"; sync
  pin "$f"
  say "testando $f ..."
  set +e
  ( eval "timeout $DURACAO $STRESS" ) >>"$REL" 2>&1 & pid=$!
  quente=0; pico=0
  while kill -0 "$pid" 2>/dev/null; do
    t="$(max_temp)"; [ "$t" -gt "$pico" ] && pico="$t"
    if [ "$t" -ge "$TEMP_ABORTA" ]; then quente=1; kill "$pid" 2>/dev/null; break; fi
    sleep "${RHOS_POLL:-2}"
  done
  wait "$pid"; rc=$?
  set -e
  # timeout devolve 124 quando o estresse "para sempre" chega ao fim: isso é sucesso
  if [ "$quente" = 1 ]; then motivo="temperatura $pico m°C"
  elif [ "$rc" = 0 ] || [ "$rc" = 124 ]; then motivo=""
  else motivo="estresse falhou (rc=$rc)"; fi
  if $DMESG 2>/dev/null | tail -n +"$((linhas_antes + 1))" | grep -q -i -E 'nvgpu.*(error|timeout|fault)|nouveau.*(error|timeout|fault)|mmu fault|kernel bug|oops'; then motivo="${motivo:+$motivo; }erro no dmesg"; fi
  rm -f "$MARK"; sync
  if [ -n "$motivo" ]; then
    echo "$(date -Iseconds 2>/dev/null || date) reprovado: $DOM $MODO $f ($motivo)" >> "$FAIL_LOG"
    say "REPROVADO em $f: $motivo (pico $pico m°C)"; break
  fi
  say "aprovado $f (pico $pico m°C)"; aprovados+=("$f")
done

n=${#aprovados[@]}
if [ "$n" -ge 2 ]; then teto="${aprovados[$((n-2))]}"   # margem de um degrau
else teto="$PISO"; fi
# grava/atualiza só a chave deste domínio+modo
touch "$VALID"; grep -v "^$KEY=" "$VALID" > "$VALID.tmp" || true
echo "$KEY=$teto" >> "$VALID.tmp"; mv "$VALID.tmp" "$VALID"
say "resultado: $KEY=$teto (aprovados: ${aprovados[*]:-nenhum}; margem de 1 degrau)"
say "relatório: $REL"
