#!/bin/bash
# Same SGO-mode source built for linux-x64 to validate the Steam QR flow natively on the PC (the ARM64 build is what ships).
set -uo pipefail
D=~/sgo-steam; S=$D/src/DepotDownloader; DN=$HOME/dotnet
export DOTNET_ROOT=$DN PATH=$DN:$PATH DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
cd $S; dotnet publish -c Release -r linux-x64 --self-contained true -p:PublishSingleFile=true -o $D/out-x64 > $D/publish-x64.log 2>&1 || { tail $D/publish-x64.log; exit 1; }
Q=$D/qrtest; rm -rf $Q; mkdir -p $Q; cd $Q
timeout 60 $D/out-x64/DepotDownloader sgo-login $Q > run.log 2>&1 &
P=$!
for i in $(seq 1 60); do [ -s $Q/qr.txt ] && break; sleep 1; done
kill $P 2>/dev/null; wait $P 2>/dev/null
cat $Q/state; tail -3 run.log | cut -c1-120
if [ -s $Q/qr.txt ]; then head -1 $Q/qr.txt | cut -c1-34; echo "matriz: $(($(wc -l < $Q/qr.txt)-1)) linhas"; cp $Q/qr.txt /home/usuario/sgo-steam/qr_sample.txt; echo QR_OK; else echo QR_FALHOU; fi
