#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
ls $R/opt
for d in proton-arm proton-x86 wine; do echo "== $d"; ls $R/opt/$d 2>/dev/null | head; ls -la $R/opt/$d/files/bin 2>/dev/null | head -12; ls -la $R/opt/$d/bin 2>/dev/null | head -8; done
ls -la $R/usr/local/bin | head -20
for b in alsactl amixer aplay bluetoothctl btattach hciattach rfkill wpa_supplicant dhcpcd iw xrandr matchbox-window-manager pulseaudio unsquashfs mkfs.ext4 FEXInterpreter FEXLoader; do printf '%-26s %s\n' $b "$(chroot $R sh -c "command -v $b" 2>/dev/null || echo AUSENTE)"; done
ls $R/usr/share/alsa/ucm2 2>/dev/null | head; ls $R/usr/share/alsa/init 2>/dev/null | head -30
find $R/usr/share/alsa $R/etc -iname "*tegra*" 2>/dev/null | head -20
cat $R/etc/X11/xorg.conf 2>/dev/null | head -40
ls $R/etc/sgo 2>/dev/null && cat $R/etc/sgo/* 2>/dev/null | head
