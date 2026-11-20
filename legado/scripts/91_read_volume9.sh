#!/bin/bash
# (root) Read-only look into the RhOS data volume on the microSD (teste 9 / RhOS 2.4.0): Steam game that showed a
# black screen (435790), Xorg logs, runner log. Nothing on the card is written (drvfs ro, losetup -r, dm --readonly, ext4 noload).
set -u
O=/mnt/c/SGO_Work/logs_teste9/vol; mkdir -p $O
mkdir -p /mnt/d; mountpoint -q /mnt/d || mount -t drvfs D: /mnt/d -o ro || exit 1
T=""; s=0; L=""
for f in /mnt/d/rhos/vol/vol*.img; do
  l=$(losetup -r -f --show "$f"); L="$L $l"; n=$(blockdev --getsz $l)
  T="$T$s $n linear $l 0\n"; s=$((s + n))
done
printf "$T" | dmsetup create rhosvol-ro9 --readonly || exit 1
mkdir -p /mnt/rhosvol9; mount -o ro,noload /dev/mapper/rhosvol-ro9 /mnt/rhosvol9 || echo "mount falhou"
V=/mnt/rhosvol9; H=$V/home/linux
for f in .sgo-xorg.log .sgo-xorg-nvidia.log .sgo-xorg-fbdev.log .sgo-session.log .rhos-net/netd.log .sgo-steam/state .sgo-steam/runner.log \
         .sgo-steam/install-435790.log .sgo-steam/download.log .sgo-steam/library.log; do
  [ -f "$H/$f" ] && cp "$H/$f" "$O/$(basename $f)" && echo "copiado $f"
done
grep -P '^435790\t' $H/.sgo-steam/library.tsv > $O/jogo_435790.tsv 2>/dev/null; cat $O/jogo_435790.tsv
cat $H/.sgo-steam/runner/435790 $H/.sgo-steam/profile/435790 2>/dev/null
echo "--- arquivos do jogo"; ls -la $H/games/435790 2>/dev/null | head -40; du -sh $H/games/435790 2>/dev/null
find $H/games/435790 -maxdepth 2 -iname '*.exe' 2>/dev/null | head
echo "--- prefixo proton"; ls $H/.proton/435790 2>/dev/null; ls $H/.proton/435790/pfx/drive_c/users/steamuser 2>/dev/null
find $H/.proton/435790 -maxdepth 6 \( -iname '*.log' -o -iname '*.txt' \) -newer $H/.sgo-steam/library.tsv 2>/dev/null | head -20 | while read -r f; do cp "$f" "$O/proton_$(basename "$f")"; echo "copiado $f"; done
ls -la $H/.cache 2>/dev/null
umount /mnt/rhosvol9; dmsetup remove rhosvol-ro9; for l in $L; do losetup -d $l; done; umount /mnt/d
echo FIM
