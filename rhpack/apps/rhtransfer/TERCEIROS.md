# RH Transfer — componentes de terceiros

Ligados estaticamente no `rh-transfer.nro` (vêm dos pacotes do devkitPro):

| Componente | Uso | Licença | Página original |
|---|---|---|---|
| libnx | serviços do Switch (socket, nifm, pl, hid) | ISC | https://github.com/switchbrew/libnx |
| template `templates/application` | Makefile | domínio público (Public Domain Mark do switch-examples) | https://github.com/switchbrew/switch-examples |
| SDL2 | janela e desenho | zlib | https://github.com/libsdl-org/SDL |
| SDL2_ttf | texto com a fonte do sistema | zlib | https://github.com/libsdl-org/SDL_ttf |
| FreeType | leitura da fonte (usado pelo SDL2_ttf) | FreeType License (FTL) | https://gitlab.freedesktop.org/freetype/freetype |
| HarfBuzz | forma do texto (usado pelo SDL2_ttf) | MIT | https://github.com/harfbuzz/harfbuzz |
| libpng, zlib, bzip2 | dependências do FreeType | libpng, zlib, bzip2 | https://github.com/pnggroup/libpng · https://github.com/madler/zlib · https://sourceware.org/bzip2 |
| Mesa (EGL, glapi), libdrm_nouveau | GPU do SDL2 no Switch | MIT | https://github.com/devkitPro/mesa |
| QR Code generator (C) | QR Code do link na tela (copiado sem mudanças em `third_party/qrcodegen/`) | MIT | https://github.com/nayuki/QR-Code-generator |

Partes do software deste app se baseiam no trabalho do FreeType Team (https://freetype.org).

A fonte usada na tela é a do próprio console (lida da memória do sistema na hora); ela não vai no `.nro`.
