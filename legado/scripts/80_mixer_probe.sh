#!/bin/bash
M=/home/usuario/sgo-mnt-vendor
mkdir -p $M; mountpoint -q $M || mount -o loop,ro /home/usuario/sgo-lineage/img-gapps/vendor.img $M
find $M -iname "*mixer*" -o -iname "audio_policy_configuration*.xml" -o -iname "*audio*nx*" | head -20
F=$(find $M -iname "mixer_paths*.xml" | head -1); echo "F=$F"
mkdir -p /mnt/c/SGO_Work/ref/audio; cp $(find $M -iname "mixer_paths*.xml") /mnt/c/SGO_Work/ref/audio/ 2>/dev/null
find $M -iname "*audio*.xml" -exec cp {} /mnt/c/SGO_Work/ref/audio/ \; 2>/dev/null
ls -la /mnt/c/SGO_Work/ref/audio
