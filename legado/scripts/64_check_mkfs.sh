#!/bin/bash
F=/mnt/c/SGO_Work/release/RhOS_1.0/dados/sd/switchroot/rhos/initramfs
echo "lazy_itable_init: $(zcat "$F" | grep -ac 'lazy_itable_init=1')"
echo "lazy_journal_init: $(zcat "$F" | grep -ac 'lazy_journal_init')"
echo "mkfs.ext4: $(zcat "$F" | grep -ac '/sbin/mkfs.ext4')"
