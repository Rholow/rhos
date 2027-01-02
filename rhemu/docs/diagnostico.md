# Diagnóstico do RH-Emu antigo (o `rhos-emu` do RhOS)

Feito em 17/12/2026 lendo, **só para consulta**, a pasta `RhOS` do Google Drive (documentos de projeto,
memórias das sessões e registros de partidas do console). Nada foi criado, alterado ou apagado no Drive.
O código-fonte do RhOS não está legível no Drive (só no `ubuntu-backup.tar.gz` de 68,6 GB; ver
`pendencias.md`, P-1). Por isso cada resposta diz de onde veio e o que ficou sem conferir.

Fontes principais: `12-emuladores.md`, `12.1` a `12.12`, `13-alfa27.md`, `13.1` a `13.13`, `15-barra.md`,
`10-otimizacoes-3.md`, `11-aplicativo-estresse.md`, memórias `MEMORY.md`, `rhos-emuladores-componentes.md`,
`rhos-alfa27-teste.md`, `rhemu-pc.md`, o registro da partida do God of War II de 12/12
(`1797068416-emu-..._ps2_God_of_War_II_.txt`) e o `RESUMO.txt` da coleta de 03/12. Para a licença e os
JITs do ARMSX2, li também as páginas públicas `github.com/ARMSX2/ARMSX2` (raiz, `pcsx2/`,
`pcsx2-libretro/`) e `github.com/PCSX2/pcsx2` (raiz).

## a) O núcleo do PS2 é próprio ou derivado? Licença de cada parte

**Não é próprio. É o ARMSX2, que é derivado do PCSX2**, usado como núcleo libretro.

- O RhOS carrega o núcleo `armsx2` (o registro da partida de 12/12 diz `emu_nucleo=ARMSX2 46f1575`),
  fixado por commit em `manifest/components.yaml` e compilado por `componentes/emu/ps2.sh` (doc 12.10).
- O próprio ARMSX2 diz, no README: *"a free and open-source PlayStation 2 (PS2) emulator based on PCSX2"*.
  O GitHub mostra o repositório como *"forked from PCSX2/pcsx2"*. Não há menção a Play!, AetherSX2 nem
  outro emulador.
- Os documentos do RhOS confirmam que o código é o do PCSX2: `VMManager`, `Catalog/PatchRepo`,
  `HTTPDownloader`, `LnxMisc.cpp`, `.pnach` e a pasta `bios/pcsx2/`.
- O plano do PC antigo (`rhemu-pc.md`) trocaria o ARMSX2 pelo **LRPS2** (outro núcleo libretro derivado do
  PCSX2). Esse plano ficou em espera e nada foi feito.

| Parte | Origem | Licença | Como foi conferido |
|---|---|---|---|
| Núcleo ARMSX2 (EE, IOP, VU, GS, SPU2, CDVD etc.) | ARMSX2, fork do PCSX2 | **GPL-3.0** | página do GitHub (barra lateral "GPL-3.0 license" e arquivo `COPYING.GPLv3` na raiz). O texto da licença e os cabeçalhos de cada pasta **não** foram lidos |
| PCSX2 (de onde o ARMSX2 veio) | PCSX2 | **GPL-3.0** | página do GitHub e o README do PCSX2 dentro de `pcsx2/` |
| Ponte libretro (`pcsx2-libretro/`: `Main.cpp`, `link.T`) | ARMSX2 | a do repositório (GPL-3.0) | página do GitHub; a pasta não tem licença própria |
| Patches do RhOS (`0001` avisos só no log, `0002-rhos-nucleo-enxuto`, `0003-rhos-trapacas`) | RhOS | modificam código GPL-3.0; distribuídos junto, seguem a GPL-3.0 | docs 12.10 e 13.4c |
| Dependências estáticas dentro do `.so`: shaderc (glslang, SPIRV-Tools), SDL3, libpng, libjpeg-turbo, libwebp, zstd, lz4, freetype, zlib-ng, plutovg/plutosvg | projetos de terceiros, nas versões que o ARMSX2 fixa para o Android | licenças próprias de cada projeto (permissivas: Apache-2.0, zlib, BSD, MIT, FTL…) | **não conferido** nesta leitura: anotado como a conferir antes de reaproveitar qualquer parte (D-23) |
| Coleções de trapaças `.pnach` (shadowninja826, xs1l3n7x) | terceiros | **nenhuma licença declarada** (doc 13.4c) | por isso o RhOS só baixava o arquivo do jogo aberto, nunca embutia |
| `rhos-emu` (Rust) e o resto do RhOS | RhOS (do dono) | nenhuma licença declarada nos documentos; o repositório é privado | — |
| rcheevos (RetroAchievements), usado pelo `rhos-emu` | RetroAchievements | não citada nos documentos | a conferir quando entrar no RH-Emu |

