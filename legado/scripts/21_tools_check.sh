#!/bin/bash
for t in fakeroot proot qemu-aarch64 qemu-aarch64-static mksquashfs unsquashfs mke2fs dpkg-deb curl wget zstd xz debootstrap; do printf '%-20s %s\n' $t "$(command -v $t || echo AUSENTE)"; done
mke2fs -V 2>&1 | head -1
ls /proc/sys/fs/binfmt_misc/ 2>/dev/null | head
df -h ~ /mnt/c | cat
curl -sI --max-time 15 https://cdimage.ubuntu.com/ubuntu-base/releases/ | head -1
curl -sI --max-time 15 https://repo.download.nvidia.com/jetson/t210/dists/r32.7/ 2>&1 | head -1
