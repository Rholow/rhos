#!/bin/bash
# (root) Which device/sysfs paths does the NVIDIA Tegra X driver probe? + Vulkan ICD link check
R=/home/usuario/sgo-rootfs/noble; B=/home/usuario/sgo-os-build
which strace >/dev/null || apt-get install -y strace >/dev/null 2>&1
ls -la $R/etc/vulkan/icd.d/; readlink -f $R/etc/vulkan/icd.d/nvidia_icd.json
find $R/usr/lib/aarch64-linux-gnu/tegra $R/usr/share -name 'nvidia_icd.json' 2>/dev/null
unshare -m bash -c "
mount --make-rprivate /
mount -t tmpfs tmpfs $R/dev; mknod -m 666 $R/dev/null c 1 3; mknod -m 666 $R/dev/ptmx c 5 2; mknod -m 666 $R/dev/zero c 1 5
mkdir -p $R/dev/pts; mount -t devpts -o newinstance,ptmxmode=0666 devpts $R/dev/pts
mount -t proc proc $R/proc; mount -t tmpfs tmpfs $R/tmp; cp $B/bin/vtshim.so $R/tmp/
timeout 90 strace -f -e trace=openat,open,stat,access,newfstatat,readlinkat -o /tmp/xs.txt chroot $R env LD_PRELOAD=/tmp/vtshim.so /usr/lib/xorg/Xorg :7 vt1 -nolisten tcp -keeptty -novtswitch -logfile /tmp/x.log >/dev/null 2>&1
grep -E '\"/(dev|sys)/' /tmp/xs.txt | grep -vE 'dev/(null|zero|pts|ptmx|tty)' | sed 's/^[0-9]* //' | cut -c1-160 | sort | uniq | head -80
"
