#!/usr/bin/env python3
"""Card-visible paths: sgo/ -> rhos/, switchroot/sgo/ -> switchroot/rhos/. Internal /sgo/... mount points stay."""
import re, pathlib
B = pathlib.Path("/mnt/c/SGO_Work/sgo-os")
files = ["src/init.c", "src/ui.c", "src/sgo_android.c", "src/sgo_rt.c", "boot/RhOS.ini", "boot/LEIA.md", "tools/make_release.sh",
         "runtime/linux/usr/lib/sgo/netd", "runtime/linux/usr/lib/sgo/diag", "runtime/linux/usr/lib/sgo/steam-cli",
         "runtime/linux/usr/lib/sgo/session", "installer/Program.cs"]
rules = [
    (r"/sgo/sd/sgo/", "/sgo/sd/rhos/"), (r"/sgo/sd/sgo\b", "/sgo/sd/rhos"), (r"/sgo-sd/sgo/", "/sgo-sd/rhos/"),
    (r"switchroot/sgo/", "switchroot/rhos/"), (r"switchroot/sgo\b", "switchroot/rhos"),
    (r'\$D/sgo/', "$D/rhos/"), (r'"\$D/sgo/', '"$D/rhos/'),
    (r"`sgo/", "`rhos/"), (r"\bsgo/(wifi\.conf|runtimes|vendor\.img|android|vol|packages|apk|data\.img)", r"rhos/\1"),
    (r'"sgo", "vol"', '"rhos", "vol"'),
]
for f in files:
    p = B / f
    if not p.exists(): continue
    t = p.read_text(encoding="utf-8"); o = t
    for a, b in rules: t = re.sub(a, b, t)
    if t != o: p.write_text(t, encoding="utf-8"); print("alterado:", f, sum(1 for _ in re.finditer("rhos/", t)))
