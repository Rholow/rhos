#!/bin/bash
# Steam download path of steam-cli, for real: DepotDownloader 3.4.0 (x64 build of the console's code) downloads a
# public app anonymously (1007 = Steamworks SDK Redist) and its output goes through the exact progress reader of
# steam-cli install. Checks: progress values seen and rising, reaches 100, "Total downloaded", speed.
set -u
S=$(cd "$(dirname "$0")/.." && pwd); DL=${DL:-/home/usuario/sgo-steam/out-x64/DepotDownloader}
[ -x "$DL" ] || { echo "PULADO: $DL ausente"; exit 0; }
T=$(mktemp -d); pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
# the progress line parser, taken from steam-cli itself
P='sed -n '"'"'s/^ *\([0-9][0-9]*\)\.[0-9]*%.*/\1/p'"'"
grep -qF "$P" $S/runtime/linux/usr/lib/sgo/steam-cli && ok "leitor de progresso igual ao do steam-cli" || no "steam-cli mudou o leitor de progresso (atualize este teste)"
. $S/runtime/linux/usr/lib/sgo/dotnet_env
t0=$(date +%s)
( cd $T && timeout 600 "$DL" -app 1007 -os windows -osarch 64 -dir $T/game -max-downloads 8 2>&1 ) | tee $T/log | while IFS= read -r l; do
    p=$(printf '%s' "$l" | eval "$P"); [ -n "$p" ] && echo "$p" >> $T/progress
  done
t=$(( $(date +%s) - t0 ))
sz=$(du -sb $T/game 2>/dev/null | cut -f1); sz=${sz:-0}
n=$(wc -l < $T/progress 2>/dev/null || echo 0); last=$(tail -1 $T/progress 2>/dev/null)
echo "    $(grep -m1 -E 'Got depot|Downloading depot' $T/log) | $n leituras de progresso, última $last%, $((sz/1024)) KiB em ${t}s"
[ "$n" -ge 2 ] && ok "progresso lido da saída real ($n valores)" || no "sem linhas de progresso: $(tail -3 $T/log)"
sort -n -c $T/progress 2>/dev/null && ok "progresso só sobe" || no "progresso fora de ordem"
[ "${last:-0}" -ge 99 ] && ok "progresso chega a 100%" || no "progresso parou em ${last:-?}%"
grep -q "Total downloaded" $T/log && ok "download concluído (Total downloaded)" || no "download não concluiu"
[ $t -gt 0 ] && echo "    velocidade média: $((sz / 1024 / t)) KiB/s"
rm -rf $T
echo "test_steam_download: $pass ok, $fail falhas"; [ $fail -eq 0 ]
