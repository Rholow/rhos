#!/usr/bin/env python3
"""Minimal extractor for full Android A/B OTA payloads (payload.bin inside an OTA zip).
Supports the operations used by full OTAs: REPLACE, REPLACE_BZ, REPLACE_XZ, ZSTD, ZERO, DISCARD.
Verifies each partition against the SHA-256 recorded in the payload manifest.
usage: ota_extract.py OTA.zip OUTDIR [partition ...]"""
import bz2, hashlib, lzma, os, struct, subprocess, sys, zipfile

def varint(b, i):
    r = s = 0
    while True:
        c = b[i]; i += 1
        r |= (c & 0x7F) << s; s += 7
        if c < 0x80: return r, i

def fields(b):
    """Yields (field_number, wire_type, value) of one protobuf message."""
    i = 0
    while i < len(b):
        k, i = varint(b, i); f, w = k >> 3, k & 7
        if w == 0: v, i = varint(b, i)
        elif w == 1: v = b[i:i + 8]; i += 8
        elif w == 2: n, i = varint(b, i); v = b[i:i + n]; i += n
        elif w == 5: v = b[i:i + 4]; i += 4
        else: raise ValueError("wire type %d" % w)
        yield f, w, v

def parse_manifest(m):
    block, parts = 4096, []
    for f, w, v in fields(m):
        if f == 3 and w == 0: block = v
        elif f == 13:
            p = {"name": "", "ops": [], "size": 0, "hash": b""}
            for pf, pw, pv in fields(v):
                if pf == 1: p["name"] = pv.decode()
                elif pf == 7:
                    for xf, xw, xv in fields(pv):
                        if xf == 1: p["size"] = xv
                        elif xf == 2: p["hash"] = xv
                elif pf == 8:
                    op = {"type": 0, "off": 0, "len": 0, "dst": []}
                    for of, ow, ov in fields(pv):
                        if of == 1: op["type"] = ov
                        elif of == 2: op["off"] = ov
                        elif of == 3: op["len"] = ov
                        elif of == 6:
                            e = dict((ef, ev) for ef, ew, ev in fields(ov))
                            op["dst"].append((e.get(1, 0), e.get(2, 0)))
                    p["ops"].append(op)
            parts.append(p)
    return block, parts

def main():
    ota, out, want = sys.argv[1], sys.argv[2], set(sys.argv[3:])
    os.makedirs(out, exist_ok=True)
    z = zipfile.ZipFile(ota)
    info = z.getinfo("payload.bin")
    if info.compress_type != zipfile.ZIP_STORED: raise SystemExit("payload.bin comprimido no zip: não suportado")
    f = open(ota, "rb")
    f.seek(info.header_offset); h = f.read(30)
    base = info.header_offset + 30 + struct.unpack_from("<H", h, 26)[0] + struct.unpack_from("<H", h, 28)[0]
    f.seek(base)
    magic, ver, msize, ssize = struct.unpack(">4sQQI", f.read(24))
    if magic != b"CrAU" or ver != 2: raise SystemExit("payload inválido")
    block, parts = parse_manifest(f.read(msize))
    data0 = base + 24 + msize + ssize
    for p in parts:
        print(f"{p['name']:16s} {p['size']:>12d} bytes  {len(p['ops'])} operações")
    for p in parts:
        if want and p["name"] not in want: continue
        path = os.path.join(out, p["name"] + ".img")
        with open(path, "wb") as o:
            o.truncate(p["size"])
            for op in p["ops"]:
                t = op["type"]
                if t in (6, 7): continue                      # ZERO / DISCARD: already zero
                f.seek(data0 + op["off"]); d = f.read(op["len"])
                if t == 0: pass
                elif t == 1: d = bz2.decompress(d)
                elif t == 8: d = lzma.decompress(d)
                elif t == 14: d = subprocess.run(["zstd", "-dc"], input=d, capture_output=True, check=True).stdout
                else: raise SystemExit(f"{p['name']}: operação {t} não suportada (OTA incremental?)")
                pos = 0
                for start, num in op["dst"]:
                    n = num * block
                    o.seek(start * block); o.write(d[pos:pos + n]); pos += n
        hs = hashlib.sha256()
        with open(path, "rb") as r:
            for chunk in iter(lambda: r.read(1 << 20), b""): hs.update(chunk)
        ok = hs.digest() == p["hash"]
        print(f"{p['name']}: {'SHA-256 OK' if ok else 'SHA-256 DIVERGENTE'}")
        if not ok: raise SystemExit(1)

main()
