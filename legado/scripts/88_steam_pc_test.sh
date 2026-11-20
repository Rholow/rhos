#!/bin/bash
# RhOS Steam mode on the PC (x86-64 build of the console code): QR login and then the full library, in one run.
T=$HOME/rhos-steam-test; mkdir -p $T; chmod 700 $T; cd $T
rm -f qr.txt account state library.tsv
DL=/home/usuario/sgo-steam/out-x64/DepotDownloader
$DL sgo-login $T > login.log 2>&1; echo "login rc=$?" > result.txt
S=$(date +%s)
( while sleep 5; do echo "[$(( $(date +%s) - S ))s] $(cat state 2>/dev/null) - $(wc -l < library.tsv 2>/dev/null) jogos" >> progress.txt; done ) &
W=$!
$DL sgo-library $T "$(head -n1 account)" > library.log 2>&1; rc=$?
kill $W
echo "library rc=$rc em $(( $(date +%s) - S )) s; estado: $(cat state)" >> result.txt
echo "jogos: $(wc -l < library.tsv)" >> result.txt
