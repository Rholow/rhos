#!/bin/bash
# (root) Aurora Store 4.8.4 (open source Play Store client, from F-Droid) as a privileged system app in product.img:
# installs apps from Google's servers right away, no device certification or account required (anonymous mode).
set -euo pipefail
W=/home/usuario/sgo-lineage; O=$W/img-gapps; M=$W/mnt; DL=/home/usuario/sgo-rootfs/dl; mkdir -p $DL $M
A=$DL/com.aurora.store_76.apk
[ -s $A ] || curl -fL --retry 3 --max-time 600 -o $A https://f-droid.org/repo/com.aurora.store_76.apk
sha256sum $A
python3 -I -c "import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); n=z.namelist(); assert 'AndroidManifest.xml' in n and any(x.startswith('META-INF/') for x in n) or any(x.startswith('classes') for x in n); print('apk ok,', len(n), 'entradas')" $A
mount -o loop $O/product.img $M
mkdir -p $M/priv-app/AuroraStore $M/etc/permissions
cp -f $A $M/priv-app/AuroraStore/AuroraStore.apk
cat > $M/etc/permissions/privapp-permissions-com.aurora.store.xml <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<!-- RhOS: Aurora Store installs and updates apps without extra prompts -->
<permissions>
    <privapp-permissions package="com.aurora.store">
        <permission name="android.permission.INSTALL_PACKAGES"/>
        <permission name="android.permission.DELETE_PACKAGES"/>
        <permission name="android.permission.UPDATE_PACKAGES_WITHOUT_USER_ACTION"/>
    </privapp-permissions>
</permissions>
EOF
chmod 0755 $M/priv-app/AuroraStore; chmod 0644 $M/priv-app/AuroraStore/AuroraStore.apk $M/etc/permissions/privapp-permissions-com.aurora.store.xml
for f in $M/priv-app/AuroraStore $M/priv-app/AuroraStore/AuroraStore.apk $M/etc/permissions/privapp-permissions-com.aurora.store.xml; do setfattr -n security.selinux -v "u:object_r:system_file:s0" $f; done
ls -la $M/priv-app/AuroraStore; df -h $M | tail -1
sync; umount $M
/sbin/e2fsck -fn $O/product.img > /dev/null 2>&1 && echo "product.img íntegro" || { echo "product.img COM ERRO"; exit 1; }
chown usuario:usuario $O/product.img
echo AURORA_DONE
