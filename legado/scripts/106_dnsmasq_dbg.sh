#!/bin/bash
AN=/mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/android-net
pkill -9 -x dnsmasq
export DNSMASQ_EXTRA="--log-dhcp --log-facility=-"
try() {
  ip netns add tdh; ip link add rhos-and0 type veth peer name eth0 netns tdh
  ip addr add 10.77.0.1/30 dev rhos-and0; ip link set rhos-and0 up
  sh $AN $1 > /tmp/an.log 2>&1 & RP=$!; sleep 2
  ip netns exec tdh sh -c 'ip link set eth0 up; busybox udhcpc -i eth0 -n -q -t 3 -s /bin/true' 2>&1 | tail -1
  tail -8 /tmp/an.log
  kill $RP 2>/dev/null; sleep 0.5; pkill -9 -x dnsmasq; ip netns del tdh; ip link del rhos-and0 2>/dev/null
}
echo "== up"; try up
echo "== run"; try run
