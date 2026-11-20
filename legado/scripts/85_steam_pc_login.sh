#!/bin/bash
# RhOS Steam mode on the PC (same code as the console, x86-64 build): QR login in a private test dir.
T=/tmp/rhos-steam-test; mkdir -p $T; chmod 700 $T; cd $T
rm -f qr.txt account state
/home/usuario/sgo-steam/out-x64/DepotDownloader sgo-login $T > login.log 2>&1
echo "rc=$?" >> login.log
