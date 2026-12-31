#!/bin/sh
# Monta psp-disco.hpp a partir de psp-disco.c e psp-imagem.hpp a partir de psp-imagem.c. Só para quem mudar o programa: o .hpp vai no git.
# Precisa do pacote gcc-mipsel-linux-gnu.
set -e
cd "$(dirname "$0")"
t=$(mktemp -d)
C="mipsel-linux-gnu-gcc -mno-abicalls -fno-pic -G0 -ffreestanding -nostdlib -mno-shared -fno-builtin -fno-toplevel-reorder -Wall -Wl,--build-id=none -Wl,-z,max-page-size=16 -Os -march=mips2 -mfp32 -msoft-float -mno-check-zero-division -Wl,-einicio"
python3 - > "$t/nids.h" <<'P'
import hashlib, struct
for n in ('sceGeSetCallback', 'sceGeListEnQueue', 'sceGeListSync', 'sceGeDrawSync', 'sceGeEdramGetAddr', 'sceKernelCreateSema', 'sceKernelSignalSema', 'sceKernelWaitSema',
          'sceDisplaySetMode', 'sceDisplaySetFrameBuf', 'sceDisplayWaitVblankStart', 'sceKernelLoadModule', 'sceKernelStartModule'):
    print(f'#define NID_{n} 0x{struct.unpack("<I", hashlib.sha1(n.encode()).digest()[:4])[0]:08X}')
P
cat > "$t/psp.ld" <<'L'
PHDRS { p PT_LOAD FLAGS(7); }
SECTIONS {
  . = BASE;
  .text : { *(.text*) *(.stubs) } :p
  .rodata.sceModuleInfo : { *(.rodata.sceModuleInfo) } :p
  .rodata : { *(.rodata .rodata.str* .rodata.cst*) } :p
  .data : { *(.data*) *(.bss*) } :p
  /DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.pdr) *(.gnu.attributes) *(.comment) *(.mdebug*) *(.note*) }
}
L
$C -include $t/nids.h -Wl,-T$t/psp.ld -Wl,--defsym=BASE=0x08804000 -o $t/jogo.elf psp-disco.c
$C -DMODULO -Wl,-T$t/psp.ld -Wl,--defsym=BASE=0x08980000 -o $t/modulo.elf psp-disco.c
$C -include $t/nids.h -Wl,-T$t/psp.ld -Wl,--defsym=BASE=0x08804000 -o $t/imagem.elf psp-imagem.c
$C -DPARA -include $t/nids.h -Wl,-T$t/psp.ld -Wl,--defsym=BASE=0x08804000 -o $t/para.elf psp-imagem.c
python3 - "$t" <<'P'
import struct, subprocess, sys
t = sys.argv[1]
def grava(f, de, lista):
    f.write(f'// Montado por psp-disco.sh de {de}: não edite à mão.\n#pragma once\n#include <cstdint>\n')
    for nome, arq in lista:
        subprocess.run(['mipsel-linux-gnu-strip', '-s', f'{t}/{arq}.elf'], check=True)
        d = open(f'{t}/{arq}.elf', 'rb').read()
        d += bytes(-len(d) % 4)
        w = struct.unpack(f'<{len(d) // 4}I', d)
        f.write(f'\ninline constexpr uint32_t {nome}[{len(w)}] = {{\n')
        for k in range(0, len(w), 12): f.write('    ' + ', '.join(f'0x{x:X}' for x in w[k:k + 12]) + ',\n')
        f.write('};\n')
for de, lista in (('psp-disco', (('kPspDisco', 'jogo'), ('kPspModulo', 'modulo'))), ('psp-imagem', (('kPspImagem', 'imagem'), ('kPspPara', 'para')))):
    with open(de + '.hpp', 'w') as f: grava(f, de + '.c', lista)
P
cp $t/*.elf "${1:-$t}" 2>/dev/null || true
rm -rf "$t"
