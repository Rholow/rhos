#!/bin/bash
set -e
D=~/sgo-box64; rm -rf $D; mkdir -p $D; cd $D
python3 -I -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" /mnt/c/SGO_Work/src_ext/ptitSeb__box64_7174c12d2b5f_fontes.zip $D/zip
cat zip/COLETA.json; echo
python3 -I -c "import json,sys; m=json.load(open(sys.argv[1])); print({k:m[k] for k in list(m)[:12]})" zip/upstream_metadata.json
mkdir src; tar -xzf zip/box64_7174c12d2b5f.tar.gz -C src --strip-components=1
grep -n "cmake_minimum_required\|option(BOX32\|option(SD\|option(TEGRAX1\|TEGRAX1\|option(ARM_DYNAREC" src/CMakeLists.txt | head -20
grep -n "BOX64_MAJOR\|BOX64_MINOR\|BOX64_REVISION" src/src/include/box64version.h 2>/dev/null | head
grep -rn "steam" src/docs/*.md | head -5
