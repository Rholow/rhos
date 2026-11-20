#!/bin/bash
V=~/sgo-lineage/img/vendor.img
for f in /bin/lkm_loader.sh /bin/lkm_loader_target.sh; do echo "== $f"; /sbin/debugfs -R "cat $f" $V 2>/dev/null; done
echo "== non-ko in /lib/modules"; /sbin/debugfs -R 'ls /lib/modules' $V 2>/dev/null | tr -s ' ' '\n' | grep -v '\.ko$' | grep -E '^[a-z]'
