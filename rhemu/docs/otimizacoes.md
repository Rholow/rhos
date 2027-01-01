# RH-Emu — as otimizações de velocidade (Prompt O)

O que cada opção faz, de onde veio a ideia, em que consoles existe e o que pode sair errado. As decisões estão em `decisoes.md`, da D-475 em
diante; os tempos, em `desempenho.md`. O código comum fica em `src/core/otimiza.hpp` (o que os núcleos usam) e `src/core/otimizacoes.hpp`
(quem tem o quê, os modos e a lista por jogo).

**Regra que vale para todas:** nenhuma opção impede um jogo de abrir, nenhuma pula a CPU nem o som, e a conferência da placa, a volta sozinha
para o processador e a guarda da placa continuam ligadas com qualquer uma delas. Com tudo no **Exato**, a imagem e o som são os de antes,
byte por byte. Os testes `otimizacoes-placa-<console>` ligam cada atalho com a placa (num OpenGL por software) e a fazem falhar no meio: o jogo volta
para o processador e segue.

## A tabela do estudo

| Otimização | De onde veio | Consoles do RH-Emu | Risco para a compatibilidade |
|---|---|---|---|
| **Pular quadros** (`pular_quadros`) | PPSSPP (`FrameSkip`, `AutoFrameSkip`, `sceDisplay.cpp`), Flycast (`SkipFrame`, `AutoSkipFrame`, `ta_ctx.cpp`), Snes9x (`SkipFrames`, `RenderThisFrame`) e mGBA (`frameskip`) | todos | Baixo. Movimento menos liso. Um jogo que pinta uma tela uma vez só e para pode mostrar a de antes; um que lê a própria imagem recebe uma velha |
| **Velocidade da CPU do console** (`cpu_console`) | PPSSPP (`CPUSpeed`), PCSX2/ARMSX2 (`EECycleRate`), Flycast (`Sh4Clock`), Mupen64Plus (`CountPerOp`) | PS1, PS2, PSP, N64, DS, Dreamcast, Saturn; "Mais rápida" só no PS2, PSP e N64 | **Médio a alto.** Mais leve: o jogo pode ficar lento por conta própria, pular lógica ou travar. Mais rápida: pesa mais no Switch |
| **Pular efeitos de buffer** (`pular_efeitos`) | PPSSPP (`SkipBufferEffects`), GLideN64 (`FrameBuffer.cpp`), Flycast (`RenderToTextureBuffer`), PCSX2 (`GSTextureCache.cpp`) | PSP, PS2, N64, Dreamcast | **Médio.** Reflexos, sombras, telões, retratos e minimapas somem ou mostram imagem velha |
| **Pular leituras da placa** (`pular_leituras`) | PPSSPP (`SkipGPUReadbackMode`), PCSX2 (`HWDownloadMode`), Flycast (`EmulateFramebuffer`), GLideN64 (`Config.h`, cópia da cor para a RAM) | PSP, PS2, N64, DS, Dreamcast, Saturn | **Médio.** Efeitos que usam a própria imagem ficam um quadro atrasados ou errados. No N64, o que a CPU escreve por cima de um desenho ainda na fila pode sair na ordem trocada |
| **Cache de texturas preguiçoso** (`textura_preguicosa`) | PPSSPP (o cache que confere menos as texturas que não mudam) | PSP | Baixo. Uma textura animada pode demorar até 8 quadros para trocar |
| **Pular quadros repetidos** (`pular_repetidos`) | PPSSPP (`RenderDuplicateFrames`), PCSX2 (`SkipDuplicateFrames`) | PSP, PS2 | Nenhum conhecido: só não monta de novo a mesma imagem |
| **Leitura de disco rápida** (`disco_rapido`) | PCSX2 (`fastCDVD`, `CDVD.cpp`), Flycast (`FastGDRomLoad`, `gdromv3.cpp`), PPSSPP (`IOTimingMethod`) | PS1, PS2, PSP, Saturn, Dreamcast, cartão do DS | Baixo a médio. Jogos que contam com a demora do disco: vídeo do PS1 sem som XA pode acelerar |
| **Resolução interna** (`resolucao`) | todos os de 3D | Dreamcast (0,5x, 1x e 2x) | Nenhum para o jogo. 2x pesa até 4 vezes mais na placa: só vale na TV |
| **Vídeo em outro núcleo** (`video_thread`) | melonDS (desenho 3D em outra thread), PCSX2 (MTGS) | PS2, PSP, N64, DS, Dreamcast, Saturn | Nenhum: a imagem, o som e os estados são os mesmos (Prompts 5 e PS2) |
| **Lista por jogo** | PPSSPP (`assets/compat.ini`), PCSX2 (`GameIndex.yaml`) | PSP e PS2 com dados; o formato serve a todos | — |

