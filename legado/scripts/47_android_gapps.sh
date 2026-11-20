#!/bin/bash
# (root) Integrates MindTheGapps 15 (Play Store) into the LineageOS 22.2 partition images offline, the way the
# package's own installer would on a phone: system/product/* -> product, system/system_ext/* -> system_ext,
# the rest -> system. Images are enlarged first; every image is fsck-checked at the end.
set -euo pipefail
W=/home/usuario/sgo-lineage; I=$W/img; O=$W/img-gapps; X=$W/gapps; M=$W/mnt
Z=/mnt/c/SGO_Work/android/lineage/MindTheGapps-15.0.0-arm64-20260915_032013.zip
command -v setfattr >/dev/null || DEBIAN_FRONTEND=noninteractive apt-get install -y attr > /dev/null
rm -rf $O $X; mkdir -p $O $X $M
python3 -I -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" $Z $X
for p in system system_ext product odm vendor; do cp --sparse=always $I/$p.img $O/$p.img; done
grow() {   # image, extra MiB
  /sbin/e2fsck -fy $1 > /dev/null 2>&1 || true
  local sz=$(stat -c %s $1); truncate -s $((sz + $2 * 1048576)) $1
  /sbin/resize2fs $1 > /dev/null 2>&1
}
copy_tree() {  # src dir, mounted image dir
  [ -d "$1" ] || return 0
  ( cd "$1" && find . -type d ) | while read -r d; do mkdir -p "$2/$d"; chmod 0755 "$2/$d"; setfattr -n security.selinux -v "u:object_r:system_file:s0" "$2/$d" 2>/dev/null || true; done
  ( cd "$1" && find . -type f ) | while read -r f; do
    cp -f "$1/$f" "$2/$f"; chmod 0644 "$2/$f"; chown 0:0 "$2/$f"
    setfattr -n security.selinux -v "u:object_r:system_file:s0" "$2/$f" 2>/dev/null || true
  done
}
S=$X/system
du -sh $S/product $S/system_ext 2>/dev/null || true
grow $O/product.img 800
grow $O/system_ext.img 200
grow $O/system.img 100
mount -o loop $O/product.img $M; copy_tree $S/product $M; sync; umount $M
mount -o loop $O/system_ext.img $M; copy_tree $S/system_ext $M; sync; umount $M
mount -o loop $O/system.img $M
for d in $S/*; do b=$(basename $d); case $b in product|system_ext) ;; *) [ -d $d ] && copy_tree $d $M/system/$b || { cp -f $d $M/system/$b; chmod 0644 $M/system/$b; }; ;; esac; done
grep -q "^ro.setupwizard.mode" $M/system/build.prop || true
sync; umount $M
for p in system system_ext product odm vendor; do
  /sbin/e2fsck -fn $O/$p.img > /dev/null 2>&1 && echo "$p.img íntegro ($(du -h --apparent-size $O/$p.img | cut -f1))" || { echo "$p.img COM ERRO"; exit 1; }
done
/sbin/debugfs -R "ls /priv-app" $O/product.img 2>/dev/null | tr -s ' ' '\n' | grep -iE 'vending|gms|phonesky|GoogleServices' | head
chown -R usuario:usuario $O
echo GAPPS_DONE
