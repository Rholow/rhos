# libchdr (leitor de `.chd`), com miniz, LZMA e zstd

- Origem: https://github.com/rtissera/libchdr, commit `72db197125ab29f1ef3bec4066884ec0e10851c8`.
- Licença: BSD de 3 cláusulas (`LICENSE.txt`).
- Arquivos: `src/*.c` e `src/*.h` (menos `libchdr_flac_microflac.cpp`), `include/libchdr/*.h` e, da pasta `deps/` do
  mesmo repositório, sem nenhuma mudança:
  - `include/dr_libs/dr_flac.h` (https://github.com/mackron/dr_libs): domínio público ou MIT-0;
  - `deps/lzma-26.02/` = `LzmaDec.c` e `.h` do LZMA SDK 26.02 (Igor Pavlov): domínio público (`LICENSE` da pasta);
  - `deps/miniz-3.1.2/` = miniz 3.1.2 (https://github.com/richgel999/miniz): MIT (texto dentro do `miniz.c`);
  - `deps/zstd-1.6.0/` = só o descompressor do zstd 1.6.0 (https://github.com/facebook/zstd): BSD de 3 cláusulas, escolhida entre as
    duas que ele oferece (`LICENSE` da pasta, da página do zstd).
- Uso: `src/core/leitor/imagem.cpp`. O `.cso` usa o descompressor do miniz.
