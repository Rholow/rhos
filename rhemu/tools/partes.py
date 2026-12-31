#!/usr/bin/env python3
"""Separa as instruções ARM64 por quadro de um programa por parte do emulador (Prompt 6, D-415).

  tools/partes.py --arm64 build-arm64/rhemu-headless --lib build-arm64/librhemu-core.a --plugin partes.so \
      --qemu qemu-aarch64 --nucleo n64 --jogo x.n64 --quadros 60 [--opcao a=b] [--funcoes 30]

Roda o headless no qemu com o plugin tools/partes-qemu.c (0 quadros e N quadros), tira a diferença e soma por arquivo
do código (pelo nm da biblioteca). O que não tem símbolo é o código que o tradutor gerou, separado pela arena: o
núcleo imprime "arena <nome> <início> <fim>" no stderr quando RHEMU_ARENAS=1 (só no Linux).
"""
# Prompt PS2 (D-441): com --nucleo ps2, também por peça do console, pelo nome da função.
PECAS_PS2 = [
    ('IPU', r'ps2::Ipu::|alimentar_ipu'),
    ('SPU2', r'ps2::Spu2::|código gerado: spu'),
    ('GS (desenho)', r'\(anonymous namespace\)::(Rapido|Pintor|Software|PorLote|Texturas|LinhaGs)|ps2::NaFila::|ps2::LinhaGs::|endereco_gs|bits_gs|preparar_gs'),
    ('GS (tela)', r'ps2::Gs::tela|Gs::vsync|linha_tela'),
    ('GS (GIF, estado e imagens)', r'ps2::Gs::|ps2::faixa_gs|ps2::escrever_imagem|ps2::\(anonymous namespace\)::(esc_px|ler_px|linha_imagem)'),
    ('VIF', r'desempacotar|::unpack|Ps2::vif|escrever_micro|continuar_vif|Ps2::simples|Ps2::mandar'),
    ('DMA', r'Ps2::(rodar_canal|mover|buscar_tag|ligar_dma|esc_canal|ler_canal|fim_canal|gif3|kick)'),
    ('VU1', r'código gerado: VU1|Ps2::rodar_vu|Ps2::preparar_vu'),
    ('VU0', r'código gerado: VU0|vu0_macro|iniciar_vu0'),
    ('ajudas da VU', r'ps2::vu::'),
    ('IOP', r'ps2::Iop::|código gerado: r3000|ps2::iop'),
    ('EE (código traduzido)', r'código gerado: EE'),
    ('EE (ajudas)', r'(^|[ :])ee::|mips::ee'),
    ('EE (chips, relógios e kernel)', r'ps2::Ps2::'),
    ('tradução', r'jit::(gerar_arm64|otimizar|info|imediato|validar|\(anonymous namespace\)::Gerador|traduzir)|Emissor'),
    ('executor', r'jit::'),
    ('headless e bibliotecas', r'.'),
]
import argparse, collections, concurrent.futures, os, re, shutil, subprocess, sys, tempfile

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--arm64', required=True)
    a.add_argument('--lib', required=True)
    a.add_argument('--plugin', required=True)
    a.add_argument('--qemu', default='qemu-aarch64')
    a.add_argument('--nucleo', required=True)
    a.add_argument('--jogo', required=True)
    a.add_argument('--quadros', type=int, default=60)
    a.add_argument('--opcao', action='append', default=[])
    a.add_argument('--funcoes', type=int, default=0)
    a.add_argument('--bios')
    a = a.parse_args()

    arquivo = {}
    for l in subprocess.run(['aarch64-linux-gnu-nm', '-A', a.lib], capture_output=True, text=True).stdout.splitlines():
        m = re.match(r'.*?:([^:]+)\.o:[0-9a-f]+ [tTwWuVv] (\S+)$', l)
        if m:
            arquivo.setdefault(m[2], m[1])

    def rodar(q):
        d = tempfile.mkdtemp()
        log = os.path.join(d, 'log')
        os.makedirs(os.path.join(d, 'raiz', 'bios'))
        if a.bios:
            shutil.copy(a.bios, os.path.join(d, 'raiz', 'bios'))
        r = subprocess.run([a.qemu, '-L', '/usr/aarch64-linux-gnu', '-plugin', a.plugin, '-d', 'plugin', '-D', log, a.arm64,
                            '--nucleo', a.nucleo, '--jogo', a.jogo, '--quadros', str(q), '--sem-bmp', '--raiz',
                            os.path.join(d, 'raiz'), '--saida', os.path.join(d, 's')]
                           + [x for o in a.opcao for x in ('--opcao', o)],
                           capture_output=True, text=True, errors='replace', env=dict(os.environ, RHEMU_ARENAS='1'))
        arenas = [(m[1], int(m[2], 16), int(m[3], 16))
                  for m in re.finditer(r'^arena (\S+) ([0-9a-fx]+) ([0-9a-fx]+)$', r.stderr, re.M)]
        f, s, t = collections.Counter(), collections.Counter(), 0
        for l in open(log):
            p = l.split()
            if p[0] == 'f':
                f[p[2]] += int(p[1])
            elif p[0] == 's':
                x = int(p[2], 16)
                nome = next((n for n, i, e in arenas if i - 0xfffff <= x < e), None)
                s['código gerado: ' + nome if nome else 'bibliotecas (memcpy, memset)' if arenas else 'sem símbolo %x' % (x >> 24)] += int(p[1])
            elif p[0] == 'total':
                t = int(p[1])
        shutil.rmtree(d)
        return f, s, t

    with concurrent.futures.ThreadPoolExecutor(2) as e:
        (f0, s0, t0), (f1, s1, t1) = e.map(rodar, (0, a.quadros))
    if not t1:
        sys.exit('o qemu não contou nada')
    partes = collections.Counter()
    for n, v in f1.items():
        partes[arquivo.get(n, 'outros (libc, headless)')] += v - f0[n]
    for n, v in s1.items():
        partes[n] += v - s0[n]
    print('total por quadro: %d (%.2f ms a 1785 MHz)' % ((t1 - t0) // a.quadros, (t1 - t0) / a.quadros / 1.9e6))
    for n, v in partes.most_common(25):
        if v > (t1 - t0) * 0.002:
            print('%12d  %6.2f ms  %5.1f%%  %s' % (v // a.quadros, v / a.quadros / 1.9e6, 100 * v / (t1 - t0), n))
    if a.nucleo == 'ps2':
        tudo = [(n, v - f0[n]) for n, v in f1.items()] + [(n, v - s0[n]) for n, v in s1.items()]
        nomes = subprocess.run(['c++filt'], input='\n'.join(n for n, _ in tudo), capture_output=True, text=True).stdout.splitlines()
        pecas = collections.Counter()
        for (_, v), nome in zip(tudo, nomes):
            pecas[next(p for p, r in PECAS_PS2 if re.search(r, nome))] += v
        print('-- peças do console')
        for n, v in pecas.most_common():
            print('%12d  %6.2f ms  %5.1f%%  %s' % (v // a.quadros, v / a.quadros / 1.9e6, 100 * v / (t1 - t0), n))
        # D-443: no Switch, a VU1, o VIF1 e o GS ficam no núcleo 1; o resto, no 0. Medir com vu_thread=0 e video_thread=0.
        um = sum(pecas[n] for n in ('VU1', 'VIF', 'GS (desenho)', 'GS (GIF, estado e imagens)'))
        print('-- em dois núcleos: %.2f ms no 0 (EE, IOP, som, tela), %.2f ms no 1 (VIF, VU1, GS)' % ((t1 - t0 - um) / a.quadros / 1.9e6, um / a.quadros / 1.9e6))
    if a.funcoes:
        print('-- funções')
        g = collections.Counter({n: v - f0[n] for n, v in f1.items()}).most_common(a.funcoes)
        d = subprocess.run(['c++filt'], input='\n'.join(n for n, _ in g), capture_output=True, text=True).stdout.splitlines()
        for (n, v), nome in zip(g, d):
            print('%12d  %5.1f%%  %s' % (v // a.quadros, 100 * v / (t1 - t0), nome[:110]))

main()
