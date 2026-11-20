#!/usr/bin/env bash
# RhOS: coleta de diagnóstico (SÓ LEITURA). Não muda nenhuma configuração do sistema.
#
# Uso no Switch:
#   sudo tools/collect-logs.sh            # tudo
#   sudo tools/collect-logs.sh gpu bt     # só algumas áreas: base gpu bt wifi steam android power
#   LOGDIR=/caminho sudo tools/collect-logs.sh
#
# Saída: <LOGDIR>/coleta-AAAAMMDD-HHMMSS/ + um .tar.gz ao lado.
# LOGDIR padrão: a primeira pasta "rhos/logs" encontrada nos pontos de montagem
# (o cartão), senão /var/log/rhos.
#
# Privacidade: NÃO copia credenciais. Arquivos de login do Steam (config.vdf,
# loginusers.vdf, ssfn*), contas Google, senhas de Wi-Fi e chaves SSH são ignorados,
# e as saídas passam por um filtro que mascara psk/senha/token.
#
# Rollback: não há o que desfazer; o script só cria arquivos dentro de LOGDIR.
set -uo pipefail

AREAS="${*:-base gpu bt wifi steam android power audio relogio}"
TS="$(date +%Y%m%d-%H%M%S)"

find_logdir() {
  [ -n "${LOGDIR:-}" ] && { echo "$LOGDIR"; return; }
  local m
  while read -r _ m _; do
    [ -d "$m/rhos/logs" ] && { echo "$m/rhos/logs"; return; }
  done < /proc/mounts
  echo /var/log/rhos
}
BASE="$(find_logdir)"
OUT="$BASE/coleta-$TS"
mkdir -p "$OUT" || { echo "não consegui criar $OUT" >&2; exit 1; }

redact() { sed -E 's/((psk|password|passwd|senha|secret|token|key)[[:space:]]*[=:][[:space:]]*)[^[:space:]]+/\1<mascarado>/Ig'; }

# run <arquivo> <comando...>: grava stdout+stderr, com timeout, sem abortar a coleta
run() {
  local f="$OUT/$1"; shift
  mkdir -p "$(dirname "$f")"
  { echo "\$ $*"; timeout 20 "$@" 2>&1; echo "[saída: $?]"; } | redact > "$f"
}
# have <cmd>: só roda se o comando existir
have() { command -v "$1" >/dev/null 2>&1; }
# dump <arquivo> <caminhos...>: copia o conteúdo de arquivos pequenos do /sys ou /proc
dump() {
  local f="$OUT/$1"; shift; mkdir -p "$(dirname "$f")"
  local p; for p in "$@"; do
    [ -r "$p" ] && [ ! -d "$p" ] && printf '%s = %s\n' "$p" "$(head -c 4096 "$p" 2>/dev/null | tr '\n' ' ')"
  done | redact > "$f"
}

area() { case " $AREAS " in *" $1 "*) return 0 ;; *) return 1 ;; esac; }

echo "RhOS coleta $TS -> $OUT (áreas: $AREAS)"
echo "areas=$AREAS" > "$OUT/LEIA-ME.txt"
echo "data=$TS" >> "$OUT/LEIA-ME.txt"
[ "$(id -u)" = 0 ] || echo "aviso: sem root, dmesg e debugfs podem faltar" | tee -a "$OUT/LEIA-ME.txt"

