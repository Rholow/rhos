#!/usr/bin/env python3
"""Monta config/otimizacoes-jogos.txt, a lista de otimizações por jogo (Prompt O, D-485), com os dados do PPSSPP e do PCSX2.

  tools/gerar-otimizacoes-jogos.py <compat.ini do PPSSPP> <commit> <GameIndex.yaml do PCSX2> <commit>

Os dois arquivos são da página original de cada projeto no GitHub (ver docs/origem.md). As seções "nossas", escritas à mão, ficam
acima da linha "; ==== gerado" e este programa não mexe nelas."""
import os
import re
import sys

MARCA = '; ==== gerado por tools/gerar-otimizacoes-jogos.py: não edite daqui para baixo\n'

# compat.ini: seção -> o que ela quer dizer aqui.
PPSSPP = [
    ('psp pular_leituras=0', ['ForceEnableGPUReadback', 'BlockTransferReadbackSmall', 'ColorPickingDrawSyncReadback', 'ReadbackShadow'],
     'o jogo usa o que lê de volta da placa'),
    ('psp pular_efeitos=0', ['RequireBufferedRendering'], 'sem os efeitos de buffer, a imagem do jogo some ou sai errada'),
    ('psp cpu_console=normal', ['RequireDefaultCPUClock'], 'o jogo quebra com a CPU em outra velocidade'),
    ('psp disco_rapido=0', ['ForceUMDDelay', 'ForceUMDReadSpeed'], 'o jogo conta com a demora do disco'),
]
PCSX2 = [
    ('ps2 cpu_console=normal', lambda b: b.get('eeCycleRate', 0) > 0 or 'EETimingHack' in b, 'eeCycleRate acima de 0 ou EETimingHack: o jogo precisa da CPU inteira'),
    ('ps2 equilibrado rapido cpu_console=leve', lambda b: b.get('eeCycleRate', 0) < 0, 'eeCycleRate abaixo de 0: o jogo anda bem com a CPU mais leve'),
    ('ps2 pular_efeitos=0', lambda b: {'textureInsideRT', 'gpuTargetCLUT', 'cpuFramebufferConversion'} & b.keys(),
     'textureInsideRT, gpuTargetCLUT ou cpuFramebufferConversion: o jogo usa como textura o que acabou de pintar'),
    ('ps2 pular_leituras=0', lambda b: {'readTCOnClose', 'cpuFramebufferConversion'} & b.keys(), 'readTCOnClose ou cpuFramebufferConversion: o jogo usa o que lê de volta'),
]


def ler_compat(arq):
    s, atual = {}, None
    for l in open(arq, encoding='utf-8', errors='replace'):
        l = l.split('#')[0].strip()
        if m := re.fullmatch(r'\[(\w+)\]', l):
            atual = s.setdefault(m[1], set())
        elif atual is not None and (m := re.fullmatch(r'([A-Z0-9]{9})\s*=\s*(true|\d*[1-9][\d.]*)', l)):
            atual.add(m[1])
    return s


def ler_gameindex(arq):
    jogos, b, parte = {}, None, None
    for l in open(arq, encoding='utf-8', errors='replace'):
        if m := re.match(r'^"?([A-Z]{4}-\d{5})"?:', l):
            b, parte = jogos.setdefault(m[1].replace('-', ''), {}), None
        elif b is None:
            continue
        elif m := re.match(r'^  (\w+):', l):
            parte = m[1]
        elif parte in ('gameFixes', 'speedHacks', 'gsHWFixes') and (m := re.match(r'^    (?:- )?(\w+)(?::\s*(-?\d+))?', l)):
            v = int(m[2]) if m[2] else 1
            if v or m[1] == 'eeCycleRate':   # textureInsideRT: 0 desliga
                b[m[1]] = v
    return jogos


def secao(titulo, por_que, codigos):
    v = sorted(codigos)
    return f'\n; {por_que}\n[{titulo}]\n' + ''.join(' '.join(v[k:k + 12]) + '\n' for k in range(0, len(v), 12))


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    compat, cp, gi, cg = sys.argv[1:]
    s, jogos = ler_compat(compat), ler_gameindex(gi)
    saida = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'config', 'otimizacoes-jogos.txt')
    nosso = open(saida, encoding='utf-8').read().split(MARCA)[0]
    t = nosso + MARCA + f'\n; ---- PPSSPP, assets/compat.ini, commit {cp} (GPL 2.0 ou mais nova)\n'
    for titulo, secoes, por_que in PPSSPP:
        codigos = set().union(*(s.get(x, set()) for x in secoes))
        if codigos:
            t += secao(titulo, f'{", ".join(x for x in secoes if s.get(x))}: {por_que}', codigos)
    t += f'\n; ---- PCSX2, bin/resources/GameIndex.yaml, commit {cg} (GPL 3.0)\n'
    for titulo, serve, por_que in PCSX2:
        codigos = [k for k, b in jogos.items() if serve(b)]
        if codigos:
            t += secao(titulo, por_que, codigos)
    open(saida, 'w', encoding='utf-8').write(t)
    print(f'{saida}: {len(t)} bytes')


main()
