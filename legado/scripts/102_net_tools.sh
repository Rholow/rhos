#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
for b in ip iptables iptables-legacy iptables-nft dnsmasq udhcpc busybox dhclient sqlite3; do
  p=$(chroot $R /bin/sh -c "command -v $b"); echo "$b: ${p:-AUSENTE}"
done
chroot $R python3 -c "import sqlite3; print('python sqlite3 ok')"
chroot $R python3 -c "import google.protobuf; print('protobuf ok')" 2>&1 | tail -1
readlink -f $R/usr/sbin/iptables
grep -E 'CONFIG_(VETH|NET_NS|NF_NAT|IP_NF_TARGET_MASQUERADE|NF_NAT_MASQUERADE|CGROUP_FREEZER|IP_NF_NAT|NF_TABLES)=' /home/usuario/sgo-kernel-build-01/build-lineage/.config