if area base; then
  run base/uname.txt uname -a
  dump base/release.txt /etc/os-release /etc/rhos-release /proc/cmdline /proc/version
  run base/uptime.txt uptime
  run base/free.txt free -m
  dump base/meminfo.txt /proc/meminfo
  run base/swaps.txt cat /proc/swaps
  have zramctl && run base/zramctl.txt zramctl
  dump base/psi.txt /proc/pressure/cpu /proc/pressure/memory /proc/pressure/io
  run base/df.txt df -hT
  run base/lsblk.txt lsblk -o NAME,SIZE,FSTYPE,LABEL,MOUNTPOINT
  run base/lsmod.txt cat /proc/modules
  run base/dmesg.txt dmesg
  have journalctl && run base/journal-boot.txt journalctl -b --no-pager -o short-monotonic
  have journalctl && run base/journal-erros.txt journalctl -b -p warning --no-pager
  # o boot anterior: se a interface caiu e o aparelho reiniciou, o motivo está lá
  have journalctl && run base/journal-boot-anterior.txt journalctl -b -1 -p warning --no-pager
  have journalctl && run base/journal-sessao.txt journalctl -b -u rhos-sessao -u rhos-preparar -u rhos-wifi-cartao --no-pager
  have journalctl && run base/boots.txt journalctl --list-boots --no-pager
  # pstore (ramoops): registro de pânico/travamento do boot anterior, quando houver
  run base/pstore.txt sh -c 'ls -la /sys/fs/pstore /var/lib/systemd/pstore 2>&1; for f in /sys/fs/pstore/* /var/lib/systemd/pstore/*/*; do [ -f "$f" ] && { echo "== $f"; tail -c 65536 "$f"; }; done'
  have journalctl && run base/journal-sessao-anterior.txt journalctl -b -1 -u rhos-sessao --no-pager
  have systemctl && run base/failed-units.txt systemctl --failed --no-pager
  have systemd-analyze && run base/boot-tempo.txt systemd-analyze
  have systemd-analyze && run base/boot-blame.txt systemd-analyze blame
  run base/cpuinfo.txt cat /proc/cpuinfo
  run base/ps.txt ps -eo pid,ppid,rss,vsz,pcpu,comm --sort=-rss
  dump base/binfmt.txt /proc/sys/fs/binfmt_misc/*
  [ -r /proc/config.gz ] && { zcat /proc/config.gz > "$OUT/base/kernel-config.txt" 2>/dev/null || true; }
  run base/input-devices.txt cat /proc/bus/input/devices
fi

if area power; then
  dump power/cpufreq.txt /sys/devices/system/cpu/cpu*/cpufreq/{scaling_governor,scaling_max_freq,scaling_min_freq,scaling_cur_freq,scaling_available_frequencies,cpuinfo_max_freq}
  dump power/cpu-online.txt /sys/devices/system/cpu/cpu*/online /sys/kernel/tegra_cpufreq/overclock
  dump power/devfreq.txt /sys/class/devfreq/*/{name,governor,cur_freq,max_freq,min_freq,available_frequencies}
  dump power/gpu0.txt /sys/devices/gpu.0/devfreq/57000000.gpu/{cur_freq,max_freq,min_freq,available_frequencies,governor}
  dump power/emc.txt /sys/kernel/debug/clk/emc/{clk_rate,clk_max_rate,clk_min_rate} /sys/kernel/nvpmodel_emc_cap/*
  # trilha B (tegra210-emc): controle da RAM usado pelo rhos-power (EMC_DEBUGFS)
  dump power/emc-b.txt /sys/kernel/debug/emc/{min_rate,max_rate,available_rates}
  # trilha B: Joy-Con nos trilhos (joycon-serdev; o direito depende do patch 0002 do DT)
  dmesg 2>/dev/null | grep -i -E 'joycon|serdev|70006040|70006200|hid-nintendo|nintendo' > "$OUT/power/joycon-dmesg.txt" 2>/dev/null || true
  dump power/thermal.txt /sys/class/thermal/thermal_zone*/{type,temp} /sys/class/hwmon/hwmon*/{name,pwm1,fan1_input}
  dump power/battery.txt /sys/class/power_supply/*/{type,status,capacity,current_now,voltage_now,online}
  dump power/dock.txt /sys/class/switch/*/state /sys/class/switch/*/name
  have nvpmodel && run power/nvpmodel.txt nvpmodel -q --verbose
  have systemctl && run power/servicos-energia.txt systemctl status nvpmodel rhos-power --no-pager
fi

if area gpu; then
  dmesg 2>/dev/null | grep -i -E 'nvgpu|gk20a|gm20b|tegra.?dc|nvdc|host1x|nvmap|drm|nouveau|dsi|hdmi|\bdp\b|panel|fb[0-9]' > "$OUT/gpu-dmesg.txt" 2>/dev/null || true
  ls -la /dev/dri /dev/nvhost* /dev/nvmap /dev/tegra_dc_* /dev/fb* > "$OUT/gpu-devnodes.txt" 2>&1 || true
  dump gpu-modes.txt /sys/class/graphics/fb*/{modes,mode,virtual_size,rotate,name} /sys/class/drm/*/status /sys/class/drm/*/modes
  have vulkaninfo && run gpu-vulkaninfo.txt vulkaninfo --summary
  # completo: limites de descritores e features do Vulkan 1.2 decidem o DX12 (docs/pesquisa/dx12.md)
  have vulkaninfo && run gpu-vulkaninfo-completo.txt vulkaninfo
  have eglinfo && run gpu-eglinfo.txt eglinfo -B
  have glxinfo && DISPLAY="${DISPLAY:-:0}" run gpu-glxinfo.txt glxinfo -B
  have xrandr && DISPLAY="${DISPLAY:-:0}" run gpu-xrandr.txt xrandr --verbose
  for f in /var/log/Xorg.0.log /var/log/Xorg.1.log; do [ -r "$f" ] && cp "$f" "$OUT/gpu-$(basename "$f")"; done
  ls -la /usr/share/vulkan/icd.d /etc/vulkan/icd.d /usr/share/glvnd/egl_vendor.d > "$OUT/gpu-icds.txt" 2>&1 || true
  # senhas que passem por argumento (nmcli ... password X / wifi-sec.psk X) não vão para o cartão
  run gpu-compositor-processos.txt sh -c 'ps -eo pid,rss,comm,args | grep -i -E "Xorg|weston|kwin|mutter|sway|gamescope|cage|labwc|wayfire|rhos" | grep -v grep | sed -E "s/(password|psk|passwd-file)([ =])[^ ]*/\1\2<oculta>/g"'
  env | grep -i -E '^(XDG_SESSION_TYPE|WAYLAND_DISPLAY|DISPLAY|__GLX|__EGL|VK_|MESA|GBM)' > "$OUT/gpu-env.txt" 2>/dev/null || true