Nas opções do melonDS e do PCSX2 (nos commits lidos) não há pulo de quadros para jogo lento: o do DS e o do PS2 são desenho nosso.

### Commits lidos

| Projeto | Commit | Licença | O que entrou |
|---|---|---|---|
| `hrydgard/ppsspp` | `ab9a03461816a02d56abe3f62a17453b9986b5cc` | GPL 2.0 ou mais nova | dados do `compat.ini` (códigos de jogos); nenhum código |
| `PCSX2/pcsx2` | `2e19051c7a7b3f4befb99dd02e2e18bf7bf7d7df` | GPL 3.0 | dados do `GameIndex.yaml` (códigos de jogos); nenhum código |
| `ARMSX2/ARMSX2` | `241f9aa1709b9422ee2a4a388d1a73311dd66cbc` | GPL 3.0 | só consulta |
| `melonDS-emu/melonDS` | `068ef39083b4983819ee4ee25c748ff4be59f049` | GPL 3.0 | só consulta |
| `flyinghead/flycast` | `fca27f0acddac84e997ecf4bfb2e6e12a8df8ecc` | GPL 2.0 | só consulta |
| `mupen64plus/mupen64plus-core` | `eb403312affbf1e17ad3338367e9a998b2dc90a0` | GPL 2.0 | só consulta |
| `gonetz/GLideN64` | `a04081ad6a966a9413bea63a55f502e0dc98bb18` | GPL 2.0 | só consulta |
| `snes9xgit/snes9x` | `e466fef5b122825090097eb78370638d554fd492` | própria, não comercial: **incompatível** | só a ideia; nada copiado |
| `mgba-emu/mgba` | `1bc75c169125bd3114a5487fd93e4fd871282c2b` | MPL 2.0 | só consulta |

### O que o RhOS antigo tinha

Nos ramos antigos só há o sistema (kernel, energia, memória): uma busca por pulo de quadros, `frameskip`, `EECycleRate` e parecidos não acha
nada. O `rhos-emu` era descrito em `recursos.md`: o **vigia de jogo pesado** (nº 13) media o núcleo e subia um "nível de otimização", e a
**resolução automática** (nº 27) baixava a tela quando a placa não dava conta. O pulo automático faz o papel do primeiro, quadro a quadro; o
segundo dependia do compositor e de um remendo no kernel do RhOS, e não foi trazido.

## Como cada uma funciona aqui

- **Pular quadros.** Nos 2D, a unidade é o quadro: a CPU, o som e as interrupções andam igual e só as linhas não são pintadas. Nos 3D que
  desenham na memória (PS1, PS2, PSP, N64), a unidade é *o que vai para um dos buffers da tela*: o que é pintado fora da tela sai sempre, e a
  tela repete a última imagem inteira. No **Automático**, o app conta se o quadro passou do tempo; só então o núcleo pula, no máximo 3
  seguidos, e para sozinho quando a folga volta. Um jogo que cabe no tempo nunca pula. Não pulam: o que usa um buffer só e o que mostra um
  lugar da memória em que ninguém pinta direto (não há como saber de que quadro ele é).
- **Velocidade da CPU.** Mais leve conta 11/8 do tempo por ciclo, Muito mais leve 2, e Mais rápida 3/4. Os relógios, o som e a tela do console
  não mudam: só cabe menos (ou mais) programa em cada quadro.
