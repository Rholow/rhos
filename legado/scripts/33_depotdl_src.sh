#!/bin/bash
set -euo pipefail
D=~/sgo-steam; mkdir -p $D; cd $D
curl -fsSL --max-time 60 https://api.github.com/repos/SteamRE/DepotDownloader/releases/latest -o rel.json
python3 -I -c "
import json,sys; r=json.load(open('rel.json')); print(r['tag_name'], r['published_at'])
for a in r['assets']: print(a['name'], a['size'], a.get('digest'), a['browser_download_url'])
print('SRC', r['tarball_url'])"
TAG=$(python3 -I -c "import json; print(json.load(open('rel.json'))['tag_name'])")
[ -d src ] || { curl -fsSL -o src.tgz "https://codeload.github.com/SteamRE/DepotDownloader/tar.gz/refs/tags/$TAG"; mkdir src; tar xzf src.tgz -C src --strip-components=1; }
grep -rn -i "qr" src/DepotDownloader/*.cs | head -30
grep -rn "LoginTokens\|AccessToken\|GuardData" src/DepotDownloader/*.cs | head -20
grep -n "TargetFramework\|PackageReference" src/DepotDownloader/*.csproj
