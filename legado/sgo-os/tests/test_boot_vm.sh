#!/bin/bash
# Boots the real SGO initramfs as PID 1 in a QEMU aarch64 VM (generic Debian kernel, NOT the Tegra kernel).
# Proves: init, mounts, package installation at boot, supervision/recovery and clean power-off.
set -u
B=~/sgo-os-build; K=~/sgo-vm/kernel/boot/vmlinuz-6.12.107+deb13-arm64; O=$B/vmtest; mkdir -p $O
run() { timeout "$2" qemu-system-aarch64 -M virt -cpu cortex-a57 -smp 4 -m 4096 -nographic -no-reboot -kernel $K -initrd $B/initramfs -append "console=ttyAMA0 panic=-1 $3" > $O/$1.log 2>&1; echo "qemu rc=$?"; }
echo "--- teste 1: boot + instalação + desligamento limpo"
run boot 120 "sgo.boot_test=1 sgo.zram=512"
grep -aE "sgo-init|Power down|reboot: " $O/boot.log | sed 's/\r//' | tail -14
echo "--- teste 2: sem framebuffer a interface falha e o init entra em recuperação (sem pânico)"
run recovery 60 ""
grep -aE "sgo-init|sgo-ui|Kernel panic" $O/recovery.log | sed 's/\r//' | tail -9
P=0; F=0
chk() { if grep -aq "$2" $O/$1.log; then P=$((P+1)); else F=$((F+1)); echo "FALHOU: $1 sem '$2'"; fi; }
chk boot "RhOS 2.6.0 iniciando"; chk boot "instalado org.sgo.app.controles 1.0.0"; chk boot "instalado org.sgo.jogo.orbe 1.0.0"
chk boot "SGO_BOOT_OK apps=2"; chk boot "SGO_CONTAINER_ROOT_OK"; chk boot "desligando"; chk boot "reboot: Power down"
chk recovery "nenhum framebuffer"; chk recovery "SGO_RECOVERY"
grep -aq "Kernel panic" $O/boot.log $O/recovery.log && { F=$((F+1)); echo "FALHOU: kernel panic"; } || P=$((P+1))
echo "TESTES VM: $P ok, $F falhas"
