#!/bin/bash
# Refresh one line of the release SHA256SUMS after an in-place file change: 69_sums.sh <path relative to dados>
set -euo pipefail
cd /mnt/c/SGO_Work/release/RhOS_1.0/dados
for f in "$@"; do
  H=$(sha256sum "$f" | cut -d' ' -f1)
  sed -i -E "s#^[0-9a-f]{64}(  \./${f//\//\\/})\$#$H\1#" SHA256SUMS.txt
done
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256: todos conferem"
