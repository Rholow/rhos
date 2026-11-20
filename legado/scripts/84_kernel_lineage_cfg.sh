#!/bin/bash
# Arvore configurada EXATAMENTE com a lineage.config (kernel oficial) + BT_HCIVHCI=m, para provar que os CRCs de
# modversions batem com o kernel oficial e compilar hci_vhci.ko carregavel nele.
set -uo pipefail
K=~/sgo-kernel-build-01; O=$K/build-lineage
export PATH=/usr/bin:/bin:/usr/sbin:/sbin LC_ALL=C KBUILD_BUILD_TIMESTAMP='Sat Nov 14 00:00:00 UTC 2026' KBUILD_BUILD_USER=sgo-lab KBUILD_BUILD_HOST=sgo-lab
MK="make -j16 -C $K/kernel O=$O ARCH=arm64 CROSS_COMPILE=$HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-"
mkdir -p $O; cp ~/sgo-lineage/lineage.config $O/.config
C=$K/kernel/scripts/config
$C --file $O/.config --disable LOCALVERSION_AUTO --set-str LOCALVERSION "-g29d4f3430fe5" --module BT_HCIVHCI
$MK olddefconfig > $O/olddefconfig.log 2>&1 || { tail $O/olddefconfig.log; exit 1; }
echo "== diferencas de config em relacao a lineage.config:"
diff <(grep -v '^#' ~/sgo-lineage/lineage.config | grep . | sort) <(grep -v '^#' $O/.config | grep . | sort)
$MK modules_prepare > $O/prep.log 2>&1 || { tail -20 $O/prep.log; exit 1; }
cat $O/include/config/kernel.release
echo "== compilando objetos de amostra"
$MK net/bluetooth/hci_core.o net/core/skbuff.o drivers/char/misc.o drivers/bluetooth/hci_vhci.o > $O/objs.log 2>&1 || { grep -n "error" $O/objs.log | head; tail $O/objs.log; }
for o in net/bluetooth/hci_core.o net/core/skbuff.o drivers/char/misc.o; do
  $HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-nm $O/$o | awk '/__crc_/ { sub("__crc_","",$3); print "0x" substr($1, length($1)-7), $3 }'
done > /tmp/our_crcs.txt
echo "== comparacao com o kernel oficial (CRCs vistos nos modulos do vendor)"
ok=0; bad=0
while read crc sym; do o=$(awk -v s=$sym '$2==s {print $1}' /tmp/our_crcs.txt); [ -z "$o" ] && continue
  if [ "$o" = "$crc" ]; then ok=$((ok+1)); else bad=$((bad+1)); echo "DIFERENTE $sym oficial=$crc nosso=$o"; fi
done < /mnt/c/SGO_Work/ref/official_crcs.txt
echo "CRC iguais=$ok diferentes=$bad"
echo "== simbolos externos do hci_vhci.o"
$HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-nm -u $O/drivers/bluetooth/hci_vhci.o | awk '{print $2}' | sort > /tmp/vhci_undef.txt
cat /tmp/vhci_undef.txt | tr '\n' ' '; echo
cp /tmp/our_crcs.txt /tmp/vhci_undef.txt /mnt/c/SGO_Work/ref/
echo DONE84
