#!/usr/bin/env python3
"""Deterministic cpio-newc + gzip initramfs for Switch Gaming OS. usage: mkinitramfs.py BUILD_DIR OUT"""
import gzip, io, os, sys

build, out = sys.argv[1], sys.argv[2]
entries = []   # (name, mode, data, rdev)
def d(name): entries.append((name, 0o040755, b"", (0, 0)))
def f(name, path, mode=0o100755): entries.append((name, mode, open(path, "rb").read(), (0, 0)))
def t(name, text): entries.append((name, 0o100644, text.encode(), (0, 0)))

for name in ["dev", "proc", "sys", "run", "tmp", "etc", "sgo", "sgo/bin", "sgo/preload", "sgo/data", "sgo/sd"]:
    d(name)
entries.append(("dev/console", 0o020600, b"", (5, 1)))
entries.append(("dev/null", 0o020666, b"", (1, 3)))
f("init", f"{build}/bin/sgo-init")
f("sgo/bin/sgo-ui", f"{build}/bin/sgo-ui")
f("sgo/bin/sgo-pkg", f"{build}/bin/sgo-pkg")
f("sgo/bin/sgo-rt", f"{build}/bin/sgo-rt")
f("sgo/bin/sgo-android", f"{build}/bin/sgo-android")
f("sgo/bin/sgo-bthci", f"{build}/bin/sgo-bthci")
# kernel modules built from the same sources + configuration as the official LineageOS kernel (CRC-verified):
# hci_vhci (Bluetooth bridge) and binfmt_misc (x86 programs run through Box64 transparently)
moddir = f"{build}/modules"
if os.path.isdir(moddir):
    d("sgo/modules")
    for name in sorted(os.listdir(moddir)):
        if name.endswith(".ko"):
            f("sgo/modules/" + name, f"{moddir}/{name}", 0o100644)
# RhOS scripts/configs of the runtimes: copied over the runtime at every boot (no need to rewrite its squashfs)
rtsrc = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "runtime")
d("sgo/rtfiles")
for rt in sorted(os.listdir(rtsrc)):
    base = os.path.join(rtsrc, rt)
    for top, dirs, files in sorted(os.walk(base)):
        dirs.sort()
        rel = os.path.relpath(top, base)
        dst = f"sgo/rtfiles/{rt}" + ("" if rel == "." else "/" + rel.replace(os.sep, "/"))
        d(dst)
        for fn in sorted(files):
            data = open(os.path.join(top, fn), "rb").read().replace(b"\r\n", b"\n")
            entries.append((dst + "/" + fn, 0o100755 if data.startswith(b"#!") else 0o100644, data, (0, 0)))
        if rt == "linux" and rel.replace(os.sep, "/") == "usr/lib/sgo" and os.path.exists(f"{build}/bin/sgo-padd"):
            f(dst + "/sgo-padd", f"{build}/bin/sgo-padd")      # Joy-Con pair -> one gamepad for games (static aarch64)
            if os.path.exists(f"{build}/bin/vtshim.so"):
                f(dst + "/vtshim.so", f"{build}/bin/vtshim.so", 0o100644)   # Xorg without virtual terminals
            if os.path.exists(f"{build}/bin/xthreads.so"):
                f(dst + "/xthreads.so", f"{build}/bin/xthreads.so", 0o100644)   # Mesa GLX in the fbdev fallback
if os.path.exists(f"{build}/gen/bootanimation.zip"):
    d("sgo/android")
    f("sgo/android/bootanimation.zip", f"{build}/gen/bootanimation.zip", 0o100644)   # shown while an Android app starts
d("vendor")
# firmware needed by built-in drivers before init mounts the vendor image (USB host controller)
fwdir = f"{build}/fw"
if os.path.isdir(fwdir):
    d("vendor/firmware")
    for name in sorted(os.listdir(fwdir)):
        f("vendor/firmware/" + name, f"{fwdir}/{name}", 0o100644)
d("sgo/rt")
for name in sorted(os.listdir(f"{build}/pkg")):
    if name.endswith(".sgo"):
        f("sgo/preload/" + name, f"{build}/pkg/{name}", 0o100644)
t("etc/os-release", 'NAME="RhOS"\nID=rhos\nVERSION_ID=2.6.0\nPRETTY_NAME="RhOS 2.6.0 (Rholow OS)"\n')

buf = io.BytesIO()
def put(ino, name, mode, data, rdev):
    n = name.encode() + b"\0"
    head = "070701" + "".join("%08x" % v for v in (ino, mode, 0, 0, 2 if mode & 0o040000 else 1, 0, len(data), 0, 0, rdev[0], rdev[1], len(n), 0))
    buf.write(head.encode() + n)
    buf.write(b"\0" * (-buf.tell() % 4))
    buf.write(data)
    buf.write(b"\0" * (-buf.tell() % 4))
for i, (name, mode, data, rdev) in enumerate(entries):
    put(i + 1, name, mode, data, rdev)
put(0, "TRAILER!!!", 0, b"", (0, 0))
buf.write(b"\0" * (-buf.tell() % 512))
with open(out, "wb") as raw:
    with gzip.GzipFile(filename="", mode="wb", fileobj=raw, compresslevel=9, mtime=0) as z:
        z.write(buf.getvalue())
print(f"initramfs: {len(entries)} entradas, {buf.tell()} bytes -> {os.path.getsize(out)} bytes")
