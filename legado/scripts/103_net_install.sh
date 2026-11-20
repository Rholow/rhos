#!/bin/bash
# (root) Android's own network (veth + NAT + DHCP): iptables (legacy xtables: the 4.9 kernel has no nf_tables) + dnsmasq-base
set -e
R=/home/usuario/sgo-rootfs/noble
mount -t proc proc $R/proc; mount --rbind /dev $R/dev; trap 'umount -l $R/proc; umount -l $R/dev' EXIT
cp $R/etc/resolv.conf $R/etc/resolv.conf.rhos-keep; cp /etc/resolv.conf $R/etc/resolv.conf
chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends iptables dnsmasq-base 2>&1 | grep -E '^(Setting up|Get|E:)' | head
cp $R/etc/resolv.conf.rhos-keep $R/etc/resolv.conf; rm -f $R/etc/resolv.conf.rhos-keep
chroot $R update-alternatives --set iptables /usr/sbin/iptables-legacy
chroot $R apt-get clean
chroot $R /bin/sh -c 'command -v iptables dnsmasq; iptables --version'
