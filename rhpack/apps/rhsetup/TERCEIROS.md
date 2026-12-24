# RH Setup — componentes de terceiros

Ligados estaticamente no `rhsetup.nro` (vêm dos pacotes do devkitPro). Textos completos das licenças em
`rhpack/licencas/Bibliotecas-apps-nro.txt` (vai no zip, em `rhpack/licencas/`). As funções de desenho
(`source/tela.c`) são cópias das do RH Launcher, do próprio RH Pack.

| Componente | Uso | Licença | Página original |
|---|---|---|---|
| libnx | serviços do Switch (hid, pl, ns, set:sys, socket, nifm, envSetNextLoad) | ISC | https://github.com/switchbrew/libnx |
| template `templates/application` | Makefile | domínio público (Public Domain Mark do switch-examples) | https://github.com/switchbrew/switch-examples |
| SDL2 | janela e desenho | zlib | https://github.com/libsdl-org/SDL |
| SDL2_ttf | texto com a fonte do sistema | zlib | https://github.com/libsdl-org/SDL_ttf |
| FreeType | leitura da fonte (usado pelo SDL2_ttf) | FreeType License (FTL) | https://github.com/freetype/freetype |
| HarfBuzz | forma do texto (usado pelo SDL2_ttf) | MIT | https://github.com/harfbuzz/harfbuzz |
| libpng, zlib, bzip2 | dependências do FreeType | libpng, zlib, bzip2 | https://github.com/pnggroup/libpng · https://github.com/madler/zlib · https://sourceware.org/bzip2 |
| Mesa (EGL, glapi), libdrm_nouveau | GPU do SDL2 no Switch | MIT | https://github.com/devkitPro/mesa · https://github.com/devkitPro/libdrm_nouveau |
| QR Code generator (C) | QR Code da tela "Nuvem do RH-Emu" (o mesmo arquivo do RH Transfer, `rhpack/apps/rhtransfer/third_party/qrcodegen/`, sem mudanças) | MIT | https://github.com/nayuki/QR-Code-generator |

Consultado (não copiado): NXThemes Installer 3.0.2 (exelix11/SwitchThemeInjector, GPLv2) para o formato
do argumento `installtheme=`; Atmosphère (`cfg_override.board.nintendo_nx.inc`, GPLv2) para o
`override_config.ini`; Horizon OC 2.6.2 (GPLv2) para o perfil global no `config.ini`.
