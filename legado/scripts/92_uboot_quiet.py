#!/usr/bin/env python3
# U-Boot (bl33.bin) quiet boot: its built-in environment sends console output to the screen too
# ("stdout=serial,vidconsole"), which printed "Hit any key to stop autoboot..." over the RhOS logo.
# Same-length replacement: unknown console device names are skipped by U-Boot's console mux, so only the
# (unconnected) serial port is left. A copy of the original is kept next to the release sources.
import sys, shutil, os
p = sys.argv[1]; bak = sys.argv[2]
d = open(p, "rb").read()
if not os.path.exists(bak): shutil.copyfile(p, bak)
n = 0
for k in (b"stdout", b"stderr"):
    old = k + b"=serial,vidconsole"; new = k + b"=serial,noscreen00"
    assert len(old) == len(new)
    n += d.count(old); d = d.replace(old, new)
open(p, "wb").write(d)
print("substituições:", n)
