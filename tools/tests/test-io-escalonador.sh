#!/usr/bin/env bash
# Testa system/perf/rhos-io-escalonador com /sys falso.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tools/tests/lib-rhos.sh"
E="${RHOS_BIN_IO:-$(rhos_link rhos-io-escalonador)}"  # o rhos em Rust (RHOS_BIN_IO: outro)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
export RHOS_SYSFS="$T/fs" RHOS_ETC="$T/etc"
mk() { # disco "escalonadores"
  rm -rf "${T:?}/fs" "${T:?}/etc"; mkdir -p "$T/etc" "$T/fs/sys/block/$1/queue/iosched"
  echo "$2" > "$T/fs/sys/block/$1/queue/scheduler"; echo 128 > "$T/fs/sys/block/$1/queue/read_ahead_kb"; echo 0 > "$T/fs/sys/block/$1/queue/iosched/low_latency"
}
s() { cat "$T/fs/sys/block/$1/queue/scheduler"; }
mk mmcblk0 "[mq-deadline] kyber bfq none"; "$E" mmcblk0
check "kernel novo: BFQ no microSD"        bfq     "$(s mmcblk0)"
check "BFQ em baixa latência"              1       "$(cat "$T/fs/sys/block/mmcblk0/queue/iosched/low_latency")"
check "readahead 512 KiB"                  512     "$(cat "$T/fs/sys/block/mmcblk0/queue/read_ahead_kb")"
mk mmcblk0 "noop [cfq] deadline"; "$E" mmcblk0
check "kernel 4.9: deadline"               deadline "$(s mmcblk0)"
mk mmcblk0 "[mq-deadline] kyber bfq none"; echo "ESCALONADOR=kyber" > "$T/etc/io.conf"; "$E" mmcblk0
check "io.conf escolhe (kyber)"            kyber   "$(s mmcblk0)"
mk mmcblk0 "[mq-deadline] none"; echo "ESCALONADOR=inexistente" > "$T/etc/io.conf"; "$E" mmcblk0
check "preferência que não existe: cai no próximo" mq-deadline "$(s mmcblk0)"
mk sda "[mq-deadline] bfq"; "$E" sda
check "só mexe no microSD"                 "[mq-deadline] bfq" "$(s sda)"
exit $fail
