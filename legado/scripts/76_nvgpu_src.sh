#!/bin/bash
K=~/sgo-kernel-build-01
ls $K | head
N=$(find $K -maxdepth 4 -type d -name nvgpu | head -3); echo "$N"
for d in $N; do grep -rn "devfreq_add_device\|gk20a_scale_init(" $d --include=*.c | head; done
for d in $N; do grep -rn "railgate_delay\|can_railgate\|\"railgate_enable\"" $d/drivers/gpu/nvgpu/os/linux/sysfs.c 2>/dev/null | head -5; done
