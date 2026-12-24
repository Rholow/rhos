# edge264 (vídeo H.264)

- Origem: https://github.com/tvlabs/edge264, commit `9a9c72eabdd942f5a58df7f5230c3e4b89f21644`.
- Licença: BSD de 3 cláusulas (`LICENSE_BSD.txt`).
- Arquivos: `edge264.h` e, de `src/`, o `edge264.c` e o que ele inclui, sem nenhuma mudança.
- Compilação: um arquivo só (`src/edge264.c`), com `-w -flax-vector-conversions` (o GCC pede). No Switch o newlib não declara
  `CLOCK_PROCESS_CPUTIME_ID`, que só mede tempo para o registro: o CMakeLists.txt troca por `CLOCK_MONOTONIC`.
  Também não tem `sysconf` (só usado com várias threads): `mp3_ponte.c` dá uma que responde 1.
- Uso: `sceMpeg` e `scePsmfPlayer` do PSP (`src/core/psp/video.cpp`), sempre com `n_threads = 1`.
