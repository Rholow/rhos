#!/bin/bash
cd /mnt/c/SGO_Work/sgo-os || exit 1
sed -i 's/VERSION_ID=2.2.0/VERSION_ID=2.4.0/; s/RhOS 2.2.0 (Rholow/RhOS 2.4.0 (Rholow/' tools/mkinitramfs.py
sed -i 's/#define SGO_VERSION "2.2.0"/#define SGO_VERSION "2.4.0"/' src/init.c src/ui.c
sed -i 's/RhOS 2.2.0 iniciando/RhOS 2.4.0 iniciando/' tests/test_boot_vm.sh
grep -n '2\.4\.0' tools/mkinitramfs.py src/init.c src/ui.c tests/test_boot_vm.sh
