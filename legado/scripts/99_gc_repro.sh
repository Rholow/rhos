#!/bin/bash
# (root) Reproduce "GC heap initialization failed 0x8007000E" of DepotDownloader: the Switch kernel has a 39-bit
# address space (512 GiB); .NET's GC reserves 256 GiB up front for its regions. Simulated with ulimit -v.
R=/home/usuario/sgo-rootfs/noble
DL=/opt/sgo-steam/DepotDownloader
unshare -m bash -c "
mount --make-rprivate /; mount -t proc proc $R/proc; mount --rbind /dev $R/dev; mount -t tmpfs tmpfs $R/tmp
echo '--- sem limite:'; chroot $R /bin/bash -c 'HOME=/root timeout 30 $DL 2>&1 | head -6'
for lim in 100 200 300; do
  for env in X=1 DOTNET_GCHeapHardLimit=0x60000000; do
    out=\$(chroot $R /bin/bash -c \"ulimit -v \$((lim*1024*1024)); env \$env HOME=/root timeout 30 $DL 2>&1 | head -2\")
    if echo \"\$out\" | grep -q 'GC heap'; then r=FALHA; else r=ok; fi
    echo \"ulimit=\${lim}GiB \$env -> \$r | \$(echo \"\$out\" | head -1 | cut -c1-80)\"
  done
done
"
