#!/bin/bash
# (root) Steam (DepotDownloader, .NET) on the Switch died at once with "GC heap initialization failed with error
# 0x8007000E" (console logs of RhOS 2.0.3 and 2.2.0; the UI then re-ran it 11 times in 5 s). The 4.9 arm64 kernel
# has a 39-bit address space; .NET's GC reserves its whole region range up front. Checks:
#   1) steam-cli loads dotnet_env (GC reserve + hard limit) and DepotDownloader starts with those values;
#   2) with them the largest address-space reservation is <= 64 GiB (traced with qemu -strace);
#   3) steam-cli retries when .NET cannot start (fake DepotDownloader that fails twice, then works);
#   4) only one "library" job runs at a time (the second waits on the lock instead of piling up).
set -u
R=${R:-/home/usuario/sgo-rootfs/noble}; S=$(cd "$(dirname "$0")/.." && pwd); SC=$S/runtime/linux/usr/lib/sgo
pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
ENVS=$(sed -n 's/^export \(DOTNET_[A-Za-z0-9_]*=[^ ]*\).*/\1/p' $SC/dotnet_env | tr '\n' ' ')
grep -q 'dlrun() { ( \. /usr/lib/sgo/dotnet_env; exec "\$DL"' $SC/steam-cli && [ -n "$ENVS" ] && ok "steam-cli usa dotnet_env só no DepotDownloader ($ENVS)" || no "steam-cli sem dotnet_env no DepotDownloader"
! grep -q '^\. /usr/lib/sgo/dotnet_env' $SC/steam-cli && ok "jogos não herdam o limite de memória do .NET" || no "dotnet_env global no steam-cli"
grep -q '"\$DL" -app' $SC/steam-cli && no "install chama o DepotDownloader sem dotnet_env" || ok "install usa dlrun"
cp /usr/bin/qemu-aarch64-static $R/opt/rhos-qemu-test
b=$(unshare -m bash -c "mount --make-rprivate /; mount -t proc proc $R/proc; mount --rbind /dev $R/dev
  chroot $R /usr/bin/env $ENVS HOME=/root /opt/rhos-qemu-test -strace /opt/sgo-steam/DepotDownloader 2>/tmp/rhos-gc-e >/tmp/rhos-gc-o
  grep -o 'mmap([^,]*,[0-9]*' /tmp/rhos-gc-e | sed 's/.*,//' | sort -n | tail -1; head -1 /tmp/rhos-gc-o")
rm -f $R/opt/rhos-qemu-test
bmax=$(echo "$b" | head -1); G=$((1<<30))
echo "$b" | grep -q "DepotDownloader v" && ok "DepotDownloader inicia com o ajuste ($(echo "$b" | sed -n 2p))" || no "DepotDownloader não iniciou com o ajuste"
[ -n "$bmax" ] && [ "$bmax" -le $((64*G)) ] && ok "maior reserva de endereços $((bmax / G)) GiB (cabe em 39 bits)" || no "reserva grande: $bmax"
# 3) + 4): steam-cli with a fake DepotDownloader and a fake root (no chroot needed: plain bash)
T=$(mktemp -d); mkdir -p $T/usr/lib/sgo $T/root
sed -e "s#DL=/opt/sgo-steam/DepotDownloader#DL=$T/fakedl#; s#/root/#$T/root/#g; s#=/root/games#=$T/root/games#" \
    -e "s#/usr/lib/sgo/#$T/usr/lib/sgo/#g" $SC/steam-cli > $T/steam-cli
cp $SC/dotnet_env $T/usr/lib/sgo/; printf '#!/bin/sh\nexit 0\n' > $T/usr/lib/sgo/clock-sync; chmod +x $T/usr/lib/sgo/clock-sync
cat > $T/fakedl <<EOF
#!/bin/bash
n=\$(cat $T/n 2>/dev/null || echo 0); echo \$((n+1)) > $T/n
[ -n "\${DOTNET_GCHeapHardLimit:-}" ] || { echo "sem DOTNET_GCHeapHardLimit" >&2; exit 9; }
if [ \$n -lt 2 ]; then echo "GC heap initialization failed with error 0x8007000E" >&2; echo "Failed to create CoreCLR, HRESULT: 0x8007000E" >&2; exit 137; fi
sleep \${FAKE_SLEEP:-0}; echo ok; exit 0
EOF
chmod +x $T/fakedl
sed -i 's#python3 .*steam-covers.*#true#' $T/steam-cli
bash $T/steam-cli library > $T/out 2>&1; rc=$?
[ $rc -eq 0 ] && [ "$(cat $T/n)" = 3 ] && ok "steam-cli repete quando o .NET não inicia (3 tentativas, rc=0)" || no "repetição: rc=$rc tentativas=$(cat $T/n) $(tail -2 $T/out)"
echo 5 > $T/n; t0=$(date +%s)
FAKE_SLEEP=2 bash $T/steam-cli library > /dev/null 2>&1 & FAKE_SLEEP=2 bash $T/steam-cli library > /dev/null 2>&1; wait
t=$(( $(date +%s) - t0 ))
[ $t -ge 4 ] && ok "dois pedidos de biblioteca rodam um de cada vez (${t}s)" || no "trava não serializou (${t}s)"
rm -rf $T
echo "test_steam_gc: $pass ok, $fail falhas"; [ $fail -eq 0 ]
