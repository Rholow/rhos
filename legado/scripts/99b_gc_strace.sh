#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
ls -la $R/opt/sgo-steam/ | head -30
cat $R/opt/sgo-steam/*.runtimeconfig.json 2>/dev/null
cp /usr/bin/qemu-aarch64-static $R/opt/rhos-qemu-test
unshare -m bash -c "mount --make-rprivate /; mount -t proc proc $R/proc; mount --rbind /dev $R/dev
chroot $R /usr/bin/env HOME=/root /opt/rhos-qemu-test -strace /opt/sgo-steam/DepotDownloader > /tmp/o.txt 2> /tmp/e.txt
grep -o 'mmap([^,]*,[0-9]*,[A-Z_|]*[^=]*= [-0-9a-fx]*[a-z=0-9 ]*' /tmp/e.txt | awk -F, '{print \$2, \$0}' | sort -n | tail -8 | cut -c1-200
grep -c mmap /tmp/e.txt; grep -E 'errno=12' /tmp/e.txt | head
grep -E 'prlimit|getrlimit|sysinfo|/proc/meminfo|cgroup' /tmp/e.txt | head -10"
rm -f $R/opt/rhos-qemu-test
