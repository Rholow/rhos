#!/bin/bash
# (root) Run the runtime's real Xorg (emulated aarch64) with vtshim and print the FULL log, to see the
# stage where it stops after the console (no Tegra GPU on a PC, so the nvidia driver will fail - we want
# to see if the module loads and what it looks for: /dev nodes, sysfs, libs).
set -u
R=${R:-/home/usuario/sgo-rootfs/noble}; B=/home/usuario/sgo-os-build
CONF=${1:-}
unshare -m bash -c "
mount --make-rprivate /
mount -t tmpfs tmpfs $R/dev; mknod -m 666 $R/dev/null c 1 3; mknod -m 666 $R/dev/ptmx c 5 2; mknod -m 666 $R/dev/zero c 1 5
mkdir -p $R/dev/pts; mount -t devpts -o newinstance,ptmxmode=0666 devpts $R/dev/pts
mount -t proc proc $R/proc; mount -t tmpfs tmpfs $R/tmp; cp $B/bin/vtshim.so $R/tmp/
[ -n '$CONF' ] && cp '$CONF' $R/tmp/x.conf
timeout 90 chroot $R env LD_PRELOAD=/tmp/vtshim.so /usr/lib/xorg/Xorg :7 vt1 -nolisten tcp -keeptty -novtswitch -logverbose 7 -logfile /tmp/x.log \$( [ -n '$CONF' ] && echo -config /tmp/x.conf ) >/dev/null 2>&1
cat $R/tmp/x.log | grep -vE '^\s+\[|ABI class|Module class|compiled for|Loading sub module' | head -150
"
