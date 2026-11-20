#!/bin/bash
# U-Boot (bl33.bin) built-in environment: where the screen output and the autoboot text come from
U=/mnt/c/SGO_Work/release/RhOS_2.0/dados/sd/switchroot/rhos/bl33.bin
strings -n 6 $U | grep -E '^(stdout|stderr|stdin|bootdelay|silent|splash|bootcmd|preboot)=|Hit any key|autoboot' | head -20
strings -n 6 $U | grep -iE 'splash|logo|bmp|progress' | head -20
