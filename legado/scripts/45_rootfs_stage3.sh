#!/bin/bash
# Stage 3 (root): Wine (x86-64 WoW64, run through Box64), DXVK 1.10.3, DepotDownloader+RhOS mode, steam-cli.
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble; DL=/home/usuario/sgo-rootfs/dl; mkdir -p $DL
get() { [ -s "$DL/$2" ] || curl -fL --retry 3 --max-time 1800 -o "$DL/$2" "$1"; [ -z "$3" ] || echo "$3  $DL/$2" | sha256sum -c -; }
get https://github.com/Kron4ek/Wine-Builds/releases/download/11.22/wine-11.22-staging-amd64-wow64.tar.xz wine.tar.xz eafe530ccdc188ffb00ee8dae962f16b29ff0602953b73b23c9ad3394286381a
get https://github.com/doitsujin/dxvk/releases/download/v1.10.3/dxvk-1.10.3.tar.gz dxvk.tar.gz ""
sha256sum $DL/dxvk.tar.gz
rm -rf $R/opt/wine $R/opt/dxvk; mkdir -p $R/opt/wine $R/opt/dxvk $R/opt/sgo-steam
tar -xJf $DL/wine.tar.xz -C $R/opt/wine --strip-components=1
tar -xzf $DL/dxvk.tar.gz -C $R/opt/dxvk --strip-components=1
install -m 0755 /home/usuario/sgo-steam/out/DepotDownloader $R/opt/sgo-steam/DepotDownloader
install -m 0644 /home/usuario/sgo-steam/out/LICENSE $R/opt/sgo-steam/LICENSE-DepotDownloader
cp /mnt/c/SGO_Work/sgo-os/steam/SgoMode.cs $R/opt/sgo-steam/SgoMode.cs   # GPL source of the RhOS change
install -m 0755 /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/steam-cli $R/usr/lib/sgo/steam-cli
sed -i 's/\r$//' $R/usr/lib/sgo/steam-cli
ls $R/opt/wine/bin | head; ls $R/opt/dxvk
du -sh $R/opt/wine $R/opt/dxvk $R/opt/sgo-steam
echo STAGE3_DONE
