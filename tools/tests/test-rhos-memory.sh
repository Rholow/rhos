#!/usr/bin/env bash
# Testa system/memory/rhos-memory com /sys e /proc falsos.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tools/tests/lib-rhos.sh"
M="${RHOS_BIN_MEMORIA:-$(rhos_link rhos-memory)}"  # o rhos em Rust (RHOS_BIN_MEMORIA: outro)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
export RHOS_SYSFS="$T/fs" RHOS_ETC="$T/etc"
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado '$2', obtido '$3'"; fail=1; fi; }
mk() {
  rm -rf "${T:?}/fs" "${T:?}/etc"; mkdir -p "$T/etc"; printf 'SWAPFILE_MB=16\nSWAPFILE_FOLGA_MB=0\n' > "$T/etc/memoria.conf"
  for f in proc/sys/vm/swappiness proc/sys/vm/page-cluster proc/sys/vm/watermark_scale_factor proc/sys/vm/dirty_bytes proc/sys/vm/dirty_background_bytes \
           sys/kernel/mm/transparent_hugepage/enabled sys/kernel/mm/transparent_hugepage/defrag sys/kernel/mm/lru_gen/enabled sys/kernel/mm/lru_gen/min_ttl_ms \
           sys/module/zswap/parameters/enabled sys/module/zswap/parameters/compressor sys/module/zswap/parameters/zpool sys/module/zswap/parameters/max_pool_percent; do
    mkdir -p "$T/fs/$(dirname "$f")"; echo x > "$T/fs/$f"; done
  printf 'Filename Type Size Used Priority\n' > "$T/fs/proc/swaps"
  mkdir -p "$T/fs/proc/sys/kernel"; echo "${KVER:-4.9.140-l4t}" > "$T/fs/proc/sys/kernel/osrelease"
  echo "always defer [madvise] never${DEFRAG_EXTRA:-}" > "$T/fs/sys/kernel/mm/transparent_hugepage/defrag"
  [ "${1:-}" = psi ] && { mkdir -p "$T/fs/proc/pressure"; echo "some avg10=0.00" > "$T/fs/proc/pressure/memory"; }
  return 0
}
r() { cat "$T/fs/$1"; }

mk; out="$("$M" apply 2>&1)"
check "zram no 4.9: swappiness 100" 100     "$(r proc/sys/vm/swappiness)"
check "4.9: THP defrag madvise"     madvise "$(r sys/kernel/mm/transparent_hugepage/defrag)"
check "zram: page-cluster 0"        0       "$(r proc/sys/vm/page-cluster)"
check "zram: zswap desligado"       N       "$(r sys/module/zswap/parameters/enabled)"
check "THP madvise"                 madvise "$(r sys/kernel/mm/transparent_hugepage/enabled)"
check "MGLRU ligado (todos os componentes)" 0x0007 "$(r sys/kernel/mm/lru_gen/enabled)"
check "MGLRU min_ttl 1000"          1000    "$(r sys/kernel/mm/lru_gen/min_ttl_ms)"
check "watermark 125"               125     "$(r proc/sys/vm/watermark_scale_factor)"
check "sem PSI escolhe earlyoom"    1       "$(echo "$out" | grep -c 'enable --now earlyoom')"
check "swapfile com prioridade 10"  1       "$(echo "$out" | grep -c 'swapon -p 10')"

mk psi; echo "MODO=zswap" >> "$T/etc/memoria.conf"; out="$("$M" apply 2>&1)"
check "zswap: ligado"               Y       "$(r sys/module/zswap/parameters/enabled)"
check "zswap: lz4"                  lz4     "$(r sys/module/zswap/parameters/compressor)"
check "zswap: swappiness 60"        60      "$(r proc/sys/vm/swappiness)"
check "zswap: swapfile principal"   1       "$(echo "$out" | grep -c 'swapon -p 100')"
check "com PSI escolhe oomd"        1       "$(echo "$out" | grep -c 'enable --now systemd-oomd')"

mk; printf 'MODO=turbo\nSWAPPINESS=$(reboot)\nSWAPFILE_MB=0\n' >> "$T/etc/memoria.conf"; out="$("$M" apply 2>&1)"
check "modo inválido -> zram"       N       "$(r sys/module/zswap/parameters/enabled)"
check "valor com \$() ignorado"     100     "$(r proc/sys/vm/swappiness)"
check "SWAPFILE_MB=0 desliga"       1       "$(echo "$out" | grep -c 'swapfile desligado')"

mk; "$M" --dry-run apply >/dev/null 2>&1
check "dry-run não escreve"         x       "$(r proc/sys/vm/swappiness)"
check "dry-run não cria swapfile"   não     "$([ -e "$T/fs/var/swap/rhos.swap" ] && echo sim || echo não)"
mk; printf 'SWAPFILE_MB=auto\nSWAPFILE_MAX_MB=64\n' >> "$T/etc/memoria.conf"; out="$("$M" apply 2>&1)"
check "auto respeita SWAPFILE_MAX_MB"  1  "$(echo "$out" | grep -c 'criando swapfile de 64 MiB')"
echo "== trilha B (kernel novo)"
KVER=7.4.0-rc1-rhos-nx DEFRAG_EXTRA=" defer+madvise" mk psi; "$M" apply >/dev/null 2>&1
check "B zram: swappiness 150"      150     "$(r proc/sys/vm/swappiness)"
check "B: THP defrag defer+madvise" defer+madvise "$(r sys/kernel/mm/transparent_hugepage/defrag)"
KVER=7.4.0 mk psi; echo "MODO=zswap" >> "$T/etc/memoria.conf"; "$M" apply >/dev/null 2>&1
check "B zswap: zsmalloc (zbud saiu do kernel)" zsmalloc "$(r sys/module/zswap/parameters/zpool)"
KVER=4.9.140 mk; echo "MODO=zswap" >> "$T/etc/memoria.conf"; "$M" apply >/dev/null 2>&1
check "4.9 zswap: zbud"             zbud    "$(r sys/module/zswap/parameters/zpool)"
KVER=7.4.0 mk; echo "SWAPPINESS=90" >> "$T/etc/memoria.conf"; "$M" apply >/dev/null 2>&1
check "B: valor do memoria.conf manda" 90  "$(r proc/sys/vm/swappiness)"
exit $fail
