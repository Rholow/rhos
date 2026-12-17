# RH Launcher — componentes de terceiros

Ligados estaticamente no `hbmenu.nro` (vêm dos pacotes do devkitPro). Textos completos das licenças em
`rhpack/licencas/Bibliotecas-apps-nro.txt` (vai no zip, em `rhpack/licencas/`).

| Componente | Uso | Licença | Página original |
|---|---|---|---|
| libnx | serviços do Switch (hid, pl, applet, envSetNextLoad) | ISC | https://github.com/switchbrew/libnx |
| template `templates/application` | Makefile | domínio público (Public Domain Mark do switch-examples) | https://github.com/switchbrew/switch-examples |
| SDL2 | janela e desenho | zlib | https://github.com/libsdl-org/SDL |
| SDL2_ttf | texto com a fonte do sistema | zlib | https://github.com/libsdl-org/SDL_ttf |
| SDL2_image | ícones JPEG dos .nro | zlib | https://github.com/libsdl-org/SDL_image |
| libjpeg-turbo | JPEG (usado pelo SDL2_image) | IJG + BSD-3-Clause + zlib | https://github.com/libjpeg-turbo/libjpeg-turbo |
| libwebp | ligado pelo SDL2_image do devkitPro (não usado) | BSD-3-Clause | https://github.com/webmproject/libwebp |
| FreeType | leitura da fonte (usado pelo SDL2_ttf) | FreeType License (FTL) | https://github.com/freetype/freetype |
| HarfBuzz | forma do texto (usado pelo SDL2_ttf) | MIT | https://github.com/harfbuzz/harfbuzz |
| libpng, zlib, bzip2 | dependências do FreeType/SDL2_image | libpng, zlib, bzip2 | https://github.com/pnggroup/libpng · https://github.com/madler/zlib · https://sourceware.org/bzip2 |
| Mesa (EGL, glapi), libdrm_nouveau | GPU do SDL2 no Switch | MIT | https://github.com/devkitPro/mesa · https://github.com/devkitPro/libdrm_nouveau |
| libcurl 7.69.1 (switch-curl) | RH Updater: API de releases do GitHub e downloads (TLS pelo serviço ssl do console) | curl (MIT/X) | https://github.com/curl/curl |
| jansson 2.11 | RH Updater: JSON da API do GitHub | MIT | https://github.com/akheron/jansson |
| minizip 1.3.1 | RH Updater: abrir os .zip das releases | zlib | https://github.com/madler/zlib (contrib/minizip) |
| Daybreak (Atmosphère), cliente do `ams:su` | RH Updater: instalar o firmware copiado na emuNAND (`source/amssu.c`, adaptado) | GPLv2 | https://github.com/Atmosphere-NX/Atmosphere (troposphere/daybreak) |

Por causa do código do Daybreak (GPLv2), o `hbmenu.nro` do RH Launcher é distribuído nos termos da GPLv2;
o código completo está em https://github.com/Rholow/rhos (`rhpack/apps/rhlauncher`). Texto da GPLv2 em
`rhpack/licencas/GPL-2.0.txt`.

Partes do software deste app se baseiam no trabalho do FreeType Team (https://freetype.org) e do
Independent JPEG Group.

A fonte usada na tela é a do próprio console (lida da memória do sistema na hora); ela não vai no `.nro`.
Os ícones (`icon.jpg` e `forwarder/icon.jpg`) são do RH Pack, gerados por `gerar-icone.py`.
