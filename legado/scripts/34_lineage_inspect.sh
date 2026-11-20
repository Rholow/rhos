#!/bin/bash
# Inspects the official LineageOS 22.2 nx_tab boot.img kernel and the build manifest (kernel/nvgpu revisions).
set -uo pipefail
A=/mnt/c/SGO_Work/android/lineage; W=~/sgo-lineage; mkdir -p $W; cd $W
echo "== manifest (kernel / nvidia / vendor)"
grep -iE 'kernel|nvgpu|nvidia|tegra|vendor_nvidia|foster|icosa|nx' $A/build-manifest.xml | grep -E 'project ' | sed -E 's/.*name="([^"]*)".*revision="([^"]*)".*/\1 \2/' | head -40
echo "== boot.img header"
python3 -I - $A/boot.img <<'EOF'
import struct,sys
d=open(sys.argv[1],'rb').read()
print('magic', d[:8])
ver=struct.unpack_from('<I',d,40)[0]
print('header_version', ver)
if ver>=3:
    ksz,rsz,osv,hsz=struct.unpack_from('<IIII',d,8)
    page=4096
    k=d[page:page+ksz]; r_off=page+((ksz+page-1)//page)*page; r=d[r_off:r_off+rsz]
else:
    ksz,kaddr,rsz,raddr,ssz,saddr,taddr,page=struct.unpack_from('<IIIIIIII',d,8)
    k=d[page:page+ksz]; r_off=page+((ksz+page-1)//page)*page; r=d[r_off:r_off+rsz]
print('kernel', len(k), 'ramdisk', len(r))
open('kernel.bin','wb').write(k); open('ramdisk.bin','wb').write(r)
EOF
file kernel.bin ramdisk.bin
# kernel may be gzip/lz4 compressed
case "$(file -b kernel.bin)" in *gzip*) zcat kernel.bin > Image;; *LZ4*) lz4 -dc kernel.bin > Image 2>/dev/null || python3 -c "print('sem lz4')";; *) cp kernel.bin Image;; esac
file Image; ls -l Image
strings Image | grep -m3 "Linux version"
# embedded config (IKCONFIG)
python3 -I - Image <<'EOF'
import sys,zlib
d=open(sys.argv[1],'rb').read()
i=d.find(b'IKCFG_ST')
if i<0: print('sem IKCONFIG'); sys.exit()
j=d.find(b'IKCFG_ED',i)
cfg=zlib.decompress(d[i+8:j],16+zlib.MAX_WBITS)
open('lineage.config','wb').write(cfg); print('config extraida', len(cfg))
EOF
[ -f lineage.config ] && grep -E '^CONFIG_(GK20A|NVGPU|TEGRA_GK20A|ANDROID_BINDER|ANDROID_BINDERFS|ASHMEM|JOYSTICK_JOYCON|EXFAT|VFAT_FS|SQUASHFS|OVERLAY_FS|EXT4_FS|F2FS_FS|BLK_DEV_LOOP|DRM_TEGRA|BRCMFMAC|BT_HCIUART|MODULES|SECURITY_SELINUX|NAMESPACES|PID_NS|BRIDGE|VETH|CGROUPS|ZRAM|FB_TEGRA|TEGRA_DC)=' lineage.config
[ -f lineage.config ] && grep -c '=m$' lineage.config
