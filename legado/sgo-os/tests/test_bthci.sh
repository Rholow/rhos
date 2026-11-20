#!/bin/bash
# sgo-bthci against a fake Broadcom controller on a pseudo-terminal: checks the bring-up sequence
# (reset, minidriver, every .hcd record, reset, 3 Mbaud, BD address, sleep mode off) and the H4 packet framing.
set -u
S=/mnt/c/SGO_Work/sgo-os; T=/tmp/rhos-bttest; rm -rf $T; mkdir -p $T/data/state
gcc -O1 -Wall -o $T/bthci $S/src/sgo_bthci.c || exit 2
python3 - $T <<'EOF'
import os, pty, sys, time, subprocess, struct, select
T = sys.argv[1]
# fake patch file: 6 records of the "Write RAM" vendor command (0xfc4c), last one "Launch RAM" (0xfc4e)
with open(f"{T}/fake.hcd", "wb") as f:
    for i in range(5): f.write(struct.pack("<HB", 0xfc4c, 8) + bytes(range(i, i + 8)))
    f.write(struct.pack("<HB", 0xfc4e, 4) + b"\xff\xff\xff\xff")
m, s = pty.openpty()
name = os.ttyname(s)
env = dict(os.environ, SGO_BT_TTY=name, SGO_BT_HCD=f"{T}/fake.hcd", SGO_BT_LOG=f"{T}/bt.log")
p = subprocess.Popen([f"{T}/bthci", f"{T}/data"], env=env)
seen = []; buf = b""; t0 = time.time()
while time.time() - t0 < 6 and len(seen) < 40:
    r, _, _ = select.select([m], [], [], 0.3)
    if not r: continue
    buf += os.read(m, 4096)
    while len(buf) >= 4 and buf[0] == 1 and len(buf) >= 4 + buf[3]:
        op = buf[1] | buf[2] << 8; plen = buf[3]; seen.append(op); buf = buf[4 + plen:]
        os.write(m, bytes([4, 0x0e, 4, 1, op & 0xff, op >> 8, 0]))      # Command Complete, status 0
    if buf and buf[0] != 1: buf = b""
p.terminate(); p.wait()
ops = " ".join("%04x" % o for o in seen[:16])
print("comandos recebidos:", ops)
exp = [0x0c03, 0xfc2e, 0xfc4c, 0xfc4c, 0xfc4c, 0xfc4c, 0xfc4c, 0xfc4e, 0x0c03, 0xfc18, 0xfc01, 0xfc27]
ok = seen[:len(exp)] == exp
log = open(f"{T}/bt.log").read()
print(log.strip())
checks = [("sequência HCI do fabricante (reset, minidriver, 6 blocos, reset, baud, endereço, sleep)", ok),
          ("firmware enviado (6 blocos)", "(6 blocos)" in log),
          ("endereço Bluetooth persistente criado", os.path.exists(f"{T}/data/state/bt_addr")),
          ("sem /dev/vhci: erro tratado, sem travar", "vhci" in log)]
P = sum(1 for _, c in checks if c)
for n, c in checks: print(("ok: " if c else "FALHOU: ") + n)
addr = open(f"{T}/data/state/bt_addr").read().strip() if os.path.exists(f"{T}/data/state/bt_addr") else ""
print("endereço:", addr, "(bit local administrado:", bool(addr) and int(addr[:2], 16) & 2 == 2, ")")
print(f"TESTE BTHCI: {P} ok, {len(checks) - P} falhas")
EOF
