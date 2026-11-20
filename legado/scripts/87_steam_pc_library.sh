#!/bin/bash
# RhOS Steam mode on the PC: library of the account logged in by 85_steam_pc_login.sh (batched requests).
T=/tmp/rhos-steam-test; cd $T
tail -3 login.log; echo "conta: $(cat account 2>/dev/null)"
S=$(date +%s)
( while sleep 5; do echo "  [$(( $(date +%s) - S ))s] $(cat state 2>/dev/null) - $(wc -l < library.tsv 2>/dev/null) linhas"; done ) &
W=$!
/home/usuario/sgo-steam/out-x64/DepotDownloader sgo-library $T "$(head -n1 account)" > library.log 2>&1; rc=$?
kill $W
echo "rc=$rc em $(( $(date +%s) - S )) s; estado: $(cat state)"
grep -vE '^Got AppInfo' library.log | tail -5
echo "jogos: $(wc -l < library.tsv)"; head -5 library.tsv | cut -f1-3
