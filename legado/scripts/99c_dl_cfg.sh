#!/bin/bash
F=/home/usuario/sgo-rootfs/noble/opt/sgo-steam/DepotDownloader
strings -n 8 $F | grep -E 'System\.GC|configProperties|"tfm"|Microsoft.NETCore.App"|"version": "[0-9]' | head -20
grep -n 'GCRegion\|publish\|SelfContained\|net[0-9]' /mnt/c/SGO_Work/scripts/41_depotdl_build.sh | head
