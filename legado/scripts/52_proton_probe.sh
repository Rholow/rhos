#!/bin/bash
grep -a -o "firmware_class.path=/vendor/firmware" /mnt/c/SGO_Work/release/RhOS_1.0/dados/sd/switchroot/sgo/boot.scr | head -1
curl -fsSL --max-time 60 "https://api.github.com/repos/GloriousEggroll/proton-ge-custom/releases?per_page=2" | python3 -I -c "
import json,sys
for r in json.load(sys.stdin):
  print(r['tag_name'], r['published_at'])
  for a in r['assets']: print('  ', a['name'], a['size'], a.get('digest'), a['browser_download_url'])"
