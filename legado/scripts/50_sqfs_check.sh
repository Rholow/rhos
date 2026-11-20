#!/bin/bash
unsquashfs -l /home/usuario/sgo-rootfs/linux.sqfs > /tmp/sq.txt
wc -l < /tmp/sq.txt
for p in opt/wine/bin/wine opt/dxvk/x64/d3d11.dll opt/sgo-steam/DepotDownloader usr/local/bin/box64 usr/lib/sgo/steam-cli usr/lib/sgo/session sbin/mkfs.ext4 usr/bin/Xorg usr/sbin/bluetoothd usr/libexec/bluetooth/bluetoothd usr/lib/bluetooth/bluetoothd usr/bin/pulseaudio usr/bin/joycond; do
  grep -q "squashfs-root/$p\$" /tmp/sq.txt && echo "ok $p" || echo "FALTA $p"
done
grep -E "tegra/libnvrm_gpu|tegra/libnvidia-eglcore|libGLX_nvidia|nvidia_icd" /tmp/sq.txt | head -5
