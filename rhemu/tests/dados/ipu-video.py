#!/usr/bin/env python3
# Faz os vídeos livres do teste da IPU (D-118): um desenho nosso, por fórmula, codificado em MPEG-1 e MPEG-2 pelo ffmpeg da
# nuvem, e grava ipu-video.hpp. O teste refaz o desenho pela mesma fórmula e compara. Só para quem mudar algo aqui.
# Com --conferir <teste_ipu>, compara também o nosso decodificador com o do ffmpeg, ponto a ponto.
import os, subprocess, sys, tempfile
L, A, N = 96, 64, 9
def quadro(f):
    y, cb, cr = bytearray(), bytearray(), bytearray()
    for j in range(A):
        for i in range(L):
            v = 40 + i + ((i * i + j * j * 2 + f * 60) >> 7 & 31) + (j >> 1)
            dx, dy = i - 20 - 5 * f, j - 30 - (f if j & 1 else -f)      # um disco que anda, com os campos em sentidos opostos
            if dx * dx + dy * dy < 144: v = 225 - (dx * dx + dy * dy >> 1)
            y.append(min(v, 235))
    for j in range(A // 2):
        for i in range(L // 2):
            cb.append(64 + i * 2 + f * 2), cr.append(200 - j * 3 - (i >> 1))
    return bytes(y + cb + cr)
C = [  # nome, opções
    ('Intra', '-c:v mpeg2video -g 1 -q:v 2 -flags +bitexact -intra_vlc 1 -alternate_scan 1 -non_linear_quant 1 -qmax 28 -dc 10'),
    ('Simples', '-c:v mpeg2video -g 9 -bf 2 -q:v 3 -flags +bitexact -sc_threshold 1000000000'),
    ('Campos', '-c:v mpeg2video -g 9 -bf 2 -q:v 3 -flags +ildct+ilme+bitexact -dc 9 -sc_threshold 1000000000'),
    ('Mpeg1', '-c:v mpeg1video -g 9 -bf 2 -q:v 3 -flags +bitexact -sc_threshold 1000000000'),
    ('Grosso', '-c:v mpeg2video -g 9 -bf 2 -q:v 20 -flags +ildct+ilme+bitexact -sc_threshold 1000000000 -intra_matrix ' + ','.join(str(8 + k // 2) for k in range(64)) + ' -inter_matrix ' + ','.join(str(16 + k // 8) for k in range(64))),
]
aqui = os.path.dirname(os.path.abspath(__file__))
with tempfile.TemporaryDirectory() as t:
    open(f'{t}/v.yuv', 'wb').write(b''.join(quadro(f) for f in range(N)))
    s = '// Montado por ipu-video.py (desenho nosso, codificado pelo ffmpeg): não edite à mão.\n#pragma once\n#include <cstdint>\n'
    for nome, op in C:
        subprocess.run(f'ffmpeg -v error -y -f rawvideo -pix_fmt yuv420p -s {L}x{A} -r 25 -i {t}/v.yuv {op} -threads 1 -f rawvideo {t}/{nome}.m2v', shell=True, check=True)
        d = open(f'{t}/{nome}.m2v', 'rb').read()
        if d[-4:] != b'\0\0\1\xb7': d += b'\0\0\1\xb7'   # fim da sequência
        d += bytes(16 + -len(d) % 16)
        print(nome, len(d))
        if len(sys.argv) > 2:
            subprocess.run(f'ffmpeg -v error -y -f mpegvideo -i {t}/{nome}.m2v -f rawvideo -pix_fmt yuv420p {t}/r.yuv', shell=True, check=True)
        w = [int.from_bytes(d[k:k + 4], 'little') for k in range(0, len(d), 4)]
        s += f'\ninline constexpr uint32_t kVideo{nome}[{len(w)}] = {{\n' + ''.join('    ' + ', '.join(f'0x{x:X}' for x in w[k:k + 12]) + ',\n' for k in range(0, len(w), 12)) + '};\n'
        if len(sys.argv) > 2:
            subprocess.run([sys.argv[2], '--gravar', nome, f'{t}/n.yuv'], check=True, stdout=subprocess.DEVNULL)
            a, b = open(f'{t}/r.yuv', 'rb').read(), open(f'{t}/n.yuv', 'rb').read()
            dif = [abs(x - y) for x, y in zip(a, b)]
            print(f'  ffmpeg {len(a)} bytes, nosso {len(b)}; maior diferença {max(dif)}, pontos diferentes {sum(x > 0 for x in dif)}, acima de 1: {sum(x > 1 for x in dif)}')
    open(f'{aqui}/ipu-video.hpp', 'w').write(s)
