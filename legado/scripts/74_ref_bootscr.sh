#!/bin/bash
ls ~/sgo-lineage | head -50
find ~ -maxdepth 4 \( -iname "*boot*.txt" -o -iname "boot.scr*" -o -iname "*.cmd" -o -iname "nx-plat*" -o -iname "*uenv*" \) 2>/dev/null | grep -v sgo-os-build | head -30
