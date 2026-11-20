#!/bin/bash
# Starts a real Steam QR login session (ARM64 binary under qemu-user) only until the QR file appears, then stops it.
D=~/sgo-steam/qrtest; rm -rf $D; mkdir -p $D; cd $D
export DOTNET_GCHeapHardLimit=0x20000000
timeout 90 qemu-aarch64 -L /home/usuario/sgo-rootfs/noble ~/sgo-steam/out/DepotDownloader sgo-login $D > run.log 2>&1 &
P=$!
for i in $(seq 1 90); do [ -s $D/qr.txt ] && break; sleep 1; done
kill $P 2>/dev/null; wait $P 2>/dev/null
cat $D/state 2>/dev/null; tail -5 run.log
if [ -s $D/qr.txt ]; then head -1 $D/qr.txt | cut -c1-40; echo "linhas da matriz: $(($(wc -l < $D/qr.txt)-1)) x $(sed -n 2p $D/qr.txt | tr -d '\n' | wc -c)"; echo QR_OK; else echo QR_FALHOU; fi