**Consequência para o RH-Emu:** o PS2 do RH-Emu é próprio (tradutor universal, D-1/D-3) e não copia código
do ARMSX2/PCSX2. Se algum dia for preciso aproveitar um trecho deles, o RH-Emu inteiro passa a ser
GPL-3.0. Isso fica anotado em D-21.

## b) Existe JIT ARM64 para EE, IOP, VU0 e VU1, ou só interpretador?

**Existe JIT ARM64 para todos eles no ARMSX2.** O RhOS não tem nenhum JIT próprio: o `rhos-emu` só chama o
`retro_run` do núcleo.

- **O que o próprio ARMSX2 diz** (README da raiz, "Current status"): *"EE, VU (COP2, mVU, VU1), IOP jits
  fully complete with extensive unit test framework"*. Ou seja:
  - **EE** (R5900): JIT;
  - **IOP** (R3000A): JIT;
  - **VU0**: JIT, tanto no modo macro (COP2) quanto no microVU;
  - **VU1**: JIT (microVU).
- O mesmo README explica a diferença para o PCSX2 original. O PCSX2 tem uma versão ARM64 só com
  interpretador, e os recompiladores dele (EE, IOP, VU0, VU1 e a memória rápida vtlb) são só para x86-64.
  O ARMSX2 existe para preencher essa lacuna (a pasta `pcsx2/arm64` aparece ao lado de `pcsx2/x86`).
- **O que o console mostrou** (registro do God of War II, 12/12). Estas threads do núcleo apareceram:
  - `CPU Thread`: 57% (EE);
  - `GS`: 31%;
  - `MTVU`: 20%. É o VU1 numa thread própria, a opção "multi-threaded VU1" do PCSX2;
  - `VU1 vu-aot comp` e `VU1 cache write`: um compilador do VU1 **adiantado (AOT) com cache em disco**;
  - `GS compile` e `GS cache writer`: compilação de sombreadores do GS, com cache.
- **Não conferido:**
  - Se o commit fixado no RhOS (`46f1575`) já tinha todos esses JITs. O README lido é o do `master` de hoje.
  - Os nomes dos arquivos dos recompiladores. A listagem de `pcsx2/` veio cortada e as pastas `arm64` e
    `x86` não foram abertas.
  - O "vu-aot" só aparece no registro do console, não no README.
- **Por que o PS2 era lento mesmo com JIT** (GoW II a 21,8–27 FPS, 576 travadas em 2 min, 168 delas por
  sombreador novo, 304 xruns):
  - o EE ocupava um núcleo inteiro da CPU;
  - os sombreadores eram compilados durante o jogo (shaderc → SPIR-V → pipeline Vulkan do NVK);
  - o som seguia o ritmo da thread do núcleo (o `retro_run` só repete o quadro).

  Esse é o motivo do tradutor próprio com cache em disco e dos ubershaders no RH-Emu (`PLANO.md`).

## c) Onde o código depende do RhOS ou do Linux

A tabela completa, recurso por recurso, está em `recursos.md` (coluna "Depende do RhOS?"). Os pontos de
dependência, agrupados:

