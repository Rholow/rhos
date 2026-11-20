#!/bin/bash
truncate -s 192M /tmp/t.img
/sbin/mke2fs -t ext4 -F -q -L RhOS -m 1 -i 32768 -J size=128 -O ^orphan_file,^large_dir,^casefold,^fast_commit,^stable_inodes,^metadata_csum_seed -E lazy_itable_init=1,nodiscard /tmp/t.img; echo "rc=$?"
/sbin/mke2fs -t ext4 -F -q -L RhOS -m 1 -i 32768 -O ^orphan_file,^large_dir,^casefold,^fast_commit,^stable_inodes,^metadata_csum_seed -E lazy_itable_init=1,nodiscard /tmp/t.img; echo "sem -J rc=$?"
rm -f /tmp/t.img
