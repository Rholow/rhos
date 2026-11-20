#!/bin/bash
for d in nx_tab nx; do
 echo "## $d"; curl -sL --max-time 30 "https://download.lineageos.org/api/v2/devices/$d/builds" | python3 -I -c "
import json,sys
try: b=json.load(sys.stdin)
except Exception as e: print('sem json', e); sys.exit()
for x in b[:3]:
  print(x.get('version'), x.get('date'), x.get('type'))
  for f in x.get('files',[]): print('   ', f.get('filename'), f.get('size'), f.get('sha256'), f.get('url'))
"
done
printf '%s ' "$(curl -s -o /dev/null -w '%{http_code}' -L --max-time 20 https://wiki.lineageos.org/devices/nx_tab/install/)"; echo wiki
curl -sL --max-time 30 https://download.switchroot.org/android-11/hashes.txt | head