fi

if area bt; then
  dmesg 2>/dev/null | grep -i -E 'bluetooth|hci|btbcm|bcm43|serdev|ttyTHS|uart|brcm' > "$OUT/bt-dmesg.txt" 2>/dev/null || true
  have rfkill && run bt-rfkill.txt rfkill list
  have hciconfig && run bt-hciconfig.txt hciconfig -a
  have btmgmt && run bt-btmgmt.txt btmgmt info
  have bluetoothctl && run bt-bluetoothctl.txt bluetoothctl show
  have bluetoothctl && run bt-dispositivos.txt bluetoothctl devices
  have systemctl && run bt-servico.txt systemctl status bluetooth --no-pager
  have journalctl && run bt-journal.txt journalctl -b -u bluetooth --no-pager
  ls -la /lib/firmware/brcm /usr/lib/firmware/brcm > "$OUT/bt-firmware.txt" 2>&1 || true
  ls -la /sys/class/bluetooth /dev/ttyTHS* > "$OUT/bt-nos.txt" 2>&1 || true
  grep -i -E "bt|bluetooth|hci|rhos" /proc/modules > "$OUT/bt-modulos.txt" 2>/dev/null || true
  for m in hci_uart btbcm bluetooth; do have modinfo && modinfo "$m" >> "$OUT/bt-modinfo.txt" 2>&1; done
fi

if area wifi; then
  dmesg 2>/dev/null | grep -i -E 'brcmfmac|bcmdhd|wlan|cfg80211|pcie|cypress' > "$OUT/wifi-dmesg.txt" 2>/dev/null || true
  have iw && run wifi-iw.txt iw dev
  have nmcli && run wifi-nmcli.txt nmcli -f GENERAL,CAPABILITIES device show
  have rfkill && run wifi-rfkill.txt rfkill list
fi

# som (2º boot no Switch: "sem sons"): placas, UCM, mixer do codec e a sessão PipeWire do usuário rhos
if area audio; then
  dmesg 2>/dev/null | grep -i -E 'snd|sound|asoc|ahub|admaif|i2s|rt5639|rt5640|alc5639|hda|jack' | grep -v 'Fixed dependency' > "$OUT/audio-dmesg.txt" 2>/dev/null || true
  run audio-placas.txt cat /proc/asound/cards
  have aplay && run audio-aplay.txt aplay -l
  if have amixer; then
    for c in /proc/asound/card[0-9]*; do
      n="${c##*card}"; run "audio-mixer-card$n.txt" amixer -c "$n" contents
    done
  fi
  have alsaucm && run audio-ucm.txt alsaucm -c "Nintendo Switch" list _verbs
  run audio-usuario.txt runuser -u rhos -- env XDG_RUNTIME_DIR=/run/user/1000 sh -c 'wpctl status; echo; wpctl inspect @DEFAULT_AUDIO_SINK@'
  have journalctl && run audio-journal.txt journalctl -b _UID=1000 --no-pager -t wireplumber -t pipewire -t pipewire-pulse
fi

