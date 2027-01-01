# Origem de cada parte do rhemu-core

Registro pedido na Fase 1: de qual arquivo do RhOS veio cada parte da biblioteca `rhemu-core` e com qual
licença. Atualizado em **17/12/2026**.

## O que dava para copiar do Drive

Nada de código. O código-fonte do `rhos-emu` (Rust) só existe dentro do `RhOS/RHOS - WORK/ubuntu-backup.tar.gz`
(68,6 GB), que a ferramenta do Drive desta sessão não abre (`pendencias.md`, P-1). Nesta fase o Drive foi
conferido de novo, só para leitura: nenhum arquivo novo do `rhos-emu` apareceu desde 16/12. Nada foi criado,
alterado ou apagado no Drive.

Por isso, "copiar" virou duas coisas (`decisoes.md`, D-28):

1. **Recursos do RH-Emu:** foram **reescritos em C++**, sem nenhuma dependência do RhOS ou do Linux. A base são
   as descrições dos documentos do próprio RhOS (`recursos.md`, que cita o arquivo Rust de cada um). Os nomes de
   pastas e arquivos e os números (32 coeficientes × 512 fases, ±0,5%, até 8 rodadas, 3/4 do quadro, slots 1–4
   + auto) são os mesmos dos documentos. Quando o código Rust aparecer (P-1), cada parte é conferida linha a
   linha com o original.
2. **Núcleos:** os 11 núcleos do `rhos-emu` são todos de terceiros (libretro). Pela regra da raiz, eles vêm da
   **página original no GitHub**, não do Drive, e **não entram no repositório**. O `rhemu-core` carrega esses
   núcleos pelo adaptador libretro (só no PC). O núcleo próprio de PS2 fica na S6 (`decisoes.md`, D-21).

## Tabela

"Licença" é a do arquivo no RH-Emu. Onde se lê "do dono", o código é do RH-Emu e segue, desde 26/12/2026, a
**GPL 3.0 ou mais nova** (`LICENSE`, D-374). O app inteiro fica na GPL 3.0, por causa do `ec.c` e do `bn.c` do KIRK ("2 ou 3").

### Licenças de `third_party` contra a GPL 3 (conferidas uma por uma em 26/12/2026, D-374)

| Pasta | Licença | Combina com a GPL 3 |
|---|---|---|
| `ares` | ISC | sim |
| `bsnes-chips` (D-393) | GPL-3.0 ou mais nova | sim |
| `chips` | zlib | sim |
| `cult-of-gba`, `fsr`, `lakesnes`, `musashi`, `parallel-rdp`, `qrcodegen`, `rcheevos`, `sameboy` (Expat), `skyemu`, `libretro` (o cabeçalho) | MIT | sim |
| `edge264`, `libchdr` (com zstd), `mame` (só partes BSD), `ymfm` | BSD-3-Clause | sim |
| `xxhash.h` | BSD-2-Clause | sim |
| `ffmpeg-atrac` | LGPL-2.1 ou mais nova | sim |
| `faad2` (só o AAC-LC, D-390) | GPL-2.0 ou mais nova, com o aviso "Code from FAAD2 is copyright (c) Nero AG, www.nero.com" | sim |
| `minimp3`, `font8x8`, `dr_flac` e LZMA SDK (no `libchdr`) | CC0 ou domínio público | sim |
| `stb` (stb_truetype, stb_image, stb_image_write; Prompt V) | domínio público ou MIT | sim |
| `inter` (a fonte do app; Prompt V) | SIL Open Font License 1.1: pode ir embutida num programa GPL, com a licença junto | sim |
| `miniz` (no `libchdr`) | MIT | sim |
| `ppsspp-crypto` (D-375) | por arquivo: `kirk_engine` GPL 3 ou mais nova; `ec.c` e `bn.c` GPL 2 ou 3; `PrxDecrypter.cpp` sem aviso próprio (vale o README do PPSSPP: GPL 2.0 ou mais nova); AES em domínio público | sim, na GPL 3. O `PrxDecrypter.h` diz só "2.0" e **não entrou** |
| `musashi/softfloat` (SoftFloat 2b) | própria, com cláusula de indenização | **não: saiu** (só a FPU do 68040 usava) |
| do devkitPro, ligadas no `.nro`: libnx (ISC), deko3d (zlib), Mesa e libdrm_nouveau (MIT), libcurl (curl), zlib (zlib), newlib (BSD) e libgcc/libstdc++ (GPL 3 com a exceção de execução) | | sim |

A GPL 2 sem "ou mais nova" não combina com a GPL 3: num emulador GPL, conferir o cabeçalho de cada arquivo antes de trazer
(no PPSSPP conferido em 26/12, 268 arquivos dizem "ou mais nova" e um diz só "2.0"). Os outros são conferidos quando algo deles entrar.

