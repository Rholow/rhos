#!/bin/bash
# Host (x86-64) tests of the C package manager, cross-checked against the DevBase 0.7.0 Python validator.
set -u
S=/mnt/c/SGO_Work/sgo-os; B=~/sgo-os-build/host; DEV=~/SGO_DevBase_0.7.0
mkdir -p $B && cd $B && rm -rf t && mkdir t
gcc -O2 -Wall -Wextra -o sgo-pkg $S/src/pkgtool.c $S/src/sgo_pkg.c || exit 1
PASS=0; FAILN=0
ok() { PASS=$((PASS+1)); }
bad() { FAILN=$((FAILN+1)); echo "FALHOU: $1"; }
expect_ok() { ./sgo-pkg validate "$1" >/dev/null && ok || bad "deveria aceitar $1"; }
expect_bad() { ./sgo-pkg validate "$1" >/dev/null && bad "deveria recusar $1 ($2)" || ok; }
pyv() { (cd $DEV && python3 -c "import sys;from sgo.packages import validate
try: validate(sys.argv[1]);print('OK')
except Exception as e: print('BAD',e)" "$1"); }

ELF=$DEV/dist/native/sgo-native-probe-aarch64.elf
# 1. existing DevBase package must validate in C
expect_ok $DEV/dist/native/org.sgo.nativeprobe-0.2.0.sgo
# 2. our builder output must validate in both implementations
python3 $S/tools/mksgo.py t/a.sgo org.sgo.teste 1.2.3 "Teste é ação" $ELF input.controller,input.touch >/dev/null
expect_ok t/a.sgo
[ "$(pyv $B/t/a.sgo)" = OK ] && ok || bad "validador Python recusou pacote do mksgo"
# 3. SHA-256 matches sha256sum
[ "$(./sgo-pkg validate t/a.sgo | sed 's/.*sha256=//')" = "$(sha256sum t/a.sgo | cut -d' ' -f1)" ] && ok || bad "sha256 do pacote"
# 4. mutations must be refused by both
python3 - "$B/t" "$ELF" <<'EOF'
import sys, json, zipfile, hashlib
d, elf = sys.argv[1], open(sys.argv[2], "rb").read()
def build(name, mut=None, members=None, method=zipfile.ZIP_STORED, raw=None, dupkey=False, mode=0o100644):
    m = {"schema": 1, "id": "org.sgo.teste", "version": "1.0.0", "name": "T", "arch": "aarch64", "runtime": "native-linux-aarch64",
         "abi": "linux-gnu-aarch64-experimental-v1", "entrypoint": "payload/bin/t", "dependencies": [], "permissions": [],
         "files": {"payload/bin/t": hashlib.sha256(elf).hexdigest()}}
    files = {"payload/bin/t": elf}
    if members: files.update(members)
    if mut: mut(m, files)
    text = raw(m) if raw else json.dumps(m)
    if dupkey: text = text[:-1] + ', "id": "org.sgo.outro"}'
    with zipfile.ZipFile(f"{d}/{name}.sgo", "w", method) as z:
        i = zipfile.ZipInfo("manifest.json"); i.external_attr = 0o100644 << 16; z.writestr(i, text, method)
        for k, v in files.items():
            i = zipfile.ZipInfo(k); i.external_attr = mode << 16; z.writestr(i, v, method)
build("m_base")
build("m_hash", lambda m, f: f.__setitem__("payload/bin/t", elf[:-1] + b"X"))
build("m_extra", members={"payload/extra": b"x"})
build("m_missing", lambda m, f: m["files"].__setitem__("payload/x", "0" * 64))
build("m_traversal", lambda m, f: (m["files"].__setitem__("payload/../x", "0" * 64), f.__setitem__("payload/../x", b"")))
build("m_schema", lambda m, f: m.__setitem__("schema", 2))
build("m_schema_bool", raw=lambda m: json.dumps(m).replace('"schema": 1', '"schema": true'))
build("m_id", lambda m, f: m.__setitem__("id", "Org.SGO.x"))
build("m_id2", lambda m, f: m.__setitem__("id", "sgo.x"))
build("m_version", lambda m, f: m.__setitem__("version", "1.02.0"))
build("m_arch", lambda m, f: m.__setitem__("arch", "x86_64"))
build("m_runtime", lambda m, f: m.__setitem__("runtime", "android-apk"))
build("m_dep", lambda m, f: m.__setitem__("dependencies", ["x"]))
build("m_perm", lambda m, f: m.__setitem__("permissions", ["root"]))
build("m_permdup", lambda m, f: m.__setitem__("permissions", ["audio.output", "audio.output"]))
build("m_field", lambda m, f: m.__setitem__("hooks", "rm -rf"))
build("m_nofield", lambda m, f: m.pop("abi"))
build("m_entry", lambda m, f: m.__setitem__("entrypoint", "payload/bin/nao"))
build("m_notelf", lambda m, f: (f.__setitem__("payload/bin/t", b"#!/bin/sh\n" * 10), m["files"].__setitem__("payload/bin/t", hashlib.sha256(b"#!/bin/sh\n" * 10).hexdigest())))
x86 = bytearray(elf); x86[18] = 62
build("m_x86", lambda m, f: (f.__setitem__("payload/bin/t", bytes(x86)), m["files"].__setitem__("payload/bin/t", hashlib.sha256(bytes(x86)).hexdigest())))
build("m_deflate", method=zipfile.ZIP_DEFLATED)
build("m_dupkey", dupkey=True)
build("m_symlink", mode=0o120777)
build("m_reserved", lambda m, f: (m["files"].__setitem__("payload/NUL.txt", hashlib.sha256(b"").hexdigest()), f.__setitem__("payload/NUL.txt", b"")))
build("m_case", lambda m, f: (m["files"].__setitem__("payload/BIN/T", hashlib.sha256(b"").hexdigest()), f.__setitem__("payload/BIN/T", b"")))
build("m_name", lambda m, f: m.__setitem__("name", "a\u0007b"))
open(f"{d}/m_trunc.sgo", "wb").write(open(f"{d}/m_base.sgo", "rb").read()[:-30])
open(f"{d}/m_garbage.sgo", "wb").write(b"PK" + b"\0" * 400)
EOF
expect_ok t/m_base.sgo
for f in t/m_*.sgo; do
  [ $f = t/m_base.sgo ] && continue
  expect_bad $f mutacao
  case "$(pyv $B/$f)" in BAD*) ok;; *) bad "Python aceitou $f (divergência entre validadores)";; esac