# relógio (2º boot: RTC do max77620 no ano 2000, tela em UTC)
if area relogio; then
  run relogio.txt sh -c 'date; date -u; echo; timedatectl; echo; chronyc -n tracking; echo; chronyc -n sources; echo; /usr/libexec/rhos/rhos relogio status; echo; cat /sys/class/rtc/rtc0/name /sys/class/rtc/rtc0/since_epoch'
fi

if area steam; then
  grep -o -w -E 'atomics|asimd|crc32|fphp|lrcpc' /proc/cpuinfo | sort | uniq -c > "$OUT/steam-cpu-flags.txt" 2>/dev/null || true
  echo "(se 'atomics' não aparece, a CPU não tem LSE: esperado no Cortex-A57)" >> "$OUT/steam-cpu-flags.txt"
  dump steam-binfmt.txt /proc/sys/fs/binfmt_misc/*
  for b in box64 FEXInterpreter FEXBash wine proton steam; do have "$b" && echo "$b: $(command -v "$b")"; done > "$OUT/steam-binarios.txt"
  have box64 && run steam-box64.txt box64 --version
  have FEXInterpreter && run steam-fex.txt FEXInterpreter --version
  # Steam: só manifestos de versão e logs; nunca arquivos de login
  for h in /home/* /root; do
    for s in "$h/.steam/steam" "$h/.local/share/Steam"; do
      [ -d "$s" ] || continue
      echo "== $s" >> "$OUT/steam-instalacao.txt"
      ls -la "$s" >> "$OUT/steam-instalacao.txt" 2>&1
      for f in "$s"/package/*.manifest "$s"/package/steam_client_*; do [ -r "$f" ] && { echo "-- $f"; head -c 2000 "$f"; } ; done >> "$OUT/steam-versao.txt" 2>/dev/null
      ls -1 "$s"/steamapps/common "$s"/compatibilitytools.d >> "$OUT/steam-proton.txt" 2>/dev/null
      for f in "$s"/logs/stderr.txt "$s"/logs/bootstrap_log.txt "$s"/logs/console_log.txt; do
        [ -r "$f" ] && tail -n 400 "$f" | redact > "$OUT/steam-log-$(basename "$f")"
      done
    done
  done
  dmesg 2>/dev/null | grep -i -E 'sigill|illegal|segfault|steam|box64|fex|wine' > "$OUT/steam-dmesg.txt" 2>/dev/null || true
fi

if area android; then
  ls -la /dev/binder* /dev/binderfs /dev/hwbinder /dev/vndbinder /dev/ashmem > "$OUT/android-devnodes.txt" 2>&1 || true
  grep -E 'binder|ashmem' /proc/filesystems /proc/mounts > "$OUT/android-fs.txt" 2>/dev/null || true
  if have waydroid; then
    run android-waydroid-status.txt waydroid status
    run android-waydroid-log.txt sh -c 'tail -n 400 /var/lib/waydroid/waydroid.log 2>/dev/null || waydroid log'
    dump android-waydroid-cfg.txt /var/lib/waydroid/waydroid.cfg /var/lib/waydroid/waydroid_base.prop
    run android-props.txt waydroid shell -- getprop
    run android-surfaceflinger.txt waydroid shell -- dumpsys SurfaceFlinger
  fi
  have lxc-ls && run android-lxc.txt lxc-ls -f
  # onde o LXC pôs o cgroup do contêiner (o rhos-runtime lê o estado daí; pendência das slices)
  find /sys/fs/cgroup -maxdepth 5 -name 'lxc.payload.waydroid' -exec sh -c 'for d; do echo "== $d"; cat "$d/cgroup.events" "$d/memory.current" 2>/dev/null; done' sh {} + > "$OUT/android-cgroup.txt" 2>&1 || true
  have systemctl && run android-servicos.txt sh -c 'systemctl list-units --all --no-pager | grep -i -E "waydroid|lxc|android|anbox|rhos"'
  dmesg 2>/dev/null | grep -i -E 'binder|ashmem|lxc|waydroid|anbox' > "$OUT/android-dmesg.txt" 2>/dev/null || true
fi

# remove qualquer arquivo que, por engano, tenha nome de credencial
find "$OUT" -type f -iregex '.*\(config\.vdf\|loginusers\|ssfn\|\.nmconnection\|wpa_supplicant\|id_rsa\|id_ed25519\).*' -delete 2>/dev/null || true

tar -C "$BASE" -czf "$BASE/coleta-$TS.tar.gz" "coleta-$TS" 2>/dev/null && echo "pronto: $BASE/coleta-$TS.tar.gz"
