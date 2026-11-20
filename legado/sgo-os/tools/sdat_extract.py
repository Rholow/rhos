#!/usr/bin/env python3
"""Extracts partition images from a block-based (non-A/B) Android OTA zip: <part>.new.dat.br + <part>.transfer.list.
Full OTAs only (transfer list commands: new, erase, zero). Brotli is decoded with the system 'brotli' tool.
usage: sdat_extract.py OTA.zip OUTDIR"""
import os, subprocess, sys, zipfile

ota, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
z = zipfile.ZipFile(ota)
names = [n[:-len(".transfer.list")] for n in z.namelist() if n.endswith(".transfer.list")]
for part in sorted(names):
    tl = z.read(part + ".transfer.list").decode().split("\n")
    version, total = int(tl[0]), int(tl[1])
    cmds = [l.split(" ") for l in tl[4 if version >= 2 else 2:] if l.strip()]
    dec = subprocess.Popen(["brotli", "-dc"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    # feed the compressed stream from the zip in a background thread
    import threading
    def feed():
        with z.open(part + ".new.dat.br") as s:
            for chunk in iter(lambda: s.read(1 << 20), b""): dec.stdin.write(chunk)
        dec.stdin.close()
    th = threading.Thread(target=feed); th.start()
    path = os.path.join(out, part + ".img")
    maxblk = 0
    with open(path, "wb") as o:
        for c in cmds:
            op, rng = c[0], [int(x) for x in c[1].split(",")]
            pairs = list(zip(rng[1::2], rng[2::2]))
            maxblk = max([maxblk] + [b for a, b in pairs])
            if op == "new":
                for a, b in pairs:
                    o.seek(a * 4096)
                    n = (b - a) * 4096
                    while n:
                        d = dec.stdout.read(min(n, 1 << 22))
                        if not d: raise SystemExit(f"{part}: fluxo terminou antes do esperado")
                        o.write(d); n -= len(d)
            elif op in ("erase", "zero"): pass
            else: raise SystemExit(f"{part}: comando {op} não suportado (OTA incremental?)")
        o.truncate(maxblk * 4096)
    th.join(); dec.wait()
    print(f"{part}: {maxblk * 4096} bytes ({total} blocos escritos)")
