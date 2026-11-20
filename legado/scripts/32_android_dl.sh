#!/bin/bash
# Downloads official LineageOS 22.2 (Android 15) for Nintendo Switch (nx_tab, includes OLED), MindTheGapps 15 arm64
# (Play Store), Hekate boot images and Android platform-tools (adb) for Windows. Verifies SHA-256 where published.
set -euo pipefail
D=/mnt/c/SGO_Work/android; mkdir -p $D/lineage $D/sd/switchroot/install $D/sd/switchroot/android $D/sd/bootloader/ini $D/tools
cd $D/lineage
curl -fsSL --max-time 60 https://download.lineageos.org/api/v2/devices/nx_tab/builds -o builds.json
python3 -I - builds.json > files.tsv <<'EOF'
import json,sys
b=json.load(open(sys.argv[1]))[0]
for f in b['files']: print(f"{f['filename']}\t{f['sha256']}\t{f['url']}")
EOF
cat files.tsv | cut -f1,2
while IFS=$'\t' read -r n h u; do
  if [ ! -s "$n" ] || ! echo "$h  $n" | sha256sum -c --quiet - 2>/dev/null; then curl -fL --retry 3 --max-time 3600 -o "$n" "$u"; fi
  echo "$h  $n" | sha256sum -c -
done < files.tsv
cp boot.img recovery.img nx-plat.dtimg $D/sd/switchroot/install/
cp bl31.bin bl33.bin boot.scr $D/sd/switchroot/android/
cd $D/sd/switchroot/android
curl -fsSL -o bootlogo_android.bmp https://wiki.lineageos.org/images/device_specific/nx/bootlogo_android.bmp
curl -fsSL -o icon_android_hue.bmp https://wiki.lineageos.org/images/device_specific/nx/icon_android_hue.bmp
file bootlogo_android.bmp icon_android_hue.bmp
cd $D/lineage
curl -fsSL --max-time 60 https://api.github.com/repos/MindTheGapps/15.0.0-arm64/releases/latest -o gapps.json
python3 -I - gapps.json > gapps.tsv <<'EOF'
import json,sys
r=json.load(open(sys.argv[1]))
print(r['tag_name'], file=sys.stderr)
for a in r['assets']:
  if a['name'].endswith('.zip'): print(f"{a['name']}\t{a.get('digest','')}\t{a['browser_download_url']}")
EOF
cat gapps.tsv
while IFS=$'\t' read -r n h u; do
  [ -s "$n" ] || curl -fL --retry 3 --max-time 1800 -o "$n" "$u"
  case "$h" in sha256:*) echo "${h#sha256:}  $n" | sha256sum -c -;; *) sha256sum "$n";; esac
done < gapps.tsv
cd $D/tools
[ -s platform-tools-windows.zip ] || curl -fL --max-time 600 -o platform-tools-windows.zip https://dl.google.com/android/repository/platform-tools-latest-windows.zip
sha256sum platform-tools-windows.zip
python3 -I -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" platform-tools-windows.zip $D/tools
ls $D/tools/platform-tools | head
du -sh $D
echo ANDROID_DL_DONE
