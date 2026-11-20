#!/bin/bash
# Lists the latest Kron4ek Wine builds (x86-64, for Box64) and DXVK releases.
curl -fsSL --max-time 60 https://api.github.com/repos/Kron4ek/Wine-Builds/releases?per_page=3 | python3 -I -c "
import json,sys
for r in json.load(sys.stdin):
  print(r['tag_name'], r['published_at'])
  for a in r['assets']:
    if 'amd64' in a['name']: print('  ', a['name'], a['size'], a.get('digest'), a['browser_download_url'])"
curl -fsSL --max-time 60 https://api.github.com/repos/doitsujin/dxvk/releases/tags/v1.10.3 | python3 -I -c "
import json,sys; r=json.load(sys.stdin); print(r['tag_name']); [print('  ',a['name'],a['size'],a.get('digest'),a['browser_download_url']) for a in r['assets']]"
