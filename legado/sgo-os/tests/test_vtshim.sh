#!/bin/bash
# (root) The runtime's real Xorg (aarch64, emulated) on a "kernel without virtual terminals": hide /dev/tty*
# and check that with vtshim.so Xorg gets past the VT stage (it then stops later: no NVIDIA GPU on a PC).
set -u
R=/home/usuario/sgo-rootfs/noble; B=/home/usuario/sgo-os-build
cp $B/bin/vtshim.so $R/tmp/vtshim.so
run() {
  unshare -m bash -c "mount --make-rprivate /; mount -t tmpfs tmpfs $R/dev; mknod -m 666 $R/dev/null c 1 3; mknod -m 666 $R/dev/ptmx c 5 2; mknod -m 666 $R/dev/zero c 1 5; mkdir -p $R/dev/pts; mount -t devpts -o newinstance,ptmxmode=0666 devpts $R/dev/pts; mount -t proc proc $R/proc; mount -t tmpfs tmpfs $R/tmp; cp $B/bin/vtshim.so $R/tmp/; timeout 60 chroot $R env $1 /usr/lib/xorg/Xorg :7 vt1 -nolisten tcp -keeptty -novtswitch -logfile /tmp/x.log 2>&1 | grep -E 'virtual console|Fatal|EE\)' | head -4"
}
echo "-- sem vtshim:"; a=$(run "A=1"); echo "$a"
echo "-- com vtshim:"; b=$(run "LD_PRELOAD=/tmp/vtshim.so"); echo "$b"
echo "$a" | grep -q "virtual console" && echo "ok: sem vtshim reproduz o erro do console" || echo "aviso: erro de console não reproduzido"
echo "$b" | grep -q "virtual console" && { echo "FALHOU: vtshim não passou da etapa do console"; exit 1; } || echo "ok: com vtshim o Xorg passa da etapa do console"
