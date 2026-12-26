# bsnes: DSP-1, DSP-2, DSP-4 e ST-0010 dos cartuchos de SNES

- Página original: https://github.com/bsnes-emu/bsnes
- Commit copiado: `11fa5e7608b6cc887d900541feef38a5947a8c6f`.
- Licença: GPL 3.0 ou mais nova, `LICENSE.txt` copiado sem mudança. O código dos chips é de Overload, The Dumper, Neviksti,
  Andreas Naive (DSP-1), Dreamer Nom, John Weidman, Kris Bleakley, Nach, z80 gaiden (DSP-4), Matthew Kendora e Feather
  (ST-0010), com o ajuste do byuu.
- Copiado: só `bsnes/sfc/coprocessor/{dsp1,dsp2,dsp4,st0010}`, que imitam o comportamento dos chips **sem o firmware** deles.
- Mudanças do RH-Emu:
  - os `.cpp`/`.c` viraram `.inc` e entram num arquivo só (`src/core/snes/bsnes_ponte.cpp`), sem a biblioteca `nall`;
  - o estado salvo do bsnes saiu (o RH-Emu guarda as estruturas inteiras);
  - **a ROM de dados do DSP-1B, que o bsnes traz lida do chip, saiu** (`dsp1emu.inc`, `DataRom`): as partes que os comandos
    usam são calculadas por fórmula e deram os mesmos números. O comando 0x1F (despejar a ROM do chip), que nenhum jogo
    precisa para rodar, devolve a tabela calculada.
- Usado por: `src/core/snes/`, D-393.
