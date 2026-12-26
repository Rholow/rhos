# FAAD2: som AAC (a parte AAC-LC)

- Origem: https://github.com/knik0/faad2, versão 2.11.4, commit `a335040022e14ff9b6c54bbd459590d4c7edffe8`, pasta `libfaad/` e
  `include/neaacdec.h`.
- Uma mudança só: em `syntax.c`, `section_data`, o laço dos grupos ganhou o limite de 8 (o tamanho de `num_sec`), que o
  `num_window_groups` já respeita; sem ele o GCC avisa com LTO (D-395).
- Arquivos: só os que o AAC-LC usa. Ficaram de fora o SBR, o PS, o DRM, o SSR e a recuperação de erros
  (`sbr_*`, `ps_*`, `drm_dec`, `ssr*`, `hcr`, `rvlc`), que os jogos do PSP não usam.
- Licença: GPL 2 ou mais nova (`COPYING`). Compatível com a GPL 3 do RH-Emu. A licença pede este aviso:
  "Code from FAAD2 is copyright (c) Nero AG, www.nero.com".
- Montado com `LC_ONLY_DECODER` e `DISABLE_SBR`; a ponte é `src/core/psp/aac_ponte.c`.
- Uso: som AAC do PSP (sceAudiocodec, sceAac e sceMp4). Decisão: D-390.