| Grupo | Dependência | Onde aparece | No RH-Emu |
|---|---|---|---|
| **Núcleos** | `dlopen` de `.so` libretro, glibc, libstdc++, libudev; compilados para `cortex-a57` sem LSE | `emu/src/libretro.rs`, `componentes/emu/` | Núcleos próprios, ligados ao executável (o `.nro` não carrega `.so`) |
| **Imagem** | Wayland: frame callback, dmabuf (imagem sem cópia), viewporter; Mesa do RhOS (nvc0 para GL/GLES, NVK para Vulkan) | `emu/src/gpu.rs`, `gpu_vk.rs`, `ritmo.rs` | Switch: deko3d/OpenGL + `nwindow`; PC: Vulkan + SDL3 |
| **Ampliação e FSR** | Feitos **no compositor do RhOS** (`compositor/src/fsr.rs`, `auto.rs`, `drm.rs`); a resolução automática usa um patch do kernel (`gpu_busy`) | compositor, kernel | Passes de sombreador dentro do próprio app; a resolução automática mede o próprio tempo de GPU |
| **Som** | ALSA (`lib/alsa`) com PipeWire a 48 kHz | `emu/src/reamostrar.rs`, `lib/alsa` | `audout` (Switch) e SDL3 (PC); o reamostrador é portável |
| **Entrada** | Controles virtuais "RhOS Controle"/"RhOS Sistema" (evdev), vibração repassada aos Joy-Cons | não citado | `hid` da libnx; SDL3 no PC |
| **Barra lateral e canal** | Arquivos em `/run/rhos/jogo/` (tmpfs): `config`, `velocidade`, `velocidade-real`, `voltar`, `voltar-pedido`, `emu-estado`, `emu-pedido`, `fps-atual`; a barra é desenhada pela `rhos-ui` | `emu/src/barra.rs`, `ui/src/painel.rs` | Some: um programa só desenha o jogo e a barra |
| **Abrir e fechar** | `rhos-runtime` + `systemd-run --user` (`rhos-emu.service`), SIGTERM ao fechar, `nice`/`IOSchedulingClass` | `rhos-runtime` | O próprio app |
| **Nuvem** | Programa separado `rhos-nuvem`, chamado pelo `rhos-runtime` antes e depois do jogo; unidades `rhos-nuvem-subir-<pid>`; token em `/run/user/...` | `nuvem/`, `rhos-runtime` | Thread de baixa prioridade dentro do app, só fora do jogo |
| **Energia** | Perfis do `rhos-power` (clocks pelo kernel do RhOS) | `rhos-runtime`, `rhos-power` | Switch: `apm/pcv` quando o homebrew pode; PC: não se aplica |
| **Caminhos** | `~/.local/share/rhos/emu/{roms,saves,estados,config,cheats,capas}`, `~/.config/rhos/`, `~/.cache/rhos/`, `/usr/lib/rhos/` | todos | `sdmc:/switch/rhemu/...` e a pasta do app no PC |
| **Medida e coleta** | Medidor do `rhos-runtime`, coleta e RESUMO do `rhos`, MangoHud, `rhos-teste` | `system/rhos/src/` | Registro próprio do app (as mesmas chaves, para comparar) |

**Portáveis sem mudar a ideia** (só reescrita em C++): biblioteca e detecção do sistema; menu e páginas;
ajustes em camadas; estados com gravação atômica; velocidade (rodadas por quadro + orçamento);
voltar no tempo (diferenças XOR); reamostragem; RetroAchievements (rcheevos é C); leitura de `.cht` e
`.pnach`; lógica de sincronia da nuvem (3 md5); `medir`.

## d) Como os gráficos são desenhados

1. **2D** (NES, SNES, GB, GBA, MD, PS1 por software): o núcleo entrega a imagem pela CPU (callback de vídeo
   do libretro). O `rhos-emu` copia para um buffer Wayland. O compositor amplia: pixel nítido de fábrica,
   ou FSR/Suave.
2. **3D:** o núcleo desenha com a GPU pelo "hardware render" do libretro.
   - **GL/GLES pelo nvc0:** N64 (GLideN64 em GLES 3), DS.
   - **Vulkan pelo NVK:** PS2, 3DS e PSP (`ppsspp_backend=vulkan` na coleta).
   - A imagem vai ao compositor **sem cópia** (dmabuf). Se o dmabuf falha, o `rhos-emu` lê o framebuffer
     de volta ("com cópia").
3. **PS2 (ARMSX2):**
   - o GS desenha em Vulkan (`armsx2_renderer=Vulkan`; existe também o renderizador por software, com
     `armsx2_sw_threads=2`);
   - os sombreadores são gerados durante o jogo e compilados pelo shaderc embutido, com cache em
     `bios/pcsx2/cache`;
   - é a principal causa das travadas (168 de 576 no GoW II, com pior de 9,1 s).
4. **Ampliação final** (no compositor): viewporter, FSR 1 (EASU + nitidez), resolução automática pela
   "tela virtual" e limite de FPS. O compositor só desenha a janela do topo; com a barra aberta, desenha o
   jogo e, por cima, a interface (ABGR8888).