| Parte do rhemu-core | Arquivos no RH-Emu | De onde veio (RhOS) | Licença | Dependência do RhOS/Linux tirada |
|---|---|---|---|---|
| Interface `rhemu::Core` (carregar jogo, quadro, entrada, áudio, vídeo, estados, SRAM, opções, trapaças, medidor) | `include/rhemu/core.hpp` | Nova. O `rhos-emu` chamava a API libretro direto (`emu/src/libretro.rs`, recursos #1); os conceitos são os mesmos | do dono | — |
| Adaptador libretro (`NucleoLibretro`): carga dinâmica, ambiente, vídeo, som, entrada, opções v0/v1/v2, estados, SRAM, trapaças | `include/rhemu/libretro_core.hpp`, `src/core/libretro_core.cpp` | Reescrito a partir de `emu/src/libretro.rs` (recursos #1 e #33, docs 12, 12.1, 12.4, 12.10) | do dono | `dlopen` passa a ter também `LoadLibraryExW` (Windows); sem Wayland/dmabuf/GL: só imagem pela CPU (recusa `SET_HW_RENDER`); caminhos vêm de `rhemu::Pastas`, não de `~/.config/rhos` |
| Cabeçalho da API libretro | `third_party/libretro/libretro.h` | GitHub `libretro/libretro-common`, commit `0dba3604873f41c37cd166dfb700a335743cc343`, `include/libretro.h` (sha256 `c514c895…3c55f9`) | **MIT** (texto no próprio arquivo) | — |
| Estados com slots 1–4 + automático, gravação atômica, cabeçalho `RHES` + xxh3; lê estados crus antigos | `include/rhemu/estados.hpp`, `src/core/estados.cpp` | `emu/src/biblioteca.rs` (recursos #21; docs 12.3, 13.9) | do dono | `fsync` da pasta só onde existe; no Windows `_commit` + troca por `MoveFileEx`; no Switch, troca em dois passos com `.old` |
| Save do cartucho `.srm` (grava só se mudou) | `src/core/estados.cpp` (`SaveCartucho`) | `emu/src/biblioteca.rs` (`gravar_atomico`, recursos #20) | do dono | o mesmo acima |
| Gravação atômica e leitura de arquivos (UTF-8 também no Windows) | `include/rhemu/util.hpp`, `src/core/util.cpp` | `emu/src/biblioteca.rs` (`gravar_atomico`) | do dono | `std::filesystem` em vez de chamadas Linux |
| Hash dos quadros (xxh3 por quadro + acumulado) | `src/core/util.cpp` (`HashQuadros`) | `emu/src/medir.rs` ("hash da imagem final", recursos #44) | do dono; xxh3 de `third_party/xxhash.h` (**BSD-2-Clause**, já no repositório desde a Fase 1) | — |
| Ajustes em camadas fábrica → sistema → jogo (→ linha de comando), opções por núcleo | `include/rhemu/ajustes.hpp`, `src/core/ajustes.cpp` | `emu` (`ajustes::ler_video`), `rhos-runtime`, `ui` (`ler_conf_emu`) (recursos #30 e #33; docs 12.11, 13.9) | do dono | um leitor só (no RhOS eram três programas) |
| Trapaças `.cht` (formato da base da libretro) | `include/rhemu/trapacas.hpp`, `src/core/trapacas.cpp` | leitor `.cht` do `emu` (arquivo não citado; recursos #36, docs 13.4) | do dono. As **bases** de trapaças de terceiros não entram no repositório | sem a busca na rede (fica para S2) |
| **Prompt 4:** motor das trapaças (Game Genie, Pro Action Replay, GameShark, Action Replay, CodeBreaker, CWCheat, .pnach e o formato avançado da RetroArch) | `src/core/trapacas.cpp`, `memoria_rom`/`rom_do_endereco` nos núcleos de NES, SNES, MD, SMS/GG e GB | a documentação pública de cada aparelho; para conferir, o Genesis Plus GX (Game Genie do MD e do SMS), o snes9x (Game Genie do SNES) e o mGBA (cifra do GameShark do GBA), só consulta, nada copiado | do dono | — |
| **Prompt 4:** "Baixar trapaças deste jogo": só o `.cht` do jogo aberto, baixado na hora pelo próprio aparelho | `src/app/app.cpp` (`baixar_cht`) | GitHub `libretro/libretro-database` (ramo `master`, pasta `cht/`; conferido no commit `ebd053693daaf0b355afad39ef9a0d4d0c892f2f`), `raw.githubusercontent.com` e a lista da pasta pela API do GitHub | **CC BY-SA 4.0** (o `LICENSE` do repositório) | nada disso entra no repositório, no zip nem na release: o arquivo vai para `cheats/<console>/` do cartão do dono |
| **Prompt 4:** patches de fã IPS, BPS, UPS, xdelta (VCDIFF) e PPF, na memória | `src/core/remendos.cpp`, `tests/remendos_teste.hpp` | as especificações públicas (IPS; BPS e UPS do byuu/Near; VCDIFF, RFC 3284, com o Adler-32 de janela do xdelta3; PPF 1 a 3 do Icarus/Paradox); o `xdelta3` do Debian só no teste da sessão, para conferir, nada copiado | do dono | — |
| Reamostrador sinc-Kaiser 32 × 512 fases, ajuste ±0,5% pela ocupação | `include/rhemu/audio.hpp`, `src/core/audio.cpp` | `emu/src/reamostrar.rs` (recursos #9; docs 12.2, 13.3) | do dono | sem ALSA: o buffer de som é do app (S1/P1) |
| Controle de velocidade 1×–Máximo (até 8 rodadas, orçamento de 3/4 do quadro, mudo no Máximo) | `src/core/audio.cpp` (`ControleVelocidade`) | `emu/src/velocidade.rs`, `reamostrar.rs`, `jogo.rs` (recursos #23; doc 13.3) | do dono | sem `/run/rhos/jogo/velocidade` (o canal com a barra vira chamada direta no app) |
| Medidor por quadro (partes, CSV, média/mediana/p99/pior) | `include/rhemu/medidor.hpp`, `src/core/medidor.cpp` | `emu/src/medir.rs` (recursos #44) e o medidor do `rhos-runtime` (recursos #45) | do dono | sem `rhos-runtime`/systemd: o medidor roda dentro do processo |
| Tempo de CPU por thread (Linux `/proc/self/task`, Windows `QueryThreadCycleTime`) | `src/core/threads_cpu.cpp` | Novo (o RhOS media o processo inteiro de fora) | do dono | Linux e Windows; no Switch fica desligado |
| Front-end headless (60 s de jogo, hash por quadro, medidor, roteiro de botões, estado) | `src/headless/main.cpp` | `emu/src/medir.rs` (`rhos-emu medir`, recursos #44) e registro da partida (#45) | do dono | sem compositor e sem janela; no Switch, lê os argumentos de `sdmc:/switch/rhemu/headless.txt` |
| Núcleo "teste" (console de mentira, determinístico) | `src/core/nucleo_teste.cpp` | Novo | do dono | — |
| Núcleo libretro de teste (threads "EE" e "MTVU", GS na thread do `retro_run`) | `tests/nucleo_libretro_teste.cpp` | Novo, imitando o LRPS2 | do dono | — |
| Patch de nomes de thread do LRPS2 (EE, MTVU, GS-SW; `SetThreadDescription` no Windows) | `patches/lrps2/0001-rhemu-nomes-das-threads.patch` | Novo. O RhOS tinha patches próprios no ARMSX2 (`componentes/emu/ps2-patches/0001…0003`, que não estão legíveis) | **GPL-3.0** (modifica o LRPS2, GPL-3.0) | — |
| **Fase S1:** núcleo de SNES atrás do `rhemu::Core` | `src/core/nucleo_snes.cpp` | Novo (o RhOS usava o snes9x pela libretro) | do dono | — |
| **Fase S1:** LakeSnes (CPU 65816, SPC700/DSP, PPU, DMA; interpretador) | `third_party/lakesnes/` | GitHub `dinkc64/LakeSnes`, commit `048a0d72568668f74e0cdf371dcd9e8efd614965`, pasta `snes/` (ver `ORIGEM.md` ali) | **MIT** (`LICENSE.txt`) | uma linha em `snes.c` (marcada "RH-Emu") |
| Chips dos cartuchos de SNES: DSP-1, DSP-2, DSP-4 e ST-0010 (D-393) | `third_party/bsnes-chips/` | GitHub `bsnes-emu/bsnes`, commit `11fa5e7608b6cc887d900541feef38a5947a8c6f`, `bsnes/sfc/coprocessor/{dsp1,dsp2,dsp4,st0010}`; a ROM de dados do DSP-1B saiu, trocada por fórmula (ver `ORIGEM.md` ali) | **GPL 3.0 ou mais nova** (`LICENSE.txt`) |
| Chips dos cartuchos de SNES: SuperFX, SA-1, S-DD1, SPC7110, OBC1, S-RTC e relógio da Epson (D-393) | `src/core/snes/` | Reescritos a partir do GitHub `ares-emulator/ares`, commit `99a40a48677075c4b6b120ef69c656fe48fbed98`, `ares/sfc/coprocessor/` (ver `third_party/ares/ORIGEM.md`); os mapas das placas vêm do `boards.bml` do bsnes | **ISC** |
| **Fase S1:** fonte 8×8 dos menus (com acentos) | `third_party/font8x8/` | GitHub `dhepper/font8x8`, commit `8e279d2d864e79128e96188a6b9526cfa3fbfef9` (`font8x8_basic.h`, `font8x8_ext_latin.h`) | **domínio público** (`README`) | — |
| **Prompt V:** fonte lisa do app e leitura das capas | `third_party/stb/` (`stb_truetype.h`, `stb_image.h`, `stb_image_write.h`) | GitHub `nothings/stb` (página do autor), commit `21866938dc8288aec83f31bb02e655a0d3847cd7`, sem mudanças (ver `third_party/stb/ORIGEM.md`) | **domínio público ou MIT** | D-455, D-459 |
| **Prompt V:** a fonte Inter (Regular e SemiBold) | `third_party/inter/` | GitHub `rsms/inter` (página do autor), release v4.1, tag no commit `e3a3d4c57d5ecc01453a575621882a384c1995a3`, `Inter-4.1.zip`, sem mudanças (ver `third_party/inter/ORIGEM.md`) | **OFL 1.1** (vai nos dois zips como `Inter-OFL-1.1.txt`) | D-455 |
| **Fase S1:** app (lista, jogo, pausa, FPS, log) e front-end do Switch (EGL/GLES2, audren, HID, nxlink) | `src/app/`, `src/switch/main.cpp` | Novos. As ideias vêm do `rhos-ui` (lista, barra lateral) e do `rhos-emu` (ritmo pela tela, reamostragem, contador de FPS: recursos #2, #7–#9, #14, #29), sem código copiado (D-28) | do dono | sem Wayland/ALSA/evdev: libnx |

### Fase S2

| Parte | Arquivos no RH-Emu | De onde veio | Licença | Observação |
|---|---|---|---|---|
| IR comum, otimizador, interpretador da IR, gerador ARM64, memória executável (`jitCreate`), executor com ligação de blocos e modo de comparação | `src/core/jit/` | Novos. **Ideias** (nada copiado) do MAME UML (`mamedev/mame`, commit `f129bacd`, `src/devices/cpu/uml.h`, `drcuml.h`, `drcbearm64.cpp`; BSD-3-Clause) e do Dynarmic (`lioncash/dynarmic`, commit `a41c3802`; 0BSD), lidos na página original no GitHub (D-44) | do dono | a `jitCreate` é da libnx (ISC), ligada como biblioteca |
| Tabela de opcodes, interpretador de referência e tradutor de entrada do 6502/2A03 | `src/core/cpu6502/` | Novos, escritos pela documentação pública do 6502 (o tradutor antigo da Fase 1 em `src/tradutor` e `src/cpu/mos6502` sai no começo da P2, lista na D-56) | do dono | — |
| Núcleo de NES: cartucho (iNES, mappers 0, 1, 2, 3, 4, 7), PPU por linha, APU, console, `NucleoNes` | `src/core/nes/`, `src/core/nucleo_nes.cpp` | Novos, pela documentação pública do nesdev (o RhOS usava o fceumm pela libretro). Paleta calculada, sem tabela de terceiros (D-55) | do dono | — |
| ROMs de teste do 6502/NES: `nestest.nes` + `nestest.log` (kevtris), `instr_test-v5` `official_only.nes` e `all_instrs.nes` (blargg) | baixadas por `tests/baixar-externos.sh` para `tests/externos/` (**fora do git**) | GitHub `christopherpow/nes-test-roms`, commit `95d8f621ae55cee0d09b91519a8989ae0e64753b`, sha256 conferido | livres para teste (distribuídas pelos autores para isso); não entram no repositório nem no zip | D-52 |
| Mappers e som dos cartuchos do NES | `src/core/nes/mappers.cpp`, `som_extra.*` | Novos, pela documentação do nesdev; o comportamento foi conferido com o GitHub `SourMesen/Mesen2`, commit `b9fa69ddc6d0a331fb103fdb5eef6904305703c2` (**GPL-3.0**). O VRC7 usa o `third_party/ymfm` | do dono | D-386 |
| ROMs de teste dos mappers: `mmc3_test_2` (blargg) e `mmc5exram` (Quietust) | baixadas (fora do git) | GitHub `christopherpow/nes-test-roms`, o mesmo commit, sha256 conferido | livres para teste | D-386 |
| Teste dos mappers: Holy Mapperel (Damian Yerrick) | baixado e montado no teste (fora do git) | GitHub `pinobatch/holy-mapperel`, commit `4e48b59432b5f1d3c011ac830e40ddf7ed5bbc61` | zlib | D-386 |

### Fase S4

| Parte | Arquivos no RH-Emu | De onde veio | Licença | Observação |
|---|---|---|---|---|
| Tradutor MIPS R3000A, GTE, interpretador de referência | `src/core/mips/` | Novos, pela documentação pública do PS1 (psx-spx) e do R3000A | do dono | D-71 |
| Tradutor ARM7TDMI (ARM e Thumb), interpretador de referência | `src/core/arm/` | Novos, pelo manual público do ARM7TDMI e o GBATEK. **O Dynarmic não foi usado** (D-72) | do dono | — |
| Tradutor 65C816 | `src/core/w65816/tradutor.*`, `w65816.*` | Novo; segue a ordem de acessos e os ciclos da CPU do LakeSnes (mesmo comportamento, código escrito para a IR) | do dono | D-73 |
| Referência do 65C816 no modo de comparação | `src/core/w65816/interpretador.*` (ponte) + `third_party/lakesnes/snes/cpu.c` | GitHub `dinkc64/LakeSnes`, commit `048a0d72568668f74e0cdf371dcd9e8efd614965` (o mesmo da S1) | **MIT** | — |
| Testes do R3000A: SingleStepTests `r3000` | baixados por `tests/baixar-externos.sh` (fora do git) | GitHub `SingleStepTests/r3000`, sha256 conferido | MIT | só teste |
| Testes do ARM7TDMI: `arm.gba`, `thumb.gba` | baixados (fora do git) | GitHub `jsmolka/gba-tests` (branch `master`), sha256 conferido | **MIT** | só teste |
| Testes do 65C816: SingleStepTests `65816` (começo de cada um dos 512 arquivos) | baixados (fora do git) | GitHub `SingleStepTests/65816`, sha256 do conjunto conferido | sem arquivo de licença no repositório; usados só como dado de teste baixado na hora, nunca redistribuídos | só teste |
| Tradutor Z80 | `src/core/z80/tradutor.*`, `z80.*` | Novo, pela documentação pública do Z80 (manual da Zilog, "The Undocumented Z80 Documented"); flags e ciclos conferidos contra a referência abaixo | do dono | D-75 |
| Referência do Z80 no modo de comparação | `third_party/chips/z80.h` + `src/core/z80/z80_ponte.*`, `interpretador.*` | GitHub `floooh/chips` (branch `master`), sha256 em `third_party/chips/ORIGEM.md`; sem mudanças | **zlib** (`third_party/chips/LICENSE`) | só para comparar |
| Testes do Z80: SingleStepTests `z80` (começo de cada um dos 1.604 arquivos) | baixados (fora do git); lista em `tests/dados/z80-arquivos.txt` | GitHub `SingleStepTests/z80`, sha256 do conjunto conferido | MIT | só teste |
| Tradutor SM83 e interpretador de referência | `src/core/sm83/` | Novos, pela documentação pública do Game Boy (Pan Docs) | do dono | D-76 |
| Testes do SM83: SingleStepTests `sm83` (começo de cada um dos 500 arquivos) | baixados (fora do git); lista em `tests/dados/sm83-arquivos.txt` | GitHub `SingleStepTests/sm83`, sha256 do conjunto conferido | MIT | só teste |
| Tradutor 68000 | `src/core/m68k/tradutor.*`, `m68k.*` | Novo, pelo manual público do 68000 (M68000 PRM); ciclos-base e extras lidos da tabela do Musashi | do dono | D-77 |
| Referência do 68000 no modo de comparação | `third_party/musashi/` (sem mudanças; `m68kops.c/h` gerados pelo `m68kmake` dele) + `src/core/m68k/m68k_ponte.*`, `interpretador.*` | GitHub `kstenerud/Musashi` (branch `master`, versão 4.60), sha256 em `third_party/musashi/ORIGEM.md` | **MIT** (SoftFloat 2b na pasta `softfloat/`, licença própria permissiva) | também roda as instruções que o tradutor não traduz |
| Testes do 68000: SingleStepTests `680x0` (começo de cada um dos 123 arquivos do 68000, descompactado na hora) | baixados (fora do git); lista em `tests/dados/680x0-arquivos.txt` | GitHub `SingleStepTests/680x0`, sha256 do conjunto conferido | sem arquivo de licença no repositório; usado só como dado de teste, nunca redistribuído | só teste |

### Fase S4b

| Parte | Arquivos no RH-Emu | De onde veio | Licença | Observação |
|---|---|---|---|---|
| Núcleo de GB/GBC e a base comum da CPU traduzida | `src/core/nucleo_gb.cpp`, `src/core/cpu_traduzida.hpp` | Novos | do dono | D-81 |
| Chips do Game Boy e Color (PPU, APU, timer, DMA/HDMA, mappers, relógio) | `third_party/sameboy/` (sem mudanças) + ponte `src/core/gb/sameboy_ponte.*` | GitHub `LIJI32/SameBoy`, commit `ea667ad79aa28409f034b1fd6da7304e1844750d`, pasta `Core/` (ver `ORIGEM.md` ali) | **Expat (MIT)** | a CPU dele só faz HALT, STOP, HDMA e entrada de interrupção; e serve de referência nos testes |
| Testes do GB/GBC: `dmg-acid2` v1.0, `cgb-acid2` v1.1 | baixados (fora do git) | GitHub `mattcurrie/dmg-acid2` e `mattcurrie/cgb-acid2` | **MIT** | só teste |
| Testes do GB/GBC: 7 ROMs do blargg | baixados (fora do git) | GitHub `retrio/gb-test-roms` | sem arquivo de licença; distribuídas para teste, nunca redistribuídas aqui | só teste |
| Testes do GB/GBC: 240p test suite v0.23 | baixado (fora do git) | GitHub `pinobatch/240p-test-mini` | **GPL-2.0** (`LICENSE` da raiz) | só teste |
| Testes do GB/GBC: µCity v1.3 | baixado (fora do git) | GitHub `AntonioND/ucity` | **GPL-3.0** | só teste |
| Núcleos de MD, SMS e GG | `src/core/nucleo_md.cpp`, `src/core/nucleo_sms.cpp`, `src/core/sega/fm.*` | Novos (controles, portas e mapeadores conferidos com o ares) | do dono (e ISC no que veio do ares) | D-82 |
| VDP do Mega Drive, VDP do SMS/GG e SN76489 | `src/core/sega/vdp_md.*`, `vdp_ms.*`, `psg.hpp` | Reescritos a partir do GitHub `ares-emulator/ares`, commit `99a40a48677075c4b6b120ef69c656fe48fbed98` (ver `third_party/ares/ORIGEM.md`) | **ISC** | por eventos, sem as threads do ares |
| YM2612 e YM2413 | `third_party/ymfm/` (sem mudanças) | GitHub `aaronsgiles/ymfm`, commit `7c14828549bcfc0fde5347aa32518eb25386d68b` (ver `ORIGEM.md` ali) | **BSD-3-Clause** | |
| FSR 1 (EASU e RCAS) | `third_party/fsr/` (sem mudanças) | GitHub `GPUOpen-Effects/FidelityFX-FSR` (página da AMD), commit `a21ffb8f6c13233ba336352bdff293894c706575` (ver `ORIGEM.md` ali) | **MIT** | filtro de tela opcional (D-113) |
| Código QR do login | `third_party/qrcodegen/` (sem mudanças) | GitHub `nayuki/QR-Code-generator` (página do autor), commit `9a217d443937f60cc56c1458c39a211d7f2d3af5` (ver `ORIGEM.md` ali) | **MIT** | D-115 |
| Internet do app no Switch | libcurl e zlib do devkitPro (portlibs; não estão no repositório) | pacotes oficiais do devkitPro, feitos do `curl/curl` | **curl** (tipo MIT) e **zlib** | TLS do próprio console |
| Nuvem (login e Drive), JSON e MD5 | `src/nuvem/`, `src/rede/` | Novos, pela documentação do Google | do dono | D-115 |
| RetroAchievements | `third_party/rcheevos/` (sem mudanças, só as partes usadas) | GitHub `RetroAchievements/rcheevos` (página oficial), commit `5af87f64e4ed649d6dca2bd7a51caf79b379a0da`, v12.5.0 (ver `ORIGEM.md` ali) | **MIT** | D-116; a fila sem internet (`src/conquistas/gancho_rc.c`, D-170) só lê os cabeçalhos internos `rc_client_internal.h` e `rc_client_server.h`, sem mudá-los |
| Imagens `.chd` e `.cso` | `third_party/libchdr/` (sem mudanças), `src/core/leitor/imagem.*` (do dono) | GitHub `rtissera/libchdr` (página oficial), commit `72db197125ab29f1ef3bec4066884ec0e10851c8`; dela também o dr_flac, o LzmaDec 26.02, o miniz 3.1.2 e o descompressor do zstd 1.6.0 (ver `ORIGEM.md` ali) | libchdr **BSD-3-Clause**; dr_flac **domínio público/MIT-0**; LZMA **domínio público**; miniz **MIT**; zstd **BSD-3-Clause** (dupla com GPL-2: vale a BSD) | D-120 |
| Overclock: cliente do Horizon OC e do sys-clk | `src/app/clocks.*`, `src/switch/sysclk.*` | Novo, a partir das interfaces publicadas: GitHub `Horizon-OC/Horizon-OC`, commit `2381f857` (v2.6.2), `Source/hoc-clk/common/include/hocclk/` (GPL-2.0; os cabeçalhos também trazem a nota Beerware do sys-clk), e `retronx-team/sys-clk`, `common/include/sysclk/` (Beerware) | do dono | só números de comando e a ordem dos campos; nenhum trecho copiado (D-117) |
| Vídeos do PS2 (IPU) | `src/core/ps2/ipu.*` | Novo, pela norma ISO/IEC 13818-2 e pelos registradores publicados no GitHub `ps2dev/ps2sdk` (AFL-2.0); nenhum trecho copiado | do dono | D-118; vídeos de teste nossos, codificados com o ffmpeg da nuvem |
| Vídeo do app (deko3d) e filtros nítido, suave e de menu | `src/switch/video_deko.cpp`, `src/video/` | Novos | do dono | D-112 |
| Testes do MD: 7 exemplos do SGDK | baixados (fora do git) | GitHub `Stephane-D/SGDK`, commit `d63c5bd24088bf4ef0cdb8ff371e0399ad6023fb` | **MIT** | só teste; os exemplos com arte do Sonic ficaram de fora |
| Teste do SMS: SMS Test Suite v0.36 | baixado (fora do git) | GitHub `sverx/SMSTestSuite` | sem arquivo de licença; distribuído para teste, nunca redistribuído aqui | só teste |
| Teste do GG: GG Test Suite v0.13 | baixado (fora do git) | GitHub `anisse/gears`, commit `0d576c35e225b369d053f2789bd4172716a4771f` | repositório **MIT** (a ROM é do sverx) | só teste |
| Conferência local do MD/SMS | nada no repositório | `ekeeke/Genesis-Plus-GX` compilado só na nuvem, pelo adaptador libretro | não comercial: **não entra no projeto** | só para comparar telas |
| Núcleo de GBA | `src/core/nucleo_gba.cpp` | Novo; DMA, timers, esperas, saves e relógio reescritos a partir do SkyEmu | do dono (e MIT no que veio do SkyEmu) | D-83 |
| Vídeo e som do GBA | `src/core/gba/ppu.*`, `src/core/gba/apu.*` | Reescritos a partir do GitHub `skylersaleh/SkyEmu`, commit `c40cef7797143a37ae57dc771cd32899e02191f9`, `src/gba.h` (ver `third_party/skyemu/ORIGEM.md`) | **MIT** | por eventos |
| BIOS livre do GBA | `third_party/cult-of-gba/bios_livre.hpp` | GitHub `Cult-of-GBA/BIOS`, commit `61158c3ca38e5742425c65ae3d7080c02f59df57` (ver `ORIGEM.md` ali) | **MIT** | escrita do zero pelos autores; não é a da Nintendo |
| Testes do GBA: 8 ROMs do gba-tests | baixados (fora do git) | GitHub `jsmolka/gba-tests`, commit `a7113b67e63f83a9b321696ddd7042ccfad6c881` | **MIT** | só teste |
| Teste do GBA: 240p test suite v0.23 (`240pee_mb.gba`) | baixado (fora do git) | GitHub `pinobatch/240p-test-mini` | **GPL-2.0** | só teste |
| Teste do GBA: µCity Advance v1.0.1 | baixado (fora do git) | GitHub `AntonioND/ucity-advance` | código **GPL-3.0**, arte CC BY-NC-SA 4.0 e música do Mod Archive | só teste |
| Teste do GBA: EEPROM e relógio | `tests/dados/gba-cartucho.c` e `.hpp` | Novo | do dono | |
| Conferência local do GBA | nada no repositório | `mgba-emu/mgba` e `mgba-emu/suite` (MPL-2.0), `nba-emu/hw-test` (BSD-3), `gbadev-org/libtonc-examples` (CC0) e `devkitPro/gba-examples`, compilados só na nuvem | não entram no projeto | só para comparar telas, som e tempos |

### Fase S5

| Parte | Arquivos no RH-Emu | De onde veio | Licença | Observação |
|---|---|---|---|---|
| Tradutor Allegrex (PSP) com VFPU e referência | `src/core/mips/allegrex*` | Novos, pela documentação pública do Allegrex e da VFPU; dúvidas resolvidas consultando o comportamento do PPSSPP | do dono | D-86 |
| Sistema do PSP em HLE, GE e som | `src/core/psp/`, `src/core/nucleo_psp.cpp` | Novos. O GitHub `hrydgard/ppsspp`, commit `facf1f401c5fe1cf56c66463352c80ec1f2f7419` (**GPL-2.0 ou posterior**), foi só consultado; nada dele foi copiado (D-27) | do dono | D-87 |
| Executáveis `~PSP` e KIRK | `third_party/ppsspp-crypto/` | GitHub `hrydgard/ppsspp`, commit `049b908fed6e5cf6d13776d54c9cca0e8c94e1c6`: `Core/ELF/PrxDecrypter.cpp` e `ext/libkirk/`, sem mudança. O `PrxDecrypter.h` (só GPL 2.0) não veio | por arquivo, ver `ORIGEM.md` | D-375 |
| Ponte do `~PSP` e cifra dos saves do PSP | `src/core/psp/cripto.cpp`, `src/core/psp/cifra/` | Novos; as constantes e a ordem das contas dos saves vêm de `Core/HLE/sceChnnlsv.cpp` e `Core/Dialog/SavedataParam.cpp` do PPSSPP (GPL 2.0 ou mais nova) | do dono, com o aviso do PPSSPP | D-376 |
| Camada 3D comum | `src/core/g3d/` | Nova | do dono | D-89 |
| Ubershader dos consoles 3D | `src/core/g3d/ubershader.comp`, `lote.*`, `gpu.cpp` | Novos, pela documentação da libdeko3d; compilado pelo UAM do devkitPro (que não entra no app) | do dono; a libdeko3d ligada ao `.nro` é zlib | D-99; os testes usam o OpenGL do Mesa da máquina |
| Testes do PSP: pspautotests | baixados (fora do git) | GitHub `hrydgard/pspautotests`, commit `49ed32cd5890d3817d18d253fa7ea95b7faa8279` | sem arquivo de licença; usados só como teste baixado na hora, nunca redistribuídos | saídas gravadas num PSP |
| Tradutores SH-4 e SH-2 e referência | `src/core/sh/` | Novos, pelos manuais públicos da Hitachi/Renesas (SH-4 e SH7604) | do dono | D-91, D-92 |
| Testes do SH-4 (e do que o SH-2 tem igual): SingleStepTests `sh4` | baixados (fora do git) | GitHub `SingleStepTests/sh4`, commit `48975cb1a9569abb5a0cba587013ea54edf79100` | MIT | gerados pelo interpretador do Reicast |
| Tradutor e interpretador do VR4300 (N64) | `src/core/mips/vr4300*` | Novo, pelo manual público do VR4300 | do dono | conferido com `tests/dados/vr4300-ouro.txt`, gerado por nós no `qemu-mips64 -cpu R4000`; D-93 a D-95 |
| AICA (som do Dreamcast) e registradores do PowerVR2, do leitor de GD e do maple | `src/core/dc/`, `src/core/nucleo_dc.cpp` | Reescritos a partir do GitHub `mamedev/mame`, commit `a9ce991` (ver `third_party/mame/ORIGEM.md`) | **BSD-3-Clause** (texto em `third_party/mame`) | D-130, D-131 |
| SCSP com o DSP, SMPC, DSP do SCU e CD em HLE (Saturn) | `src/core/sat/` | Reescritos a partir do GitHub `mamedev/mame`, commit `a9ce991` (ver `third_party/mame/ORIGEM.md`) | **BSD-3-Clause** (texto em `third_party/mame`) | D-133, D-134, D-137 |
| RSP, cartucho, PIF, saves e relógio do N64 | `src/core/n64/rsp.*`, `cartucho.*`, `saves.inc` | Reescritos a partir do GitHub `ares-emulator/ares`, commit `99a40a48677075c4b6b120ef69c656fe48fbed98` (`ares/n64`, `mia/medium/nintendo-64.cpp`) | **ISC** (texto em `third_party/ares`) | D-123 |
| RDP do N64 (processador e placa) | `src/core/n64/rdp*`, `src/core/g3d/computo.*` | Escrito aqui; a matemática segue o GitHub `Themaister/parallel-rdp` (`1cecd04`) | nosso; **MIT** no que segue o parallel-rdp: Copyright (c) 2020 Themaister | D-124 |
| Núcleo do N64 | `src/core/nucleo_n64.cpp` | Novo | do dono | D-123 |
| Testes do N64: PeterLemon/N64 | baixados (fora do git) | GitHub `PeterLemon/N64`, commit `7085543e4a19d8c539fc9e0a4d2869e788b4ed4b` | domínio público (Unlicense) | só teste, nunca redistribuídos; a lista está em `tests/dados/n64.txt` |
| ARMv5TE (DS) e ARMv6K com VFPv2 (3DS) | `src/core/arm/novas.*` e o tradutor do GBA | Novo, pelo manual público da ARM | do dono | conferido com `tests/dados/arm-v5.txt` e `arm-v6.txt`, gerados por nós no `qemu-arm` (arm946 e arm1176); D-93 a D-95 |

## Núcleos de terceiros (não estão no repositório)

| Núcleo | Usado no RhOS | No RH-Emu (Fase 1) | Página original | Licença (conferida) |
|---|---|---|---|---|
| PS2 | ARMSX2 (commit `46f1575`), com 3 patches do RhOS | **LRPS2** `libretro/ps2` (nome interno "ParaLLEl PS2 v2.0.0"), commit fixado `fc64d5527a76772954cf6f062df4d3ea113e0208`, só no PC, com o patch `0001` acima (D-31). Compilado com o patch e carregado pelo adaptador nesta fase (sem BIOS: só até a carga do jogo) | github.com/libretro/ps2 | **GPL-3.0** (`COPYING.GPLv3` na raiz, lido nesta fase) |
| NES, SNES, GBA, MD, PS1, PSP | fceumm, snes9x, mgba, genesis_plus_gx, pcsx_rearmed, ppsspp | o adaptador já carrega; nenhum fixado ainda (entram como referência na P2/P3) | página de cada um no GitHub | conferir antes de usar (D-23) |
| Núcleo de PS1 | `src/core/nucleo_ps1.cpp`, `src/core/ps1/disco.*` | Novos (DMA e contadores conferidos com o ares) | do dono (e ISC no que veio do ares) | D-84 |
| GPU, SPU, MDEC, CD-ROM, contadores e portas do PS1 | `src/core/ps1/` | Reescritos a partir do GitHub `ares-emulator/ares`, commit `99a40a48677075c4b6b120ef69c656fe48fbed98`, `ares/ps1/` (ver `third_party/ares/ORIGEM.md`) | **ISC** | por eventos |
| Testes do PS1: ps1-tests (build-98) | baixados (fora do git) | GitHub `JaCzekanski/ps1-tests` | **MIT** | só teste; capturas feitas num console |
| Teste do PS1: 240p Test Suite (19122020) | baixado (fora do git) | GitHub `filipalac/240pTestSuite-PS1` | **GPL-2.0** | só teste |
| BIOS livre dos testes do PS1: OpenBIOS | baixada (fora do git) | Código no GitHub `grumpycoders/pcsx-redux` (`src/mips/openbios`); binário do Libreboot 20241206 (`roms/playstation/openbios.bin`), sha256 conferido | **MIT** | só teste; nunca vai no app; não é a da Sony |
| BIOS livre do PS1 dentro do app: OpenBIOS | `third_party/openbios/` | GitHub `pcsx-redux/nugget`, commit `8b157ceb04a2963611ac773d0767ab45093042dc` (submódulo `src/mips` do `grumpycoders/pcsx-redux`, commit `574ebbd0ab7008f080fdc21e22bfa3cca1426639`) | MIT; `xprintf.c` e as fontes, domínio público | D-380, montada a cada build |
| Leitor de .7z: 7-Zip (parte em C) | `third_party/sete-zip/` | GitHub `ip7z/7zip`, 26.02, commit `f9d78aff31a5f2521ae7ddbdc97c4a8855808959` | domínio público | D-381; só os arquivos que leem |
| Disco de teste do PS1 | `tests/ps1_disco.hpp`, `tests/dados/ps1-disco.c` e `.hpp` | Novos | do dono | D-84 |
| GB/GBC, N64, DS, 3DS | gambatte, mupen64plus_next, melondsds, azahar | GB/GBC: núcleo próprio (S4b). N64 e DS: núcleo próprio (v0.3). 3DS: tradutor próprio (S5); os chips, na v0.4 | — | — |

O RH-Emu **carrega** o núcleo que o dono compilou ou baixou da página original; não distribui o núcleo. Desde a D-374
(26/12/2026) o app é GPL 3.0, e código de emulador GPL pode entrar nele, com a origem e a licença anotadas aqui.

## Chips dos consoles 3D: o que há pronto e o que foi escolhido (S5, D-96)

Conferido em 23/12/2026 no GitHub de cada projeto, lendo o arquivo de licença ou o cabeçalho dos arquivos. Regra da
época: nada GPL dentro do executável (D-27); por isso "só consulta" na tabela. A D-374 trocou essa regra em 26/12/2026.

| Console | Projeto (commit) | Licença | O que cobre | Escolha |
|---|---|---|---|---|
| PSP | `hrydgard/ppsspp` (`facf1f4`) | GPL-2.0+ | tudo | só consulta; GE, som e sistema são nossos e **já rodam** |
| Dreamcast | `mamedev/mame` (`a9ce991`): `sega/powervr2` (4.429 linhas), `sound/aica` + `aicadsp` (2.067), `bus/ata/gdrom` (901) | **BSD-3-Clause** (`dccons` é LGPL-2.1+) | vídeo, som, leitor de GD | **usado na v0.3**: o AICA vem dele; vídeo e disco escritos aqui sobre os registradores dele (D-129 a D-132) |
| Dreamcast | `flyinghead/flycast` (`6c97987`), `inolen/redream` (`ffb7302`) | GPL-2.0, GPL-3.0 | tudo | só consulta |
| Saturn | `mamedev/mame` (`a9ce991`): `sega/saturn*`, `saturn_scu`, `saturn_vdp2`, `smpc` (880), `saturn_cd_hle` (3.062), `sound/scsp` + `scspdsp` (1.998) | **BSD-3-Clause** nos arquivos lidos | som, disco em HLE, controle; o vídeo é parcial | **usado na v0.3**: SCSP, SMPC, DSP do SCU e CD em HLE partem dele; VDP1, VDP2, SCU e BIOS são nossos (D-133 a D-138) |
| Saturn | `ares-emulator/ares` (`99a40a4`), `ares/saturn` | ISC | só o esqueleto do sistema | não serve ainda |
| Saturn | `libretro/beetle-saturn-libretro` (`863e876`, Mednafen) | GPL-2.0 ou mais nova | tudo | os números de série dos jogos que usam cartucho de RAM ou de ROM (D-388), em `nucleo_sat.cpp` |
| Saturn | `ymir-emu/Ymir` (`e12c868`), Mednafen (`f0ee9d5`) | GPL-3.0; GPL-2.0+ | tudo | só consulta |
| N64 | `ares-emulator/ares` (`99a40a4`), `ares/n64` | **ISC** | RSP, som, cartucho, saves (o RDP dele é o parallel-rdp, só em Vulkan) | **base escolhida**; feito na v0.3 (D-123) |
| N64 | `Themaister/parallel-rdp` (`1cecd04`) | **MIT** | RDP na placa de vídeo | exige Vulkan; o Switch com libnx só tem deko3d e OpenGL. Foi a referência do nosso (D-124) |
| N64 | `ata4/angrylion-rdp-plus` (`9c8b9ed`), `mupen64plus-core` (`eb40331`) | MAME antiga (não comercial); GPL-2.0 | RDP exato; tudo | fora |
| DS | `melonDS-emu/melonDS` (`068ef39`) | GPL-3.0 | tudo | só consulta |
| DS | `mamedev/mame` (`a9ce991`), `nintendo/nds.cpp` (3.294) | **BSD-3-Clause** | registradores e parte do 2D | consulta dos registradores; feito na v0.3, com 2D, 3D, som e BIOS nossos (D-125 a D-128) |
| 3DS | `azahar-emu/azahar` (`47578f8`) | GPL-3.0 | tudo | só consulta; não há alternativa livre de GPL, e o console é o mais pesado: fica por último |

Na S5 nenhum desses chips foi copiado. O N64 entrou na v0.3 (Prompt 5, D-123 e D-124); os que ainda não abrem jogos aparecem na
biblioteca com "(em breve)" (P-19).

### PlayStation 2 (S6)

| Fonte | Licença | O que veio | Como |
|---|---|---|---|
| `unknownbrackets/ps2autotests` (`97469ff`) | ISC | programas de teste já compilados e a saída de um PS2 de verdade | baixado pelos testes (`tests/externos`), nunca redistribuído |
| `ps2dev/ps2sdk` | AFL-2.0 | números de função, estruturas e registradores (cabeçalhos) | só consulta |
| `ARMSX2/ARMSX2` e `PCSX2/pcsx2` | GPL-3.0 | ideias sobre EE, VU e ritmo do console | só consulta; nenhum trecho copiado (D-21) |
| `PCSX2/pcsx2` (`25320bd`) e `ARMSX2/ARMSX2` (`7a5c868`) | GPL-3.0 ou mais nova | cache de texturas do GS pelo processador, laços de espera, UNPACK por formato e o multiplicador do PS2 | só consulta; nenhum trecho copiado (D-442 a D-447) |
| `PCSX2/pcsx2` (`7b97781`) | GPL-3.0 ou mais nova | circuito de leitura do GS, registradores do SIO2 e respostas do DualShock 2, para conferir | só consulta; `sio2.cpp` é nosso (D-436) |
| `jpd002/Play-` (`fcca0c4`) | BSD de 2 cláusulas | os formatos da FILEIO por versão do IOP, do CDVDFSV e a versão tirada da imagem IOPRP | só consulta; escrito aqui em `rpc.cpp` e `ps2.cpp` (D-435) |
| `jpd002/Play-` (`fcca0c4`) | BSD de 2 cláusulas | os pedidos do `Deci2Call` e a forma do pacote | só consulta; escrito aqui em `kernel.cpp` (D-566) |
| `devkitPro/uam` (Mesa), `devkitPro/deko3d`, `switchbrew/libnx` e o creport do `Atmosphere-NX/Atmosphere` | ISC/MIT; zlib; ISC; GPL-2.0 | a codificação das instruções do Maxwell, o formato DKSH, o tratador de exceções e o texto dos relatórios | só consulta; escrito aqui em `g3d/barreiras.hpp` e `app/relatorio.cpp` (D-560, D-561) |
| `ares-emulator/ares` (via `src/core/ps1/spu.cpp`) | ISC | regras das vozes, do envelope e da reverberação do SPU do PS1, que o SPU2 repete duas vezes | `src/core/ps1/spu_contas.hpp`, usado pelos dois |
| Nosso | do dono | GS (`gs*.cpp`, `gs.comp`), DMA, VIF, kernel em HLE, thread da VU1, disco e programas de teste (`tests/dados/ps2-*.c`) | os formatos da memória do GS e os registradores vêm da documentação pública do console e dos cabeçalhos do ps2sdk |

### PSP: som comprimido e vídeo (v0.3, D-121)

| Fonte | Licença | O que veio | Onde |
|---|---|---|---|
| `lieff/minimp3` (`0dd168c`) | **CC0** | som MP3 | `third_party/minimp3`, sem mudança |
| `FFmpeg/FFmpeg` n4.4.5 (`9bcede2`) | **LGPL-2.1 ou mais nova** | só os decodificadores de ATRAC3 e ATRAC3+ | `third_party/ffmpeg-atrac/libavcodec`, sem mudança; `cola/` é nossa, na mesma licença |
| `tvlabs/edge264` (`9a9c72e`) | **BSD-3-Clause** | vídeo H.264 dos PMF | `third_party/edge264`, sem mudança |
| `knik0/faad2` 2.11.4 (`a335040`) | **GPL-2.0 ou mais nova** | som AAC-LC (D-390) | `third_party/faad2`, só com um limite explícito num laço (D-395); a ponte `aac_ponte.c` é nossa |
| `hrydgard/ppsspp` (`049b908`), `jpcsp/jpcsp` (`00ac4d6`) | GPL-2.0 ou mais nova; GPL-3.0 ou mais nova | o que fazem `sceAac`, `sceMp4` e `sceVideocodec`: contextos, erros, tempos e o bloco da trilha (D-390) | reescrito em `src/core/psp/aac.cpp` e `mp4.cpp` |
| `hrydgard/ppsspp` (`ab9a034`) | GPL-2.0 ou mais nova | o comportamento de `sceGe.cpp`/`GPUCommon.cpp` (sinais e fila), `sceDisplay.cpp`, `scePower.cpp` (0x469989AD) e os ajustes por jogo do `compat.ini` | só consulta; nenhum trecho copiado (D-563 a D-568) |
| `hrydgard/pspautotests` | sem licença escrita | programas de teste e a saída do PSP, que guiou `sceMp3`, `sceAtrac`, `sceMpeg`, `scePsmf` e `scePsmfPlayer` | baixado pelos testes, nunca redistribuído |

| `hrydgard/ppsspp` (`ab9a034`), `assets/compat.ini` | GPL-2.0 ou mais nova | **dados:** os códigos dos jogos que precisam de leitura da placa, efeitos de buffer, CPU ou disco no ritmo normal | em `config/otimizacoes-jogos.txt`, pelo `tools/gerar-otimizacoes-jogos.py` (D-485) |
| `PCSX2/pcsx2` (`2e19051`), `bin/resources/GameIndex.yaml` | GPL-3.0 | **dados:** os códigos dos jogos com `EECycleRate`, leitura da placa ou efeitos no `GameIndex` | idem |
| `ARMSX2/ARMSX2` (`241f9aa`), `melonDS-emu/melonDS` (`068ef39`), `flyinghead/flycast` (`fca27f0`), `mupen64plus/mupen64plus-core` (`eb40331`), `gonetz/GLideN64` (`a04081a`), `mgba-emu/mgba` (`1bc75c1`) | GPL-3.0; GPL-3.0; GPL-2.0; GPL-2.0; GPL-2.0; MPL-2.0 | como cada um pula quadros, leituras, efeitos e a espera do disco | só consulta; nenhum trecho copiado (`otimizacoes.md`) |
| `snes9xgit/snes9x` (`e466fef`) | própria, não comercial (incompatível com a GPL) | a ideia do pulo de quadros | só consulta; nada copiado |

## O que ainda não foi trazido (e por quê)

| Recurso (`recursos.md`) | Para quando | Motivo |
|---|---|---|
| #2–#4 biblioteca, detecção do sistema, capas | S1/P1 (S1: lista simples de SNES; detecção e capas depois) | é a tela do app |
| #7, #8 ritmo pela tela/pelo som | S1/P1 | precisa do vsync e do som do app (`nwindow`/SDL3) |
| #13 vigia de jogo pesado | S1 | mexe no clock (`apm/pcv` no Switch) |
| #14–#19 menu, barra lateral, fonte | S1/P1 | interface |
| #22 desfazer save | S7 | feito: "Desfazer a última troca" (D-115) |
| #24 voltar no tempo | S3 | plano: S3 |
| #25–#29 FSR (feito, D-113), pixel nítido (feito, D-112), resolução automática, limite e contador de FPS | S1–S3/P1 | passes de sombreador do app |
| #31 controles por jogo | S1/P1 | entrada do app |
| #34, #35 RetroAchievements | S7 | feito: rcheevos (MIT, conferida), D-116 |
| #37 correções do PS2 | S6 | núcleo próprio de PS2 |
| #38–#43 nuvem, rede local | S7/P5 | nuvem feita (D-115); rede local, no plano |
| #46, #47 coleta/RESUMO e estresse | — | eram do sistema RhOS |
