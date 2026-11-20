#!/bin/bash
bash /mnt/c/SGO_Work/sgo-os/build.sh > /tmp/b.log 2>&1; echo "build rc=$?"
grep -E "error|warning" /tmp/b.log | head
bash /mnt/c/SGO_Work/sgo-os/tests/test_android_container.sh 2>&1 | tail -2
strings ~/sgo-os-build/bin/sgo-android | grep -c android-rede-propria