done
cp t/a.sgo t/a.zip; expect_bad t/a.zip extensao
# 5. install / list / update / remove
export SGO_ROOT=$B/t/root
./sgo-pkg install t/a.sgo | grep -q "INSTALADO org.sgo.teste 1.2.3" && ok || bad install
[ -x $SGO_ROOT/apps/org.sgo.teste/1.2.3/payload/bin/teste ] && ok || bad "entrypoint executável"
cmp -s $SGO_ROOT/apps/org.sgo.teste/1.2.3/payload/bin/teste $ELF && ok || bad "conteúdo instalado"
./sgo-pkg list | grep -q "org.sgo.teste	1.2.3	Teste é ação" && ok || bad list
python3 $S/tools/mksgo.py t/b.sgo org.sgo.teste 1.3.0 "Teste novo" $ELF >/dev/null
./sgo-pkg install t/b.sgo >/dev/null; ./sgo-pkg list | grep -q "1.3.0	Teste novo" && ok || bad update
[ "$(cat $SGO_ROOT/apps/org.sgo.teste/previous)" = 1.2.3 ] && [ -d $SGO_ROOT/apps/org.sgo.teste/1.2.3 ] && ok || bad "versão anterior preservada"
./sgo-pkg install t/m_hash.sgo >/dev/null; ./sgo-pkg list | grep -q "1.3.0" && ok || bad "pacote inválido alterou instalação"
[ ! -e $SGO_ROOT/apps/org.sgo.teste/.stage ] && ok || bad "staging residual"
./sgo-pkg remove org.sgo.teste >/dev/null; [ -z "$(./sgo-pkg list)" ] && ok || bad remove
./sgo-pkg remove ../../x >/dev/null && bad "remove com traversal" || ok
echo "TESTES PKG: $PASS ok, $FAILN falhas"
[ $FAILN = 0 ]
