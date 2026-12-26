# RH-Emu — estado atual (resumo)

**Este arquivo é o resumo.** Os detalhes ficam em `decisoes.md` (até a D-138, mais D-170 a D-174, do Prompt 5B, D-175 a D-190, do Prompt 9B, e D-195 a D-204, do Prompt U1, D-230 a D-241, da v0.4 (Prompt 1), e D-245 a D-258, da v0.4 (Prompt 2); as D-191 a D-194 e D-205 a D-224 ficaram sem uso, e a D-259 também), `PLANO.md`
(visão, fases, versões) e `pendencias.md`. Decisões antigas: procure com `grep` (ex.: `grep -n "D-79" rhemu/docs/decisoes.md`),
sem ler o arquivo inteiro. O RH Pack tem o seu em `rhpack/docs/ESTADO.md`. Última atualização: 25/12/2026 (v0.4, Prompt 1: fechar pelo HOME,
clock, foco, gravação, applet, Teste de velocidade e ASan; e Prompt 2: laços de espera e gerador ARM64).

## Versão publicada

- **RH-Emu 0.3.0** (`CMakeLists.txt`), dentro do **RH Pack v0.3**, republicado no Prompt 9B em 25/12/2026:
  [release](https://github.com/Rholow/rhos/releases/tag/v0.3), tag `v0.3` no commit `d888b4a`
  ([build 51816575308](https://github.com/Rholow/rhos/actions/runs/51816575308)). O `rhemu.nro` (12,0 MB, com LTO) vai nos
  dois zips (`switch/rhemu/rhemu.nro` e a cópia `switch/MeusApps/RH-Emu.nro`) e solto na release para o RH Updater; é o do
  último RH-Emu verde ([run 51804149502](https://github.com/Rholow/rhos/actions/runs/51804149502), `e2952eb`). Fases feitas:
  0, 1, S1 a S7 e os Prompts 4, 5, 5B e 9B da v0.3.
- Forwarder `RH-Emu.nsp` (Title ID `0552484C45000000`) em `rhpack/instalar/` nos dois zips (C11-4); ele só abre
  `sdmc:/switch/rhemu/rhemu.nro`, então mudar o RH-Emu não refaz o forwarder.

## O que a v0.3 trouxe (tudo conferido só na nuvem: PC e ARM64 pelo qemu; Windows e Switch compilam)

- **Barra lateral** no lugar do menu de pausa, som sem estalo, **velocidade** 1×, 2×, 3× e Máximo, ajustes por jogo, console ou todos,
  "continuar de onde parei" (D-108 a D-110).
- **Voltar no tempo** até 60 s (nos consoles 2D e no PS1), **vídeo em deko3d**, filtros nítido, suave e **FSR 1** (D-111 a D-113).
- **Pré-converter** nos 15 consoles que rodam (D-114).
- **Google Drive**: saves, estados e ajustes (D-115), com o `nuvem.ini` que o dono já tem (pasta RhOS do Drive dele).
- **PS2**: vídeos pela IPU (D-118), estado salvo (D-119), overclock pelo **Horizon OC** com o sys-clk de reserva, `overclock=0` por
  padrão (D-117).
- **PSP**: som MP3, ATRAC3 e ATRAC3+ e vídeos PMF (D-121); a licença LGPL 2.1 do FFmpeg vai nos dois zips
  (`rhpack/licencas/FFmpeg-LGPL-2.1.txt`, D3-20).
- **Nintendo 64**, **Nintendo DS**, **Dreamcast** e **Saturn** completos (D-123 a D-138); Dreamcast e Saturn com BIOS livre nossa ou a
  do dono.
- **`.chd` e `.cso`** no PS1, PS2 e PSP (D-120).
- **RetroAchievements** em modo normal; hardcore e placares desligados até o site aprovar o emulador (D-116).
- **Conquistas sem internet**: a fila em `conquistas/fila.json` sobe quando a internet volta, com a hora certa (D-170 a D-174); o
  Relatório do RH Launcher 0.3.1 mostra só a quantidade e se há login (D3-19).

## Prompt 9B: velocidade e som (25/12/2026; números em `desempenho.md`)

Estimativa no Switch a 1785 MHz, pior programa de teste de cada console, antes → depois: **SNES 36,5 → 8,4 ms**
(PPU por linha e numa segunda thread, D-177 e D-188), **Game Boy 25,6 → 5,5** e **Game Boy Color 58,2 → 12,4** (o
mapa só muda com o banco, D-176), **GBA 3,6 → 2,4** (D-179). NES, MD, SMS, PS1 e PS2 já estavam abaixo de 5 ms; DS 13,2
e Dreamcast 16,1 no limite; N64 (cubo) 54,7, Saturn 52,1 e PSP celshading 19,7 longe dos 60 (caminhos para o dono
escolher na D-189).

- **CPU a 1785 MHz** nos jogos 2D sem FSR (Horizon OC ou sys-clk; sem eles, o impulso do sistema); o log diz o pedido e o
  real (D-178). `overclock=1` agora é o padrão.
- **Som** sem estalo: tira só o excesso com emenda, silêncio suave quando atrasa, ajuste de ±0,5% mantido (D-180).
- **Voltar no tempo**: a foto acima de 1 ms três vezes passa a ser a cada 60 quadros (D-181); a do SNES caiu de 1,37 para 0,03 ms.
- **Log** gravado a cada 5 s, ao sair e ao travar (D-182). **LTO** no Release do Switch e nos testes do ARM64 (D-183).
- **Pré-converter** visível na barra lateral e no rodapé, também no portátil (`so_dock_ou_carregando=0`, D-184).
- O log diz se abriu **como aplicativo ou como applet**, com os quadros lentos e as faltas de som do jogo (D-185);
  o **Mostrar FPS** traz o FPS, os ms do núcleo e o clock da CPU (D-186).
- **PSP**: o `cube.pbp` saía de tela preta; agora o cubo gira (D-187, teste `headless-psp-cubo`).

## Prompt U1: botões e filtros (25/12/2026; ainda não está na release: quem republica a v0.3 é o Prompt U3)

- **Controles** na barra lateral (D-195 a D-199): cada botão do console com o nome dele (A, B, Start, ×, ○...) e a tecla do
  Switch ligada; A e o próximo botão troca, Y deixa sem; o analógico vale como direcional. **Atalhos** do RH-Emu com até 2
  botões: abrir o menu, salvar e carregar estado, avanço rápido (3×) e voltar no tempo. Chaves `botao.*` e `atalho.*` nas
  camadas de sempre ("Vale para"), "Voltar ao padrão" por nível. O menu nunca fica sem atalho e **segurar − e + por 3 s abre
  sempre**; uma tecla com duas funções pede confirmação. Código em `src/app/controles.*`.
- **Filtros** (D-200 a D-204): Sem filtro, Nítido, Suave, FSR 1, Linhas de TV, TV de tubo, TV de tubo leve e Tela de portátil
  (GB, GBC, GBA e DS), com intensidade em 3 níveis, num passo só do `jogo.frag` (`src/video/tv.glsl`, escrito aqui). O OpenGL
  de reserva tem os mesmos, menos o FSR 1 (que lá vira Nítido, com aviso). Prévia na barra e "Filtro: voltar ao padrão".
  Estimativa no Tegra X1 (`tools/medir-filtros.sh`, `desempenho.md`): os novos de 0,4 a 1,6 ms no portátil; o FSR 1 passou
  de 6,6 para 3,4 ms (o EASU desenha no máximo 409.600 pontos no portátil e um passo suave estica).
- O RhOS antigo só tinha FSR 1, pixel nítido e suave (D-200).
- Conferido na nuvem: bateria completa do PC (100 de 100) e o RH-Emu do `main` verde no `ee86bb4`
  ([run 51822408804](https://github.com/Rholow/rhos/actions/runs/51822408804): PC, ARM64, Windows e Switch).

## v0.4, Prompt 1: sem perder nada ao fechar, e medidas no console (25/12/2026; ainda sem release, a versão segue 0.3.0)

- **Fechar pelo HOME salva** (D-230): `appletLockExit` na abertura; o pedido de saída fecha o jogo pelo caminho normal (save,
  "onde parou", conquistas, clock devolvido, log) e só então `appletUnlockExit`.
- **Clock sempre devolvido** (D-231): marca em `cache/clock-forcado.txt`, desfeita na abertura seguinte; o tratador de
  exceção tenta devolver por uma thread de socorro, sem travar.
- **Foco e sono** (D-232): sem o foco o jogo para como na pausa (som descendo, save, clock devolvido); na volta, som do
  silêncio, ritmo do zero e clock de novo.
- **Gravação no Switch** (D-233): `fsync` também no Switch e, na leitura, o `.tmp` inteiro quando o final sumiu.
- **Applet com limite por console** (D-234): pico de memória medido por núcleo; no Álbum, um console que não cabe não abre e
  explica o "segure R"; os 2D abrem sempre.
- **Raiz do RSP** sem o laço de 1 em 1 (D-235); **testes sem `tests/externos` pulam com 77** (D-239).
- **`medidas.txt`** com uma linha por partida (D-236), **Teste de velocidade** no menu da lista com o `teste-velocidade.txt`
  (D-237; estimativas novas: PS1 8,8 ms, PS2 `ps2.iso` 129,6 ms, GBA 0,5 ms) e a **espera da placa** no "Mostrar FPS" (D-238).
  O RH Transfer pega os dois arquivos (D4-1).
- **Job "PC com ASan e UBSan"** no `rhemu.yml` (D-240, `tools/compilar.sh asan`), sem segurar o build do pack; achados em
  D-241 e seguintes.

## v0.4, Prompt 2: tradutor sem gastar tempo em laço de espera (25/12/2026; ainda sem release, a versão segue 0.3.0)

- **Laços de espera pulados** (D-245 a D-248 e D-258; `src/core/jit/espera.*`) no GBA, DS (duas CPUs), N64, Dreamcast, Saturn
  (dois SH-2), PS1 e PSP: o bloco, ou o laço de 2 ou 3 blocos, que só espera anda um número inteiro de voltas até o próximo
  evento. Registradores, ciclos, imagem e som ficam iguais aos de antes (nenhum hash mudou). Cada núcleo diz em
  `Mapa::fixas` quais leituras de chip não têm efeito; de fábrica, nenhuma. `laco_espera=0` desliga; o modo de comparação
  roda todas as voltas. O PS2 segue com o `ocioso_` dele.
- **Status:** "Laços de espera: N achados; X ciclos pulados por segundo", por processador.
- **Gerador ARM64** (D-249 a D-257): nos nossos programas, −27% de instruções no ARM9 do DS, −5% no SH-4 e −5,5% no SH-2, fora
  a saída com destino conhecido (−9% no ARM9). `conta_arm64=1` conta as instruções por operação da IR (só no PC).
- **Estimativa no Switch a 1785 MHz, antes → depois** (`desempenho.md`): Dreamcast 16,1 → 3,5 ms, N64 (cubo) 54,7 → 29,4, DS
  13,2 → 11,9, Saturn 52,1 → 50,9; GBA, PS1 e PSP iguais (os programas de teste livres deles quase não esperam em laço).
- **Testes novos:** `espera-cpu` e `espera-{gba,nds,n64,dc,saturn,ps1,psp}`, e 12.000 blocos sorteados no `jit`, no PC e no ARM64.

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
| Teste no console | roteiro único `rhpack/docs/teste-final.md`, parte 7 (detalhe e linhas do log em `rhemu/docs/teste-final.md`) |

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
- **P-16** — Formatos `.cdi` e `.pbp` ainda não lidos (D-66, D-120).
- **P-17** — PSP comercial: `EBOOT.BIN` descriptografado (depende do dono, teste final).
- **P-18** — PSP: AAC, vídeo MP4, eco do SAS, fontes, rede; velocidade no Switch não medida.
- **P-19** — Chips de vídeo e som: N64, DS, Dreamcast e Saturn feitos (falta medir no Switch); 3DS na v0.4.
- **P-20** — PS2: nenhum jogo comercial testado, velocidade não medida, multitap, vibração, 9 diferenças do ps2autotests.
- **P-21** — Nuvem e conquistas nunca usadas com conta de verdade: no teste final (`rhpack/docs/teste-final.md`, 7g e 7h).
- **P-22** — Imagem do DS e um programa do EE que mudam só no build com ASan e UBSan (e o EE no valgrind); o job do
  ASan deixa `nds-cenas` e `ps2-cpu` de fora até fechar (v0.4, Prompt 1, D-241).
- **v0.4** — Nintendo 3DS; PSP: AAC e MP4; PS2: vibração e multitap; Saturn: troca de disco, segundo controle e cartucho de
  ROM; Dreamcast: Windows CE, segundo controle e `.cdi`; DS: Wi-Fi e microfone; N64: Rumble Pak e Transfer Pak. (RH Steam: pasta `rhsteam`.)
- Fechadas em 23/12/2026: P-2, P-3, P-4 e P-14.

## Regras que valem sempre

- Nada roda no PC do dono e nada é testado no Switch entre fases: um teste só, depois da release (`teste-final.md`);
  cada fase acrescenta a sua seção nele.
- Nunca jogos, BIOS, firmware, `prod.keys` ou outra chave no repositório, nos logs, no cache ou no zip; só programas
  de teste livres (`tests/baixar-externos.sh`). Nada de loja de jogos comerciais.
- Terceiros só da página original no GitHub, com licença conferida e origem em `docs/origem.md`.
- Decisões sem perguntar vão para `decisoes.md` (D-175 em diante; do pack, `rhpack/docs/decisoes-v0.4.md`); o que
  falta, para `pendencias.md`. Ao fim de cada item: `git pull --rebase`, commit e push no `main`.
- O cache de tradução é pessoal e nunca vai para a nuvem nem para o pacote.

## Próximo passo

Os **Prompts 1 e 2 da v0.4** estão feitos (o `rhemu.yml` verde no `b86c670`, [run 51863881876](https://github.com/Rholow/rhos/actions/runs/51863881876): PC, ARM64, Windows, Switch e o ASan com os 104 testes) (D-230 a D-241 e D-245 a D-258; D-242 a D-244 e D-259 sem uso). A versão segue 0.3
(RH-Emu 0.3.0) até o Prompt 7, sem release. Agora: o **próximo prompt da v0.4**; a P-22; e,
no teste no console, a parte 9b do `rhpack/docs/teste-final.md` (fechar pelo HOME, Status Monitor e Teste de velocidade no
portátil e na TV), com o `teste-velocidade.txt` e o `medidas.txt` mandados para o Claude acertar as estimativas do
`desempenho.md`. Depois, a escolha do dono entre os caminhos da D-189 (N64 e Saturn continuam longe dos 60) e o 3DS.
