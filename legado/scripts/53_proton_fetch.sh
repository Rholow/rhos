#!/bin/bash
# (root) GE-Proton 11-12: aarch64 (native ARM64 Wine + in-process x86 translation) and x86_64 (through Box64), into the rootfs.
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble; DL=/home/usuario/sgo-rootfs/dl; mkdir -p $DL
U=https://github.com/GloriousEggroll/proton-ge-custom/releases/download/GE-Proton11-12
get() { [ -s "$DL/$1" ] || curl -fL --retry 3 --max-time 3600 -o "$DL/$1" "$U/$1"; echo "$2  $DL/$1" | sha256sum -c -; }
get GE-Proton11-12-aarch64.tar.gz cbf85e13a6a500cb6747881620b061faccf3c93e05e2102c6b5e992d5aa44c78
get GE-Proton11-12-x86_64.tar.gz 0595159e417c3dbbfb7cc3ae0d3ed15a617cc607aa23ef756ea79029d7af5d70
rm -rf $R/opt/proton-arm $R/opt/proton-x86; mkdir -p $R/opt/proton-arm $R/opt/proton-x86
tar -xzf $DL/GE-Proton11-12-aarch64.tar.gz -C $R/opt/proton-arm --strip-components=1
tar -xzf $DL/GE-Proton11-12-x86_64.tar.gz -C $R/opt/proton-x86 --strip-components=1
echo "== aarch64"; ls $R/opt/proton-arm $R/opt/proton-arm/files/lib* 2>/dev/null | head -30
find $R/opt/proton-arm -iname '*fex*' | head; find $R/opt/proton-arm -path '*dxvk*' -maxdepth 6 -type d | head -5
file $R/opt/proton-arm/files/bin/wine 2>/dev/null || ls $R/opt/proton-arm/files/bin | head
echo "== x86_64"; file $R/opt/proton-x86/files/bin/wine
# x86_64 Proton: no binfmt_misc in this kernel -> wrap its x86 executables so they always start through Box64
for b in wine wine64 wineserver wine-preloader wine64-preloader; do
  f=$R/opt/proton-x86/files/bin/$b
  [ -f "$f" ] && file "$f" | grep -q x86-64 && { mv "$f" "$f.x86"; printf '#!/bin/sh\nexec /usr/local/bin/box64 "$0.x86" "$@"\n' > "$f"; chmod 755 "$f"; }
done
ls -la $R/opt/proton-x86/files/bin | head -12
du -sh $R/opt/proton-arm $R/opt/proton-x86
echo PROTON_DONE
