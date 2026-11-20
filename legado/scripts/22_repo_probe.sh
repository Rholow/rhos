#!/bin/bash
cd ~/sgo-rootfs-dl/idx
curl -sL --max-time 60 -o gman-noble.Packages https://theofficialgman.github.io/l4t-debs/dists/l4t/noble/binary-arm64/Packages
awk '/^Package:/{p=$2}/^Version:/{print p, $2}' gman-noble.Packages | sort -u | tr '\n' ';' | head -c 6000; echo
for p in nvidia-l4t-core nvidia-l4t-3d-core switch-bsp nvidia-l4t-init; do
 awk -v P=$p 'BEGIN{RS=""} $0 ~ "(^|\n)Package: "P"\n" {print; print "----"}' gman-noble.Packages | grep -E '^(Package|Version|Depends|Pre-Depends|Size)'; done
