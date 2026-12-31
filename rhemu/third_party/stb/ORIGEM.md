# stb (stb_truetype, stb_image e stb_image_write)

- Origem: https://github.com/nothings/stb (página do autor, Sean Barrett), commit
  `21866938dc8288aec83f31bb02e655a0d3847cd7`.
- Licença: **domínio público ou MIT**, à escolha (`LICENSE`, texto no fim de cada arquivo). Compatível com a GPL 3.0.
- Arquivos, sem nenhuma mudança: `stb_truetype.h` (v1.28), `stb_image.h` (v2.34) e `stb_image_write.h` (v1.19).
- Uso (Prompt V, D-455 e D-459): a fonte lisa do app (`src/app/fonte.cpp`), a leitura das capas em PNG e JPG e a gravação
  da capa reduzida em PNG (`src/app/imagem.cpp`). As implementações ficam só em `src/app/stb_impl.c`.
