#!/bin/bash
# (root) Prova de compatibilidade: todo simbolo do vmlinux usado pelos modulos do vendor oficial tem o mesmo CRC no
# nosso build; e os modulos novos so usam simbolos com CRC conhecido e o mesmo vermagic do kernel oficial.
M=/home/usuario/sgo-mnt-vendor; O=/home/usuario/sgo-kernel-build-01/build-lineage
mkdir -p $M; mountpoint -q $M || mount -o loop,ro /home/usuario/sgo-lineage/img-gapps/vendor.img $M
python3 - "$M/lib/modules" "$O/Module.symvers" "$O/drivers/bluetooth/hci_vhci.ko" "$O/fs/binfmt_misc.ko" <<'EOF'
import sys, glob, subprocess
mods, symvers, *new = sys.argv[1:]
ours = {}
for l in open(symvers):
    p = l.split("\t")
    if len(p) >= 3 and p[2] == "vmlinux": ours[p[1]] = int(p[0], 16)
ok = bad = unk = 0; badl = []
exported_by_vendor = set()
for ko in glob.glob(mods + "/*.ko"):
    out = subprocess.run(["modprobe", "--dump-modversions", ko], capture_output=True, text=True).stdout
    for line in out.splitlines():
        c, s = line.split()
        if s not in ours: unk += 1; continue
        if int(c, 16) == ours[s]: ok += 1
        else: bad += 1; badl.append((ko.split("/")[-1], s, c, hex(ours[s])))
print(f"vendor: {len(glob.glob(mods + '/*.ko'))} modulos; CRC iguais={ok} diferentes={bad} (simbolos de outros modulos={unk})")
for b in badl[:20]: print("DIFERENTE", *b)
off = subprocess.run(["modinfo", "-F", "vermagic", glob.glob(mods + "/btusb.ko")[0]], capture_output=True, text=True).stdout.strip()
for ko in new:
    vm = subprocess.run(["modinfo", "-F", "vermagic", ko], capture_output=True, text=True).stdout.strip()
    out = subprocess.run(["modprobe", "--dump-modversions", ko], capture_output=True, text=True).stdout
    n = miss = 0
    for line in out.splitlines():
        c, s = line.split(); n += 1
        if s in ours and int(c, 16) != ours[s]: miss += 1
    print(f"{ko.split('/')[-1]}: vermagic {'IGUAL' if vm == off else 'DIFERENTE'} ({vm}); {n} simbolos versionados, {miss} divergentes")
sys.exit(1 if bad else 0)
EOF
echo "rc=$?"
