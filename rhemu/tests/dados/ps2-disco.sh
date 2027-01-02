#!/bin/sh
# Monta ps2-disco.hpp a partir de ps2-disco.c (EE) e ps2-som.c (IOP), ps2-video.hpp a partir de ps2-video.c e ipu-video.hpp,
# ps2-camadas.hpp a partir de ps2-camadas.c, ps2-jogo.hpp a partir de ps2-jogo.c e ps2-carga.hpp a partir de ps2-carga.c (EE) e ps2-sio2.c (IOP).
# E ps2-partida.hpp a partir de ps2-partida.c (EE) e ps2-servidor.s (IOP).
# E ps2-kernel.hpp a partir de ps2-kernel.c (EE), uma variante por programa.
# E ps2-remendo.hpp a partir de ps2-remendo.c (EE), idem.
# Só para quem mudar um deles: os .hpp vão no git.
# Precisa do pacote gcc-mipsel-linux-gnu.
set -e
cd "$(dirname "$0")"
t=$(mktemp -d)
C="mipsel-linux-gnu-gcc -mno-abicalls -fno-pic -G0 -ffreestanding -nostdlib -mno-shared -fno-builtin -fno-toplevel-reorder -Wall -Wl,--build-id=none -Wl,-z,max-page-size=4096"
$C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/ee.elf ps2-disco.c
sed -e 's/inline constexpr uint32_t/static const u32 __attribute__((aligned(64)))/' -e '/^#/d' ipu-video.hpp > $t/videos.h
$C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -fno-strict-aliasing -Wl,-Ttext=0x100000 -Wl,-e_start -Wl,--gc-sections -fdata-sections -DVIDEOS="\"$t/videos.h\"" -o $t/video.elf ps2-video.c
$C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/camadas.elf ps2-camadas.c
$C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/carga.elf ps2-carga.c
$C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -fno-strict-aliasing -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/jogo.elf ps2-jogo.c
$C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/partida.elf ps2-partida.c
for v in 0 1 2 3 4 5 6 7; do
  $C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wno-unused -DVARIANTE=$v -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/kernel$v.elf ps2-kernel.c
done
for v in 0 1 2 3 4 5 6 7 8; do
  $C -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wno-unused -DVARIANTE=$v -Wl,-Ttext=0x100000 -Wl,-e_start -o $t/remendo$v.elf ps2-remendo.c
done
$C -march=r3000 -mfp32 -msoft-float -Wl,-Ttext=0 -Wl,-e_start -Wl,-N -o $t/servidor.elf ps2-servidor.s
$C -Os -march=r3000 -mfp32 -msoft-float -Wl,-Ttext=0 -Wl,-e_start -o $t/iop.elf ps2-som.c
$C -Os -march=r3000 -mfp32 -msoft-float -Wl,-Ttext=0 -Wl,-e_start -o $t/sio2.elf ps2-sio2.c
python3 - "$t" <<'P'
import struct, sys
t = sys.argv[1]
def elf(nome, irx):
    d = open(nome, 'rb').read()
    ph, n = struct.unpack_from('<I', d, 28)[0], struct.unpack_from('<H', d, 44)[0]
    segs = [struct.unpack_from('<8I', d, ph + 32 * k) for k in range(n)]
    segs = [s for s in segs if s[0] == 1 and s[5] and (s[6] & 1 or s[6] & 2)]   # programa e dados; nada de notas
    r, corpo, o = [], b'', 52 + 32 * len(segs)
    for s in segs:
        r.append(struct.pack('<8I', 1, o + len(corpo), s[2], s[3], s[4], s[5], 7, 16))
        corpo += d[s[1]:s[1] + s[4]]
    ent = struct.unpack_from('<I', d, 24)[0]
    cab = b'\x7fELF\x01\x01\x01' + bytes(9) + struct.pack('<HHIIIIIHHHHHH', 0xFF80 if irx else 2, 8, 1, ent, 52, 0, 0x20924001, 52, 32, len(segs), 40, 0, 0)
    s = cab + b''.join(r) + corpo
    return s + bytes(-len(s) % 4)
for saida, de, lista in (('ps2-disco.hpp', 'ps2-disco.c (EE) e ps2-som.c (IOP)', (('kPs2Disco', 'ee', False), ('kPs2Som', 'iop', True))), ('ps2-video.hpp', 'ps2-video.c e ipu-video.hpp', (('kPs2Video', 'video', False),)), ('ps2-camadas.hpp', 'ps2-camadas.c', (('kPs2Camadas', 'camadas', False),)), ('ps2-carga.hpp', 'ps2-carga.c (EE) e ps2-sio2.c (IOP)', (('kPs2Carga', 'carga', False), ('kPs2Sio2', 'sio2', True))),
                          ('ps2-jogo.hpp', 'ps2-jogo.c', (('kPs2Jogo', 'jogo', False),)),
                          ('ps2-partida.hpp', 'ps2-partida.c (EE) e ps2-servidor.s (IOP)', (('kPs2Partida', 'partida', False), ('kPs2Servidor', 'servidor', True))),
                          ('ps2-kernel.hpp', 'ps2-kernel.c', tuple((f'kPs2Kernel{v}', f'kernel{v}', False) for v in range(8))),
                          ('ps2-remendo.hpp', 'ps2-remendo.c', tuple((f'kPs2Remendo{v}', f'remendo{v}', False) for v in range(9)))):
    with open(saida, 'w') as f:
        f.write(f'// Montado por ps2-disco.sh de {de}: não edite à mão.\n#pragma once\n#include <cstdint>\n')
        for nome, arq, irx in lista:
            d = elf(f'{t}/{arq}.elf', irx)
            w = struct.unpack(f'<{len(d) // 4}I', d)
            f.write(f'\ninline constexpr uint32_t {nome}[{len(w)}] = {{\n')
            for k in range(0, len(w), 12): f.write('    ' + ', '.join(f'0x{x:X}' for x in w[k:k + 12]) + ',\n')
            f.write('};\n')
P
cp $t/ee.elf $t/iop.elf "${1:-$t}" 2>/dev/null || true
rm -rf "$t"
