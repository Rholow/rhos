#!/bin/bash
# Rebuild userspace (warnings shown) and capture the RhOS interface screenshots.
set -uo pipefail
bash /mnt/c/SGO_Work/sgo-os/build.sh > /tmp/build71.log 2>&1 || { grep -E 'error' /tmp/build71.log | head -30; exit 1; }
grep -E 'warning' /tmp/build71.log | head -20
bash /mnt/c/SGO_Work/sgo-os/tests/test_ui_rhos.sh 2>&1 | tail -4