5. **Menu do HOME e páginas** são desenhados pelo próprio `rhos-emu` no quadro do jogo (texto com ab_glyph).
   A barra é da `rhos-ui`.

## e) Linguagem e sistema de build

| Peça | Linguagem | Build |
|---|---|---|
| `rhos-emu` (~14.000 linhas; 4,3 MB em aarch64 na alfa 27) | **Rust**; uma cola em C para o rcheevos (`emu/src/ra_lista.c`) | Cargo, cruzado para aarch64 no WSL (Ubuntu 24.04, `~/rhos`) por `componentes/emu/montar.sh`, com a conferência de instruções LSE (`verificar-lse.sh`) |
| `rhos-ui`, `rhos-compositor`, `rhos-runtime`, `rhos-nuvem`, `rhos`, `rhos-teste` | Rust (`lib/http` com ureq e rustls, `lib/nuvem`, `lib/alsa`) | Cargo; `componentes/<peça>/montar.sh` |
| Núcleos libretro | C/C++ de terceiros | `componentes/emu/nucleos.sh` (Makefile ou CMake de cada núcleo), três cadeias: "antiga" GCC 13, "gcc14" GCC 14 + LTO, "clang" Clang 23 + ThinLTO; `-mcpu=cortex-a57 -mno-outline-atomics -fno-semantic-interposition -fvisibility=hidden` |
| Núcleo do PS2 | C++ (ARMSX2) | `componentes/emu/ps2.sh`: Clang 23.1.6 + lld + ThinLTO, dependências estáticas nas versões do script Android do ARMSX2; 4 min 27 s; o `.so` pede só libc, libm, libstdc++, libgcc_s e libudev; 38,5 MB |
| Imagem do sistema | Containerfile + `image/build.sh` (ostree/bootc) | Pacote `RhOS_<versão>` com `Instalar RhOS.exe` |

## f) Saves e estados hoje, e como funciona o envio ao Google Drive

### Formato no console

- **Raiz:** `~/.local/share/rhos/emu/`.
- **Save do cartucho:**
  - `saves/<sistema>/<jogo>.srm` é a memória de save do libretro, crua, como o núcleo entrega;
  - o que o núcleo grava por conta própria fica em `saves/<sistema>/`: no PS2, o cartão de memória do
    ARMSX2. O formato e o tamanho desses arquivos **ainda não tinham sido vistos no cartão** (13.2,
    "Falta conferir").