- **Leituras.** Em vez de esperar a fila ou a placa, o jogo lê o que já está na memória. A troca de tela e o estado salvo esperam sempre.
- **Texturas.** Só a textura que ficou igual por um tempo passa a ser conferida de 8 em 8 quadros.
- **2x** só existe na TV: no portátil volta sozinho para 1x.

## Onde não entrou, e por quê (a opção não aparece na tela)

| Opção | Onde não | Motivo |
|---|---|---|
| Pular leituras | PS1 | o PS1 pinta no processador, na mesma thread: não há o que esperar |
| Pular efeitos | PS1, DS, Saturn | o desenho vai para a tela; não há buffer de efeito separado para pular |
| Texturas preguiçosas | PS2, N64, Dreamcast | o PS2 lê a memória do GS direto; o N64 desenha da TMEM; o Dreamcast só manda de novo as páginas em que o jogo escreveu, sem hash |
| Quadros repetidos | os outros | montar a tela neles custa pouco, ou o quadro é pintado linha a linha |
| Resolução interna | PSP, PS2, N64, DS, Saturn | o desenho lê e escreve a memória do console no tamanho original (e é conferido assim contra o processador): outra escala quebraria os jogos que leem a imagem |

## Os modos

| | Exato | Equilibrado | Rápido |
|---|---|---|---|
| De fábrica em | NES, SNES, GB, GBC, GBA, Mega Drive, Master System, Game Gear | PS1, PS2, PSP, N64, DS, Dreamcast, Saturn | — |
| Pular quadros | Desligado | Automático | Automático |
| Velocidade da CPU | Normal | Normal | Mais leve |
| Texturas preguiçosas, quadros repetidos | Não | Sim | Sim |
| Leitura de disco rápida | Não | só PSP e DS | Sim |
| Pular efeitos, pular leituras | Não | Não | Sim |
| Resolução interna | 1x | 1x | 1x |
| Vídeo em outro núcleo | Sim | Sim | Sim |

O vídeo em outro núcleo fica ligado também no Exato porque o resultado é idêntico. Quem manda, em ordem: a escolha do dono (jogo, depois
console, depois todos, depois `rhemu.ini`), a lista por jogo e, por fim, o modo. No Exato a lista não entra.

## A lista por jogo

`config/otimizacoes-jogos.txt` vai dentro do RH-Emu; um arquivo igual em `sdmc:/switch/rhemu/otimizacoes-jogos.txt` vale por cima dele. O
formato está no começo do próprio arquivo. Para atualizar os dados: `tools/gerar-otimizacoes-jogos.py <compat.ini> <commit> <GameIndex.yaml>
<commit>` (troca só a parte gerada; as nossas ficam em cima). Os códigos desses dois dizem do que o jogo **precisa** no emulador de
origem; que a mesma opção sirva aqui é uma suposição razoável, não um teste nosso.

## O 3DS, quando entrar

| Otimização | Vai precisar? |
|---|---|
| Vídeo em outro núcleo | **Sim, desde o começo**: dois ARM11, o DSP e a PICA200 não cabem num núcleo do Switch |
| Pular quadros (automático) | **Sim**, por tela: a de baixo muda pouco em muitos jogos |
| Pular leituras da placa | **Sim**: os jogos copiam a imagem entre a VRAM e a memória o tempo todo (`DisplayTransfer`), e esperar a placa a cada cópia custa caro |
| Texturas preguiçosas | **Sim**: as texturas ficam na memória comum e são conferidas por hash |
| Velocidade da CPU | **Sim**, com "Mais rápida" para os jogos que usam o clock do New 3DS |
| Quadros repetidos | Sim: muitos jogos rodam a 30 |
| Pular efeitos | Talvez: sombras e contornos são feitos em buffers à parte |
| Resolução interna | Sim, 1x e 2x (a tela é de 400x240); desenhar na placa com escala tem de ser previsto desde o primeiro dia |
| Leitura rápida | Pouco: o cartão já é rápido |
| Sombreadores em cache | **Sim**, e não está nesta lista: a PICA200 tem programa de vértice, e compilar na hora causa engasgos |
