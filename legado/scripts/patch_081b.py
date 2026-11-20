"""Finishes the 0.8.1 patch after the first attempt stopped half way (version strings were already bumped)."""
import io, subprocess
p = "/mnt/c/SGO_Work/scripts/patch_081.py"
s = io.open(p, encoding="utf-8").read()
a = s.index('for f in ("src/init.c"')
b = s.index('sub(R + "tools/make_release.sh", [\n (\'cp ')
s = s[:a] + s[b:]
bad = ''' ('grep -E "boot.scr|initramfs|bl33|SGO.ini"', 'grep -E "boot.scr|initramfs|bl33|SGO.ini|Image"'),\n'''
assert bad in s
s = s.replace(bad, "")
io.open("/mnt/c/SGO_Work/scripts/patch_081_rest.py", "w", encoding="utf-8", newline="\n").write(s)
subprocess.check_call(["python3", "/mnt/c/SGO_Work/scripts/patch_081_rest.py"])
r = "/mnt/c/SGO_Work/sgo-os/tests/run_all.sh"
t = io.open(r, encoding="utf-8").read()
t = t.replace('boot.scr|initramfs|bl33|SGO.ini"', 'boot.scr|initramfs|bl33|SGO.ini|Image"')
t = t.replace("bash $S/tests/test_pkg.sh 2>/dev/null | tail -1\n",
              "bash $S/tests/test_pkg.sh 2>/dev/null | tail -1\n"
              "gcc -O2 -I$S/src -o ~/sgo-os-build/host/test_touch $S/tests/test_touch.c $S/src/sgo_input.c $S/src/sgo_gfx.c ~/sgo-os-build/gen/font_data.c 2>/dev/null && ~/sgo-os-build/host/test_touch\n")
io.open(r, "w", encoding="utf-8", newline="\n").write(t)
print(t)
