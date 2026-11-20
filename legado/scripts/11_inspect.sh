#!/bin/bash
cd ~
echo "== Candidato =="; ls -la SGO_Candidato_PC_01; (cd SGO_Candidato_PC_01 && sha256sum * | cut -c1-16,65-)
echo "== SD_DRAFT =="; find SGO_Preparacao_04 -type f -printf '%s %p\n'
echo "== ini =="; cat SGO_Preparacao_04/REVIEW_ONLY/*.ini 2>/dev/null
echo "== kernel build =="; ls sgo-kernel-build-01 sgo-kernel-build-01/build | head -40
K=sgo-kernel-build-01/build/.config
echo "== kernel version =="; strings SGO_Candidato_PC_01/Image | grep -m1 "Linux version"
echo "== kernel config chave =="
grep -E "^(# )?CONFIG_(FB|FB_TEGRA|TEGRA_DC|FRAMEBUFFER_CONSOLE|FB_SIMPLE|DRM|DRM_TEGRA|VT|VT_CONSOLE|DEVTMPFS|DEVTMPFS_MOUNT|BLK_DEV_INITRD|RD_GZIP|INPUT_EVDEV|INPUT_JOYDEV|HID_NINTENDO|JOYCON|TOUCHSCREEN_STMFTS|TOUCHSCREEN_FTS|ZRAM|PSI|EXFAT_FS|VFAT_FS|EXT4_FS|SQUASHFS|OVERLAY_FS|BLK_DEV_LOOP|MMC_SDHCI_TEGRA|TMPFS|CGROUPS|NAMESPACES|ANDROID|ANDROID_BINDER_IPC|ANDROID_BINDERFS|ASHMEM|SND_SOC_TEGRA|BRCMFMAC|BT_HCIUART|USB_GADGET|USB_CONFIGFS|USB_F_ACM|SERIAL_8250|MODULES|TEGRA_GRHOST|TEGRA_NVMAP|GK20A|TEGRA_GK20A|UNIX|NET|INET|FHANDLE|EPOLL|SIGNALFD|TIMERFD|PM_SLEEP|SUSPEND|CPU_FREQ_DEFAULT_GOV[A-Z_]*|BACKLIGHT_CLASS_DEVICE|LOGO|CMDLINE|CMDLINE_FORCE|INITRAMFS_SOURCE)[ =]" $K
grep -cE "=m$" $K
echo "== modulos compilados =="; find sgo-kernel-build-01 -name '*.ko' | head -20; find sgo-kernel-build-01 -name '*.ko' | wc -l
echo "== initramfs do candidato =="; mkdir -p /tmp/ir && cd /tmp/ir && rm -rf * && (zcat ~/SGO_Candidato_PC_01/initramfs 2>/dev/null || cat ~/SGO_Candidato_PC_01/initramfs) | python3 -c "
import sys
d=sys.stdin.buffer.read();i=0
while i<len(d):
    if d[i:i+6]!=b'070701':break
    f=[int(d[i+6+8*k:i+14+8*k],16) for k in range(13)]
    ns=f[11];fs=f[6];name=d[i+110:i+110+ns-1].decode()
    print(oct(f[1]),fs,name)
    i=(i+110+ns+3)&~3;i=(i+fs+3)&~3
    if name=='TRAILER!!!':break
"
echo "== DevBase system =="; ls -la ~/SGO_DevBase_0.7.0/system ~/SGO_DevBase_0.7.0/native ~/SGO_DevBase_0.7.0/dist ~/SGO_DevBase_0.7.0/dist/* | head -70
wc -l ~/SGO_DevBase_0.7.0/system/*.c ~/SGO_DevBase_0.7.0/sgo/*.py | tail -40
