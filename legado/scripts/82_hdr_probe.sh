#!/bin/bash
TC=~/sgo-toolchain-gcc9
find $TC -path "*include/sound/asound.h" | head -2
grep -n "SNDRV_PCM_IOCTL_WRITEI_FRAMES\|SNDRV_CTL_IOCTL_ELEM_LIST\|SNDRV_PROTOCOL_VERSION" $(find $TC -path "*include/sound/asound.h" | head -1) | head
grep -rn "LOOP_SET_DIRECT_IO" $(find $TC -path "*include/linux/loop.h" | head -1)
cat ~/sgo-rootfs/noble/etc/mke2fs.conf | sed -n 1,30p
~/sgo-rootfs/noble/sbin/mke2fs -V 2>&1 | head -2 || true
