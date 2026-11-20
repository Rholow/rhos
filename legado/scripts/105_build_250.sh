#!/bin/bash
# RhOS 2.5.0: build the userspace (Loja nativa) and show only warnings/errors
cd /mnt/c/SGO_Work/sgo-os || exit 1
bash build.sh > /tmp/rhos-build-250.log 2>&1
rc=$?
grep -E 'warning|error' /tmp/rhos-build-250.log | head -80
tail -n 4 /tmp/rhos-build-250.log
echo "BUILD_RC=$rc"
