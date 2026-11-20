#!/bin/bash
# (root) Pretend to be a Tegra X1 in sysfs so the NVIDIA X driver goes one step further and shows which
# device nodes it needs (to compare with what the LineageOS kernel creates on the Switch).
R=/home/usuario/sgo-rootfs/noble; B=/home/usuario/sgo-os-build
unshare -m bash -c "
mount --make-rprivate /
mount -t tmpfs tmpfs $R/dev; mknod -m 666 $R/dev/null c 1 3; mknod -m 666 $R/dev/ptmx c 5 2; mknod -m 666 $R/dev/zero c 1 5
mkdir -p $R/dev/pts; mount -t devpts -o newinstance,ptmxmode=0666 devpts $R/dev/pts
mount -t tmpfs tmpfs $R/sys; mkdir -p $R/sys/module/tegra_fuse/parameters $R/sys/devices/soc0
echo 33 > $R/sys/module/tegra_fuse/parameters/tegra_chip_id; echo 0 > $R/sys/module/tegra_fuse/parameters/tegra_platform
echo 2 > $R/sys/module/tegra_fuse/parameters/tegra_chip_rev; echo 33 > $R/sys/devices/soc0/soc_id; echo A02 > $R/sys/devices/soc0/revision
mount -t proc proc $R/proc; mount -t tmpfs tmpfs $R/tmp; cp $B/bin/vtshim.so $R/tmp/
timeout 90 strace -f -e trace=openat,newfstatat,ioctl -o /tmp/xs.txt chroot $R env LD_PRELOAD=/tmp/vtshim.so /usr/lib/xorg/Xorg :7 vt1 -nolisten tcp -keeptty -novtswitch -logfile /tmp/x.log >/dev/null 2>&1
grep -E '\"/(dev|sys)/' /tmp/xs.txt | grep -vE 'dev/(null|zero|pts|ptmx|tty)' | sed 's/^[0-9]* //' | cut -c1-140 | sort | uniq | head -60
echo '--- /dev:'; grep openat /tmp/xs.txt | grep -o '/dev/[^\"]*\".*' | grep -vE '^/dev/(null|zero|pts|ptmx|tty)' | cut -c1-110 | sort | uniq -c | head -40
cp /tmp/xs.txt /root/xorg-strace.txt
echo ---; grep -E 'EE|NVIDIA\(' $R/tmp/x.log | head -30
"
