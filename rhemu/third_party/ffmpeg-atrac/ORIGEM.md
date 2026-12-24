# Decodificadores ATRAC3 e ATRAC3+ do FFmpeg

- Origem: https://github.com/FFmpeg/FFmpeg, versão n4.4.5, commit `9bcede27c26b2f7cd469ab6b5c8b9694c30cfca3`.
- Licença: **LGPL 2.1 ou mais nova** (`COPYING.LGPLv2.1`; resumo do projeto em `LICENSE.md`). Nada da parte GPL do FFmpeg
  entrou, nem opção `--enable-gpl` ou `--enable-nonfree`.
- `libavcodec/`: `atrac.c`, `atrac.h`, `atrac3.c`, `atrac3data.h`, `atrac3plus.c`, `atrac3plus.h`, `atrac3plus_data.h`,
  `atrac3plusdec.c` e `atrac3plusdsp.c`, **sem nenhuma mudança**.
- `cola/`: escrito para o RH-Emu, também sob a LGPL 2.1 ou mais nova. Faz o papel das partes do FFmpeg que esses arquivos
  chamam (leitor de bits, tabelas VLC, IMDCT, contas de vetor), para não trazer o FFmpeg inteiro, e a porta de entrada
  `atrac_porta.h`.
- Por que LGPL: não existe decodificador de ATRAC3+ com licença permissiva (docs/decisoes.md, D-121). A LGPL pede que quem
  recebe o programa receba este código e possa trocar esta parte: as duas coisas já estão neste repositório, com o build.
- Uso: `src/core/psp/midia.cpp`.