- **Estados:**
  - `estados/<sistema>/<jogo>.state` (slot 1), `.2.state` a `.4.state` e `.auto.state` ("Continuar de onde
    parei");
  - o conteúdo é o bloco do `retro_serialize` do núcleo: formato de cada núcleo, que **não** serve para
    outro núcleo e pode não servir para outra versão do mesmo. No PS2, passa de 30 MB.
- **Como grava:**
  - `gravar_atomico`: escreve em `nome.tmp` e faz rename; em caso de falha, apaga o temporário;
  - estados e o save ao sair esperam o cartão (fsync do arquivo e da pasta);
  - o save periódico (30 s) não espera o cartão.
- **Ajustes:** `config/<sis>/<jogo>.conf`, `.controles.conf`, `controles.conf` e `.sistema.conf`.
  Ficam só no console: `.ds-video.conf` e `.pesado.conf`.
- **Cópias do "Desfazer" (M1):** feitas ao abrir o jogo. Cópias trocadas num conflito ficam em
  `~/.local/share/rhos/nuvem/antes/`.
- **Voltar no tempo:** só na memória (diferenças XOR, até 32 MB). Nunca no cartão.

### Envio ao Google Drive (`rhos-nuvem`, alfa 27)

1. **Login:** fluxo para dispositivos (QR de `google.com/device` + código), escopos `drive.file`,
   `openid` e `email`.
   - Só o token de renovação fica gravado, em `~/.config/rhos/nuvem` (0600).
   - O token de acesso fica em `/run/user/...` enquanto vale (~1 h).
   - O cliente OAuth do projeto "RhOS" (em produção) fica fora do Git (`~/rhos-stage/google/nuvem-cliente`).
     A página e a privacidade estão no `Rholow/rhos-site`.
2. **No Drive:** a pasta `RhOS/` espelha `saves/`, `estados/` e `config/` por sistema. A listagem usa um
   pedido por sistema (marca `sis` nas appProperties).
3. **Antes do jogo** (`rhos-nuvem baixar`, tela "Conferindo o save na nuvem…"):
   - só desce o que mudou na nuvem;
   - B joga sem esperar;
   - sem internet, abre com o save do console.
4. **Depois do jogo:** o `rhos-runtime` roda `systemd-run --user --nice=19 IOSchedulingClass=idle
   rhos-nuvem subir <rom>`.
   - O jogo entra na **fila** antes de começar e só sai dela quando sobe.
   - Se outro jogo abrir, o envio é parado (`systemctl --user stop rhos-nuvem-subir-*`) e o save sobe
     depois.
   - **Nada da nuvem roda com o jogo aberto.**
5. **Decisão (3 md5):** compara o md5 do console, o que o Drive informa (sem baixar) e o da última vez em
   que os dois estavam iguais (`base.tsv`):
   - só a nuvem mudou → desce;
   - só o console mudou → sobe;
   - os dois mudaram → conflito ("Usar o save deste console" / "da nuvem").

   Ajuste em conflito fica o do console, sem perguntar. Nada é apagado de nenhum lado.
6. **Envio:**
   - até 5 MB vai num pedido (multipart); acima disso, pelo envio retomável;
   - o md5 é conferido nos dois sentidos;
   - limite de 100 MB por arquivo; nomes com "cache", `.tmp` e `.parcial` nunca sobem;
   - os estados 1–4 vêm desligados de fábrica; o `.auto.state` sobe sempre.
7. **Registro:** `~/.local/share/rhos/nuvem/historico` (200 linhas) e as seções "Nuvem" e "Velocidade" no
   RESUMO.
8. **Defeito conhecido (teste de 12/12):** a primeira subida dava "conflito" (1 conflito no `.srm` do
   Rayman GBA). O dono confirmou que é erro da sincronia, não conflito real. A causa não foi achada; no
   RH-Emu, a primeira sincronia sem base tem de tratar "os dois iguais" e "só um lado existe" como "sem
   conflito".
9. **Nunca testado com a conta de verdade no console:** o login e a subida real ficaram para o console
   (13.1, 13.2). O teste de 12/12 é o único registro de uso.

## Resumo para o plano do RH-Emu

- O PS2 antigo é o ARMSX2 (GPL-3.0, derivado do PCSX2), já com JIT ARM64 para EE, IOP, VU0 e VU1.
  Mesmo assim, deu 22–27 FPS e centenas de travadas no GoW II: a lentidão vinha da compilação de
  sombreadores, do VU1 e do ritmo pelo som, não da falta de JIT. A medida de referência sai de
  `medir-fps.md`.
- Quase todos os recursos são portáveis. O que depende do RhOS é a "cola" entre programas: compositor,
  interface, systemd e `/run/rhos`. No RH-Emu tudo isso fica dentro de um app só.

## PS2: o que o jogo lê antes do SIF

Prompt P1 (D-634). O que um programa vê entre a partida e a ligação com o IOP, no RH-Emu, no Play! (`jpd002/Play-`, BSD, lido no código) e
no console (ps2tek e ps2sdk). "Igual" quer dizer que não há o que mudar. Nenhum valor desta tabela saiu de uma BIOS. Onde a fonte não diz o
valor do console, está escrito.

| O quê | RH-Emu | Play! | Console | Situação |
|---|---|---|---|---|
| `a0` na entrada | 0 | o ponto de entrada | não documentado; o crt0 não usa | diferente do Play!, sem mudança |
| COP0 Status | `70010C01` (IE, EIE, COP0 a 2) | IE e EIE ligados | IE e EIE ligados num programa | igual no que importa |
| COP0 PRId | `2E20` | não põe | `2Exx` no EE | sem mudança |
| COP0 Config | `440` | não põe | não conferido | anotado |
| RAM 0 a `7FFFF`: tabela de chamadas | **não existia**; agora em `80011F80`, com o par em `800002F0` | tabela própria em `80010000`, que `SetSyscall` enche | existe, e as bibliotecas procuram por ela | **corrigido** (D-626) |
| RAM 0 a `7FFFF`: o resto | zero, fora as armadilhas (`1008`), o DECI2 (`2000`) e a pilha | zero, fora as áreas dele | código do kernel | anotado: uma busca por código do kernel cai na saída de segurança (D-631) |
| Relógios 2 e 3 | **parados**; agora contando (o 2 pelo barramento, o 3 por linha), sem interrupção, até o jogo mexer | os dois contando | o kernel deixa os dois contando (pelo Play!, que cita SoulCalibur 3 e Ape Escape 2) | **corrigido** (D-634) |
| ROM `1FC00000` | **devolvia registradores de chip**; agora a BIOS do dono ou zero | a memória da BIOS, zerada | a BIOS | **corrigido** (D-634) |
| `SetupThread`, pilha -1 | fim da RAM menos 4 KB | igual | igual | igual |
| `SetupHeap`, `EndOfHeap` | começo da pilha ou base + tamanho | igual | igual | igual |
| `GetMemorySize` | 32 MB | 32 MB | 32 MB | igual |
| `MachineType` | 0 | `100` | 0 no console vendido | o nosso está certo |
| `GetOsdConfigParam` | inglês, 4:3, versão 1 | idioma do ajuste, versão estendida | o que o dono configurou | diferente do Play!, sem mudança |
| `SetGsCrt`, `GsGetIMR` | do GS | igual | igual | igual |
| `GsPutIMR` | devolve o valor de antes | não devolve nada | não conferido | anotado |
| `Deci2Call` | os quatro pedidos (D-566) | igual | igual | igual |
| `SetSyscall` | **só 132 a 251, sem escrever na RAM**; agora todos, na tabela e fora dela | menores que 100h | qualquer número, sem conferir | **corrigido** (D-626) |
| `FindAddress` (83h) | **não existia, devolvia 0**; agora procura | só a função que o jogo puser | procura palavra por palavra | **corrigido** (D-625) |
| `Copy` (5Ah) | copia | só a função que o jogo puser | posta pelas bibliotecas | igual no efeito |
| `GetCop0`, `iGetCop0` | **devolviam 0**; agora o registrador | o registrador | o registrador | **corrigido** (D-634) |
| Cache (`FlushCache` e outras) | sem efeito: não há cache a esvaziar | sem efeito | esvazia | igual no efeito |
| `GetEntryAddress` (5Bh) | **devolvia 0, mesmo com a função do jogo no lugar**; agora roda a do jogo | só a função que o jogo puser | posta pelas bibliotecas | **corrigido** (D-675) |
| `ResetEE` (1) e chamada 0 | **não existiam**; agora reinicia o que os bits pedem, e a 0 não faz nada | não conferido | reinicia o que os bits pedem | **corrigido** (D-682) |
| TLB (55h a 59h) | **devolvia 0**; agora guarda as 48 entradas e devolve o índice, com mapa fixo | mapa fixo, com tratador se o jogo puser um | TLB de verdade | anotado |

## PS2: as linhas do log desde o Prompt P2

Até 24 de cada uma por partida (D-678 a D-684). Tudo em hexadecimal, menos o N de "syscall N".

| Linha no `log.txt` | O que quer dizer |
|---|---|
| `PS2: a chamada 5b vai para a função do jogo em F, de P, volta para R` | o jogo trocou essa chamada e a função dele vai rodar |
| `PS2: GetEntryAddress (5B) de N: E` | o endereço que o jogo recebeu para a chamada N |
| `PS2: Copy (5A) para D, de O, T bytes` | o que o jogo copiou para a memória do kernel |
| `PS2: chamada 1 (ResetEE a0 7f) de P, volta para R` | o jogo reiniciou partes do EE; se P for um trecho nosso, a linha diz |
| `PS2: falta: EE: syscall N (PC P, ra R)` | uma chamada que o nosso kernel não tem, e quem a fez |
| `PS2: o tratador de INTC 11, relógio 2 em F já roda há X ciclos; o resto do console continua andando` | um tratador demorado; sozinha, não é defeito |
| `PS2: o tratador de ... em F não voltou em X ciclos; gira em P lendo R = V; foi interrompido (vez N de 3)` | o que ele espera é o registrador R; o resto está no `ps2-preso.txt` |
| `PS2: ... saiu da lista, e a causa foi desligada` | foi a terceira vez |
| `PS2: <motivo>; detalhes em ps2-preso.txt` | o jogo parou, e por quê |

