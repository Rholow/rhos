#!/usr/bin/env python3
"""Build a schema-1 .sgo package (ZIP_STORED, deterministic) from an ELF and optional extra payload files.
usage: mksgo.py OUT.sgo ID VERSION NAME ELF [perm,perm] [extra_src=payload/rel ...]"""
import hashlib, json, sys, zipfile

out, app_id, version, name, elf = sys.argv[1:6]
perms = [p for p in (sys.argv[6].split(",") if len(sys.argv) > 6 else []) if p]
entry = "payload/bin/" + app_id.split(".")[-1]
members = {entry: open(elf, "rb").read()}
for extra in sys.argv[7:]:
    src, rel = extra.split("=", 1)
    members[rel] = open(src, "rb").read()
manifest = {"schema": 1, "id": app_id, "version": version, "name": name, "arch": "aarch64",
            "runtime": "native-linux-aarch64", "abi": "linux-gnu-aarch64-experimental-v1",
            "entrypoint": entry, "dependencies": [], "permissions": perms,
            "files": {k: hashlib.sha256(v).hexdigest() for k, v in sorted(members.items())}}
with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
    def put(n, data):
        info = zipfile.ZipInfo(n, (1980, 1, 1, 0, 0, 0))
        info.external_attr = 0o100644 << 16
        z.writestr(info, data)
    put("manifest.json", json.dumps(manifest, ensure_ascii=False, indent=1).encode())
    for k in sorted(members):
        put(k, members[k])
print(out, hashlib.sha256(open(out, "rb").read()).hexdigest())
