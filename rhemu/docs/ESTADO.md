# RH-Emu — estado atual (resumo)

**Este arquivo é o resumo.** Os detalhes ficam em `decisoes.md` (até a D-138, mais D-170 a D-174, do Prompt 5B; novas de D-175 em diante), `PLANO.md`
(visão, fases, versões) e `pendencias.md`. Decisões antigas: procure com `grep` (ex.: `grep -n "D-79" rhemu/docs/decisoes.md`),
sem ler o arquivo inteiro. O RH Pack tem o seu em `rhpack/docs/ESTADO.md`. Última atualização: 24/12/2026 (Prompts 1 a 5B da
v0.3).

## Versão publicada

- **RH-Emu 0.2.0** (`CMakeLists.txt`), dentro do **RH Pack v0.2**: [release](https://github.com/Rholow/rhos/releases/tag/v0.2),
  tag `v0.2` no commit `6643a4c`. O `rhemu.nro` vai nos dois zips (`switch/rhemu/rhemu.nro`) e solto na release para o
  RH Updater. Fases feitas: 0, 1, S1 a S6 (S6 = PS2).
- Forwarder `RH-Emu.nsp` (Title ID `0552484C45000000`) em `rhpack/instalar/` nos dois zips (C11-4); ele só abre
  `sdmc:/switch/rhemu/rhemu.nro`, então mudar o RH-Emu não refaz o forwarder.

## No código, ainda não publicado: RH-Emu 0.3.0 (S7 e Prompts 4, 5 e 5B)

Quem publica é o Prompt 6. Tudo foi conferido só na nuvem (PC e ARM64 pelo qemu; Windows e Switch compilam):

- **Barra lateral** no lugar do menu de pausa, som sem estalo, **velocidade** 1×, 2×, 3× e Máximo, ajustes por jogo, console ou todos,
  "continuar de onde parei" (D-108 a D-110).
- **Voltar no tempo** até 60 s (nos consoles 2D e no PS1), **vídeo em deko3d**, filtros nítido, suave e **FSR 1** (D-111 a D-113).
- **Pré-converter** nos 15 consoles que rodam (D-114).
- **Google Drive**: saves, estados e ajustes (D-115). Falta o dono criar o cliente do Google (`rhpack/docs/teste-final.md`, 7v3).
- **PS2** (Prompt 4): vídeos dos jogos pela IPU nossa (D-118), estado salvo (D-119), overclock pelo **Horizon OC** com o sys-clk de
  reserva, `overclock=0` por padrão (D-117).
- **PSP** (Prompt 4): som MP3, ATRAC3 e ATRAC3+ e vídeos PMF (D-121). Os dois decodificadores de ATRAC são LGPL: o texto da licença
  tem de ir no pack (`pack/rhpack-entrada.md`, item 5).
- **Nintendo 64** (Prompt 5, item 1): o console inteiro, com o RDP na placa de vídeo igual bit por bit ao do processador (D-123, D-124).
- **Nintendo DS** (Prompt 5, item 2): as duas telas, 3D na placa, som, caneta e saves (D-125 a D-128).
- **Dreamcast** (Prompt 5, item 3): vídeo na placa, som, VMU e disco com música; BIOS livre nossa, ou a do dono (D-129 a D-132).
- **Saturn** (Prompt 5, item 4): VDP1 e VDP2 na placa, som, controle comum e 3D, saves e disco com música; BIOS livre nossa, ou a do
  dono (D-133 a D-138). O 3DS continua "(em breve)", para a v0.4.
- **`.chd` e `.cso`** no PS1, PS2 e PSP (D-120).
- **RetroAchievements** em modo normal e sem envio; hardcore desligado até o site aprovar o emulador (D-116).
- **Conquistas sem internet** (Prompt 5B): cada desbloqueio vai na hora para `conquistas/fila.json` no microSD e sobe quando a
  internet volta, com a hora certa; um jogo que já abriu com internet joga sem ela pelo cartão; "Enviar agora" no menu (D-170 a
  D-174). Falta o Relatório do pack mostrar a quantidade (`pack/rhpack-entrada.md`, item 6, para o Prompt 6).

## O que existe e onde fica

| O quê | Onde |
|---|---|
| Interface dos núcleos (`rhemu::Core`) | `rhemu/include/rhemu/` |
| Núcleos e chips por console | `rhemu/src/core/` (`nucleo_*.cpp`, pastas `nes`, `gb`, `gba`, `sega`, `ps1`, `ps2`, `psp`, `g3d`...) |
| Tradutor universal (IR, otimizador, geradores ARM64 e x86-64, cache em disco) | `rhemu/src/core/jit`, tradutores de entrada em `src/core/{cpu6502,w65816,m68k,z80,sm83,arm,mips,sh}` |
| Lista de consoles (fonte única) | `rhemu/src/core/sistemas.cpp` → `rhemu/consoles.json` (gerado; o pack lê só ele, C10-1) |
| App do Switch (menu, vídeo, som, controle) | `rhemu/src/switch`, `rhemu/src/app` |
| Nuvem, conquistas e internet | `rhemu/src/nuvem`, `rhemu/src/conquistas`, `rhemu/src/rede`; servidores de mentira em `tests/google_falso.hpp` e `tests/site_falso.hpp`; a fila sem internet em `src/conquistas/fila.*` e a ponte para o rcheevos em `src/conquistas/gancho_rc.c` |
| Filtros de vídeo (sombreadores do `uam`) | `rhemu/src/video`, `rhemu/src/switch/video_deko.cpp` |
| Front-end de teste | `rhemu/src/headless` |
| Tradutor antigo da Fase 1 (sai na P2, D-56) | `rhemu/src/tradutor`, `rhemu/src/cpu` |
| Terceiros (licença conferida, origem em `docs/origem.md`) | `rhemu/third_party` (ares, chips, cult-of-gba, edge264, ffmpeg-atrac, font8x8, fsr, lakesnes, libchdr, libretro, minimp3, musashi, qrcodegen, rcheevos, sameboy, skyemu, xxhash, ymfm) |
| Testes | `rhemu/tests` (um `teste_*.cpp` por parte; programas livres baixados por `tests/baixar-externos.sh`) |
| Compilar e testar | `rhemu/tools/testar-ci.sh`, `rhemu/tools/compilar.sh`, `tools/testar-rhemu.sh` (raiz) |
| Workflow | `.github/workflows/rhemu.yml`: PC, ARM64 (qemu), Windows (MinGW) e Switch (`rhemu.nro`, guardado no cache para o build do pack). Verde no `main`, chama o build do pack, que sai **uma vez** por commit, depois do RH-Emu do código mais novo (D3-6 do `rhpack/docs/decisoes-v0.3.md`) |
| Teste no console | `rhemu/docs/teste-final.md` (dentro do roteiro único `rhpack/docs/teste-final.md`) |

## Consoles (do `rhemu/consoles.json`)

| Pronto | Console | Pasta | Formatos |
|---|---|---|---|
| sim | NES | `nes` | `.nes` |
| sim | Super Nintendo | `snes` | `.sfc`, `.smc` |
| sim | Game Boy | `gb` | `.gb` |
| sim | Game Boy Color | `gbc` | `.gbc`, `.cgb` |
| sim | Game Boy Advance | `gba` | `.gba` |
| sim | Master System | `sms` | `.sms` |
| sim | Game Gear | `gg` | `.gg` |
| sim | Mega Drive | `md` | `.md`, `.gen`, `.smd` |
| sim | PlayStation | `ps1` | `.cue`, `.chd`, `.cso`, `.iso`, `.img` |
| sim | PlayStation 2 | `ps2` | `.iso`, `.chd`, `.cso` |
| sim | PSP | `psp` | `.iso`, `.cso`, `.chd` |
| sim | Nintendo 64 | `n64` | `.z64`, `.n64`, `.v64` |
| sim | Nintendo DS | `nds` | `.nds` |
| sim | Dreamcast | `dc` | `.gdi`, `.chd`, `.cue`, `.iso` |
| sim | Saturn | `saturn` | `.cue`, `.chd`, `.iso` |
| em breve | Nintendo 3DS | — | — |

## Pendências abertas (`pendencias.md`)

- **P-1** — Código Rust do rhos-emu inacessível; recursos reescritos pelas descrições (só conferir se aparecer).
- **P-5** — FPS "antes" do PS2 no RhOS antigo (depende do dono).
- **P-6** — Conferências do diagnóstico que dependem do código antigo.
- **P-7** — Windows com Visual Studio: sem executor Windows no Actions (D-58).
- **P-8** — God of War com o medidor no PC (sem dono, D-58).
- **P-9** — `rhemu.nro` a 60 FPS no Switch de verdade: no teste final.
- **P-10** — Retirar o tradutor antigo da Fase 1: decidido (D-56), na P2.
- **P-11**, **P-13**, **P-15** — S2, cache (S3) e Pré-converter/Otimizar (S3b) no Switch: no teste final.
- **P-12** — RH Transfer sem destino para o RH-Emu nem para baixar o log (Prompt 2 da v0.3).
- **P-16** — Formatos `.cdi` e `.pbp` ainda não lidos (D-66, D-120).
- **P-17** — PSP comercial: `EBOOT.BIN` descriptografado (depende do dono, teste final).
- **P-18** — PSP: AAC, vídeo MP4, eco do SAS, fontes, rede; velocidade no Switch não medida.
- **P-19** — Chips de vídeo e som: N64, DS, Dreamcast e Saturn feitos (falta medir no Switch); 3DS na v0.4.
- **P-20** — PS2: nenhum jogo comercial testado, velocidade não medida, multitap, vibração, 9 diferenças do ps2autotests.
- **P-21** — Nuvem e conquistas nunca usadas com conta de verdade: no teste final (S7 parte 2 e "Conquistas sem internet").
- Fechadas em 23/12/2026: P-2, P-3, P-4 e P-14.

## Regras que valem sempre

- Nada roda no PC do dono e nada é testado no Switch entre fases: um teste só, depois da release (`teste-final.md`);
  cada fase acrescenta a sua seção nele.
- Nunca jogos, BIOS, firmware, `prod.keys` ou outra chave no repositório, nos logs, no cache ou no zip; só programas
  de teste livres (`tests/baixar-externos.sh`). Nada de loja de jogos comerciais.
- Terceiros só da página original no GitHub, com licença conferida e origem em `docs/origem.md`.
- Decisões sem perguntar vão para `decisoes.md` (D-175 em diante; do pack, `rhpack/docs/decisoes-v0.3.md`); o que
  falta, para `pendencias.md`. Ao fim de cada item: `git pull --rebase`, commit e push no `main`.
- O cache de tradução é pessoal e nunca vai para a nuvem nem para o pacote.

## Próximo passo

A S7 (Prompt 3), o Prompt 4 (PS2 e PSP), o **Prompt 5** (N64, DS, Dreamcast e Saturn) e o Prompt 5B (conquistas sem internet,
D-170 a D-174) estão feitos; o 3DS fica para a v0.4. Falta o **Prompt 6**, que junta e publica a v0.3 do RH Pack.
