#!/bin/bash
# Android container vs what Android 15's init requires (offline, from the real images):
#  - every fatal mount (CHECKCALL) the second stage does, and every mount point it bind-mounts
#  - must exist in the system image root and be prepared by sgo_android.c's first_stage()
set -u
I=${1:-/mnt/c/SGO_Work/release/RhOS_2.0/dados/sd/rhos/android/system.img}; C=/mnt/c/SGO_Work/sgo-os/src/sgo_android.c
P=0; F=0
ok() { echo "ok: $*"; P=$((P+1)); }; ko() { echo "FALHOU: $*"; F=$((F+1)); }
/sbin/debugfs -R "dump /system/bin/init /tmp/a15init" $I >/dev/null 2>&1 || { echo "sem system.img"; exit 2; }
# mount points in the system root
for d in apex bootstrap-apex linkerconfig second_stage_resources debug_ramdisk mnt dev proc sys data cache; do
  /sbin/debugfs -R "stat /$d" $I 2>/dev/null | grep -q Inode && ok "/$d existe na imagem" || ko "/$d falta na imagem"
done
# tmpfs mounts the RhOS first stage must provide (Android's first stage normally does)
for d in apex bootstrap-apex linkerconfig second_stage_resources debug_ramdisk mnt dev; do
  grep -q "mount(\"tmpfs\", R \"/$d\"" $C && ok "contêiner monta tmpfs em /$d" || ko "contêiner não monta /$d"
done
grep -q 'mount("selinuxfs"' $C && ok "selinuxfs" || ko "selinuxfs"
grep -q '/dev/loop-control' $C && grep -q 'block/loop%d' $C && ok "nós de loop para o apexd" || ko "nós de loop"
grep -q '"binder"' $C && ok "nós binder/ashmem" || ko "binder"
# paths init bind-mounts or requires (strings of the real init binary)
echo "-- caminhos fixos citados pelo init do Android 15:"
strings /tmp/a15init | grep -oE 'mount\("[a-z0-9]+", "/[a-z_/-]+"' | sort -u
strings /tmp/a15init | grep -E '^/(apex|bootstrap-apex|linkerconfig|second_stage_resources|metadata|mnt/[a-z]+)$' | sort -u | tr '\n' ' '; echo
echo "TESTE CONTÊINER ANDROID: $P ok, $F falhas"
[ $F = 0 ]
