# Desempenho do RH-Emu (Prompt 9B, 25/12/2026; v0.4 no Prompt 7, 26/12/2026; v0.4.2 no Prompt F2, 01/01/2027)

Medido na nuvem com `tools/medir-desempenho.sh` (no Actions: `rhemu.yml` com `medir=true`, job "Medição de
desempenho"), só com ROMs e demos de teste livres (`tests/baixar-externos.sh`), 600 quadros cada. Nada de jogo
comercial.

- **PC:** ms médios por quadro no `rhemu-headless` (x86-64, na máquina da nuvem: serve para comparar antes e depois,
  não para o Switch).
- **ARM64:** instruções por quadro contadas no qemu (`qemu-aarch64` com o plugin `libinsn`): (rodada de 600
  quadros − rodada de 0) ÷ 600. Estimativa no Switch: ÷ 1,9 bilhão por segundo a 1785 MHz (o clock que o RH-Emu pede
  nos jogos 2D sem FSR, D-178). É uma estimativa: não conta cache nem memória, e o 3D que vai para a placa de vídeo
  (PSP, PS2, N64 com `video3d=placa`) não entra.
- **SNES depois:** a PPU desenha noutra thread (D-188). No qemu as duas threads se misturam, então conta-se tudo numa
  thread (`ppu_thread=0`) e só a CPU (`ppu_desenho=0`); o tempo no Switch é o da parte maior (o caminho mais longo).

"Antes" é o commit `7d1b396` (antes do Prompt 9B); "depois", o `adfb49d`.

## v0.4.1 → v0.4.2 por console (Prompt F2, 01/01/2027)

O job "Medição de desempenho" (`rhemu.yml` com `medir=true`, 600 quadros por programa de teste livre, nenhum jogo comercial) rodou no
`0368cac` ([run 53125806525](https://github.com/Rholow/rhos/actions/runs/53125806525)), que tem o código do RH-Emu 0.4.2, nos três modos.
A conta é a estimativa no Switch a 1785 MHz (instruções ARM64 no qemu ÷ 1,9 bilhão por segundo), com o desenho pelo processador. Nos consoles
com vídeo noutra thread, vale a parte maior (CPU ou vídeo).

A v0.4.1 tinha um modo só, que dá o mesmo resultado do **Exato**, e o código de velocidade da v0.4. A coluna dela vem do
[run 51934143976](https://github.com/Rholow/rhos/actions/runs/51934143976). Nos programas novos, vem das colunas "antes" dos Prompts 5, 6 e
PS2, medidas no código da v0.4.1. Os três modos deram os mesmos números do Prompt O (run 53091614550): com o mesmo código, a conta do qemu
não muda de uma rodada para outra.

| Console | Programa | v0.4.1 (ms) | v0.4.2 Exato | Mudou | v0.4.2 Equilibrado | v0.4.2 Rápido | 60 FPS (16,7 ms)? |
|---|---|---|---|---|---|---|---|
| NES | 240pee.nes | 3,4 | 3,4 | 0 | 2,4 | 2,4 | sim, com folga |
| Game Boy | gb240p.gb | 5,5 | 1,7 | −69% | 1,4 | 1,4 | sim, com folga |
| Game Boy Color | ucity.gbc | 12,4 | 2,6 | −79% | 2,2 | 2,2 | sim, com folga |
| Game Boy Advance | 240pee_mb.gba | 2,4 | 2,4 | 0 | 0,8 | 0,8 | sim, com folga |
| Master System | SMSTestSuite.sms | 1,6 | 1,6 | 0 | 0,7 | 0,7 | sim, com folga |
| Mega Drive | cubo.md | 3,2 | 3,2 | 0 | 2,7 | 2,7 | sim, com folga |
| SNES | MonsterFarmJump.sfc | 8,4 | 8,4 | 0 | 8,0 | 8,0 | sim, com folga |
| SNES, SA-1 | sa1-carga.sfc | 12,9 | 7,2 | −44% | 7,1 | 7,1 | sim, com folga |
| SNES, SuperFX | gsu-carga.sfc | 16,1 | 9,3 | −42% | 9,2 | 9,2 | sim |
| PlayStation | teste.cue (o do Teste de velocidade) | 8,9 | 9,0 | 0 | 9,0 | 6,0 | sim, com folga |
| PlayStation 2 | ps2.iso (o do Teste de velocidade) | 30,6 | 6,0 | −80% | 6,0 | 6,0 | sim, com folga |
| PlayStation 2 | ps2-jogo.iso (carga de jogo, nossa) | 277,8 | 39,0 | −86% | 10,4 | 10,4 | no Equilibrado e no Rápido; pela placa, nos três |
| PSP | celshading.pbp | 20,5 | 11,4 | −44% | 3,0 | 3,0 | sim |
| PSP | blend.pbp | 10,4 | 9,6 | −8% | 2,7 | 2,7 | sim |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 29,5 | 22,0 | −25% | 22,0 | 21,9 | só com a placa (padrão no Switch) |
| Nintendo 64 | rsp.z64 (nosso, RSP sem descanso) | 106,4 | 51,2 | −52% | 51,2 | 39,2 | não: é o pior caso, montado para isso |
| Nintendo DS | teste.nds | 11,9 | 7,8 | −34% | 7,6 | 5,4 | sim, com folga |
| Dreamcast | teste.elf | 3,5 | 3,3 | −6% | 3,3 | 3,3 | sim, com folga |
| Saturn | teste.cue | 49,8 | 45,7 | −8% | 11,7 | 11,9 | no Equilibrado e no Rápido; pela placa, nos três |

- **De onde vem cada ganho no Exato:**
  - GB e GBC: os passos quietos juntos (D-418);
  - SA-1 e SuperFX: os chips traduzidos (D-419, D-421);
  - PS2: os laços de espera na RAM e o desenho do Prompt PS2 (D-442 a D-448);
  - PSP, DS, Dreamcast e Saturn: o vídeo noutra thread (Prompt 5);
  - N64: o RDP noutra thread e o RSP traduzido (D-416, D-423, D-424);
  - NES, GBA, SMS, Mega Drive, SNES sem chip e PS1 não tiveram trabalho de velocidade no Exato.
- **Equilibrado e Rápido:** os números mostram o quanto o pulo de quadros *pode* aliviar num jogo lento, porque o headless marca todo quadro como
  atrasado. Num jogo que cabe no tempo, nada é pulado, e o resultado fica como no Exato. A explicação está na seção do Prompt O, logo abaixo.
- **Fora da conta:** a placa de vídeo, a memória e o cache do Switch. O número real vem do Teste de velocidade no console, no roteiro do
  `teste-final.md`.
- **Linhas que não se comparam direto:**
  - o `ps2-jogo.iso` da v0.4.1 (277,8) é numa thread, com o desenho pelo processador de antes do Prompt PS2; os 39,0 de hoje são a parte
    maior (CPU 12,6 + metade do GS 39,0);
  - as duas linhas de chip do SNES na v0.4.1 são numa thread (a PPU desses programas pesa de 0,4 a 1,6 ms).

## Prompt O: Exato, Equilibrado e Rápido (01/01/2027, novo na v0.4.2)

Milissegundos por quadro estimados no Switch a 1785 MHz (instruções ARM64 no qemu ÷ 1,9 bilhão por segundo), 600 quadros por programa, com o desenho
pelo processador. Entre parênteses, CPU + vídeo em paralelo; o número da frente é a parte maior. Medido no
[run 53091614550](https://github.com/Rholow/rhos/actions/runs/53091614550) com `tools/medir-desempenho.sh --modo`. Um quadro a 60 FPS tem 16,7 ms.

**Como ler:** nos modos Equilibrado e Rápido o headless diz ao núcleo que todo quadro está atrasado (`--atrasado`), e o pulo automático trabalha no
máximo: 3 de cada 4 quadros sem desenhar. A tabela mostra quanto o modo *pode* aliviar num jogo lento, com a imagem mudando menos vezes. Um jogo que
cabe no tempo não pula nada e fica como no Exato. Nos consoles 2D a fábrica é o Exato.

| Console | Programa | Exato | Equilibrado | Rápido |
|---|---|---|---|---|
| NES | 240pee.nes | 3,4 | 2,4 | 2,4 |
| Game Boy | gb240p.gb | 1,7 | 1,4 | 1,4 |
| Game Boy Color | ucity.gbc | 2,6 | 2,2 | 2,2 |
| GBA | ucity-advance.gba | 2,2 | 1,0 | 1,0 |
| GBA | 240pee_mb.gba | 2,4 | 0,8 | 0,8 |
| Mega Drive | estrelas.md | 3,0 | 2,1 | 2,1 |
| Mega Drive | cubo.md | 3,2 | 2,7 | 2,7 |
| Master System | SMSTestSuite.sms | 1,6 | 0,7 | 0,7 |
| SNES | MonsterFarmJump.sfc | 8,4 (6,6 + 8,4) | 8,0 (6,6 + 8,0) | 8,0 (6,6 + 8,0) |
| SNES | Perspective.sfc | 6,5 (6,5 + 2,4) | 6,4 (6,4 + 0,6) | 6,4 (6,4 + 0,6) |
| SNES | Axel-F.sfc | 5,0 | 4,9 | 4,9 |
| SNES | GSU8BPP256x192FillPoly.sfc | 7,1 (7,1 + 2,6) | 7,0 (7,0 + 0,6) | 7,0 (7,0 + 0,6) |
| SNES | GSU8BPP256x192PlotLine.sfc | 7,1 (7,1 + 2,5) | 7,0 (7,0 + 0,6) | 7,0 (7,0 + 0,6) |
| SNES | sa1-carga.sfc | 7,2 (7,2 + 1,6) | 7,1 (7,1 + 0,4) | 7,1 (7,1 + 0,4) |
| SNES | gsu-carga.sfc | 9,3 (9,3 + 1,6) | 9,2 (9,2 + 0,4) | 9,2 (9,2 + 0,4) |
| PlayStation | 240pTestSuitePS1-EMU.cue | 4,7 | 4,7 | 4,3 |
| PSP | cube.pbp | 4,4 (0,5 + 4,4) | 1,3 (0,2 + 1,3) | 1,3 (0,2 + 1,3) |
| PSP | celshading.pbp | 11,4 (9,3 + 11,4) | 3,0 (2,5 + 3,0) | 3,0 (2,5 + 3,0) |
| PSP | blend.pbp | 9,6 (0,7 + 9,6) | 2,7 (0,3 + 2,7) | 2,7 (0,3 + 2,7) |
| PlayStation 2 | label.elf | 2,2 | 1,8 | 1,8 |
| PlayStation 2 | signal.elf | 2,2 | 1,8 | 1,8 |
| Nintendo 64 | Mandelbrot32BPP320X240.N64 | 1,6 | 1,6 | 1,6 |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 22,0 (3,5 + 22,0) | 22,0 (3,5 + 22,0) | 21,9 (3,5 + 21,9) |
| Nintendo 64 | rsp.z64 | 51,2 | 51,2 | 39,1 |
| Nintendo DS | teste.nds | 7,8 (7,8 + 4,6) | 7,6 (7,6 + 1,2) | 5,4 (5,4 + 1,2) |
| Dreamcast | teste.elf | 3,3 (3,3 + 0,2) | 3,3 (3,3 + 0,2) | 3,3 (3,3 + 0,2) |
| Saturn | teste.cue | 45,7 (4,2 + 45,7) | 11,7 (3,8 + 11,7) | 11,9 (3,6 + 11,9) |
| PlayStation | teste.cue | 9,0 | 9,0 | 6,0 |
| PlayStation 2 | ps2.iso | 6,0 (6,0 + 2,2) | 6,0 (6,0 + 2,2) | 6,0 (6,0 + 2,2) |
| PlayStation 2 | ps2-jogo.iso | 39,0 (12,6 + 39,0) | 10,4 (9,1 + 10,4) | 10,4 (9,1 + 10,4) |
| GBA | cartucho.gba | 0,3 | 0,2 | 0,2 |

- **Onde mais ajuda:** PSP, PS2 e Saturn com vídeo pesado (3 a 4 vezes menos), pelo pulo de quadros. Já vem no Equilibrado.
- **Equilibrado e Rápido iguais no PSP e no PS2:** estes programas fazem um trabalho fixo por quadro e esperam a tela, e não têm buffer de efeito
  nem leitura da placa. O que o Rápido tem a mais só aparece em jogo que faz isso.
- **"Mais leve" na CPU** (só no Rápido): PS1 de 9,0 para 6,0, N64 de 51,2 para 39,1 e DS de 7,6 para 5,4. É nesses programas, que não descansam.
- **Sem ganho do pulo:** os dois programas de PS1, o cubo do N64 e o do Dreamcast pintam direto na tela visível ou têm um buffer só, e aí o pulo não
  entra (D-476). O pulo nesses consoles é conferido nos testes `otimizacoes-*`, com programas de dois buffers, mas **não foi medido aqui**. Na parte
  do vídeo do Dreamcast, o programa de teste quase não desenha: não diz nada sobre um jogo.
- **Fora da conta:** a placa de vídeo (o qemu não tem), e com ela os atalhos de efeitos e de leituras; e a memória e o cache do Switch. Quem decide é
  o teste com jogo de verdade (`teste-final.md`, "Novo na v0.4.2: otimizações de velocidade").

## Prompt 6 (31/12/2026, novo na v0.4.2)

Mesma conta (instruções ARM64 no qemu ÷ 1,9 bilhão por segundo, a 1785 MHz), medida com o plugin `tools/partes-qemu.c`, que
separa por parte do código. "Antes" é a v0.4.1.

| Console | Programa | Antes (ms) | Depois (ms) | O que mudou | 60 FPS (16,7 ms)? |
|---|---|---|---|---|---|
| Game Boy | gb240p.gb | 5,5 | 1,7 | passos quietos juntos (D-418) | sim, com folga |
| Game Boy Color | ucity.gbc | 12,4 | 2,5 | passos quietos juntos (D-418) | sim, com folga |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 29,4 numa thread | CPU 3,5 + RDP 22,0 em paralelo | RDP noutra thread (D-423) e tela limpa sem conta por ponto (D-424) | só com a placa (padrão no Switch); pelo processador, perto de 45 FPS (D-425) |
| Nintendo 64 | Mandelbrot32BPP320X240.N64 | 1,9 | 1,9 | só VR4300 | sim |
| Nintendo 64 | RSPTrans3DRectangle.N64 | 8,3 | 2,6 | tela limpa sem conta por ponto (D-424); aqui o RSP pesa menos de 0,1 | sim |
| Nintendo 64 | rsp.z64 (nosso, RSP sem descanso) | 106,4 | 49,3 | RSP traduzido (D-416) | não: é o pior caso, montado para isso, não um jogo |
| SNES, SA-1 | sa1-carga.sfc | 12,9 | 8,7 | CPU do SA-1 traduzida (D-419); a parte do chip, 3,8 → perto de 2 | sim |
| SNES, SuperFX | gsu-carga.sfc | 16,1 | 10,8 | GSU traduzido (D-421); a parte do chip, 8,3 → perto de 3 | sim |
| SNES, SuperFX | GSU8BPP256x192FillPoly.sfc | 10,7 | 10,6 | o chip fica parado depois do desenho: é o tempo do console | sim |
| SNES, SuperFX | GSU8BPP256x192PlotLine.sfc | 10,7 | 10,6 | idem | sim |

O cubo por parte (600 quadros, ms a 1785 MHz, desenho pelo processador; o qemu não tem placa):

| Parte | Antes | Depois | Onde roda |
|---|---|---|---|
| VR4300, barramento e executor | 3,0 | 3,1 | núcleo 0 |
| RSP | 0 (o cubo não o usa) | 0 | núcleo 0; no rsp.z64, 106,4 → 49,3 com tudo |
| RDP, lista e formas | 0,4 | 0,4 | núcleo 0 |
| RDP, pintura | 26,0 | 22,0 | núcleo 1, ou a placa |

As linhas do SNES são com tudo numa thread só (`ppu_thread=0`); no jogo, o vídeo do SNES vai para a segunda thread (D-188) e a
principal fica com menos. As duas cargas são nossas (D-420): o chip trabalha sem parar, o que nenhum jogo faz o tempo todo. Dos
8,7 e 10,8 ms, uns 6 são do LakeSnes (vídeo, som e DMA), e é ali que está o próximo ganho do SNES.

## Prompt 5: consoles 3D com o vídeo noutra thread (31/12/2026, novo na v0.4.2)

O job "Medição de desempenho" no `775da92` ([run 52944870790](https://github.com/Rholow/rhos/actions/runs/52944870790)), 600 quadros, desenho pelo processador, estimativa a 1785 MHz (instruções
ARM64 ÷ 1,9 bilhão por segundo). **CPU** é tudo que fica na thread do jogo, já com as cópias que ela faz para a outra; **vídeo** é o que vai para
o núcleo 1; **depois** é a maior das duas, o caminho mais longo (D-406).

| Console | Programa | v0.4.1 (ms) | Agora numa thread (`video_thread=0`) | CPU | Vídeo | Depois (ms) | 60 FPS (16,7 ms)? |
|---|---|---|---|---|---|---|---|
| Saturn | teste.cue | 49,8 | 49,7 | 4,1 | 45,7 | **45,7** | não |
| Dreamcast | teste.elf | 3,5 | 3,5 | 3,3 | 0,2 | **3,3** | sim, com folga |
| Nintendo DS | teste.nds | 11,9 | 12,3 | 7,8 | 4,6 | **7,8** | sim, com folga |
| PSP | celshading.pbp | 20,5 | 20,8 | 9,4 | 11,4 | **11,4** | sim, com folga |
| PSP | blend.pbp | 10,4 | 10,4 | 0,7 | 9,6 | **9,6** | sim, com folga |
| PSP | cube.pbp | 4,9 | 4,9 | 0,5 | 4,4 | **4,4** | sim, com folga |

- **É o melhor caso:** não conta as vezes em que uma thread espera a outra, nem cache e memória. O número real é o "núcleo N ms" do Mostrar
  FPS (P-25).
- **Com a placa de vídeo**, o vídeo do processador quase some, e o que muda é a espera: o quadro N só é esperado quando o console precisa dele ou
  no fim do quadro N+1 (D-400). O qemu não conta a placa.
- **Dreamcast:** a montagem dos triângulos vai para a outra thread, mas nesta conta fica na CPU, porque o tempo do console depende dela.
- **Saturn:** 92% do nosso programa é vídeo, então mudar de núcleo tira só 4 ms e o desenho pelo processador segue longe dos 60. O console executa os
  mesmos blocos com e sem o desenho (7.219.046 entradas no mestre), então a separação está certa. Os 33% da varredura da v0.4 devem ser do PC, onde o tradutor
  roda interpretado e a CPU pesa mais (não achei de onde veio aquele perfil). Num jogo com mais CPU o ganho é maior; pela placa, quase todo o vídeo vai para ela.
- **As duas threads a mais que o Saturn e o Dreamcast já abriam no desenho pelo processador** não ajudavam no Switch: sem núcleo escolhido, a libnx as cria no núcleo do
  próprio app. No PC ajudavam.
- **SH-2 escravo do Saturn numa terceira thread:** no máximo 1,1 ms de ganho, menos que os 2 ms pedidos, e sem garantia do mesmo resultado
  (D-402). Não entrou.

## v0.3 → v0.4 por console (Prompt 7, 26/12/2026)

O job "Medição de desempenho" (`rhemu.yml` com `medir=true`, 600 quadros por programa de teste livre, nenhum jogo comercial)
rodou no `f2ca1e2` ([run 51934143976](https://github.com/Rholow/rhos/actions/runs/51934143976)), que tem o mesmo código do
RH-Emu publicado na v0.4 (o Prompt 7 só mudou o número da versão e as estimativas abaixo). A v0.3 é o `a2a0f27`
([run 51840441601](https://github.com/Rholow/rhos/actions/runs/51840441601), o código da release v0.3). Estimativa no Switch a
1785 MHz (instruções ARM64 contadas no qemu ÷ 1,9 bilhão por segundo), o programa mais pesado de cada console.

**Exato, Equilibrado e Rápido:** esses três modos são do Prompt O (otimizações), que passou para a v0.5 (D4-40). Na v0.4 o
RH-Emu tem um modo só, que dá o resultado exato (o tradutor com a mesma conta do interpretador, conferida pelo `comparar=1`); a
coluna dele está abaixo como **Exato**, e as de Equilibrado e Rápido ficam vazias até a v0.5.

| Console | Programa | v0.3 (ms) | v0.4 Exato (ms) | v0.4 Equilibrado | v0.4 Rápido | Mudou | 60 FPS (16,7 ms)? |
|---|---|---|---|---|---|---|---|
| NES | 240pee.nes | 3,2 | 3,4 | — | — | +5% (oscila) | sim, com folga |
| Game Boy | gb240p.gb | 5,5 | 5,5 | — | — | 0 | sim, com folga |
| Game Boy Color | ucity.gbc | 12,4 | 12,4 | — | — | 0 | sim, com pouca folga |
| Game Boy Advance | 240pee_mb.gba | 2,4 | 2,4 | — | — | 0 | sim, com folga |
| Master System | SMSTestSuite.sms | 1,7 | 1,6 | — | — | 0 | sim, com folga |
| Mega Drive | cubo.md | 3,2 | 3,2 | — | — | 0 | sim, com folga |
| SNES | MonsterFarmJump.sfc | 8,4 | 8,4 | — | — | 0 | sim, com folga |
| PlayStation | teste.cue (o do Teste de velocidade) | 8,8 | 8,9 | — | — | +1% | sim, com folga |
| PlayStation 2 | ps2.iso (o do Teste de velocidade, desenho pelo processador) | 129,6 | 30,6 | — | — | −76% | não (a placa desenha nos jogos) |
| PSP | celshading.pbp | 20,5 | 20,5 | — | — | 0 | não, perto |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 54,7 | 29,5 | — | — | −46% | não |
| Nintendo DS | teste.nds | 13,2 | 11,9 | — | — | −10% | sim, com pouca folga |
| Dreamcast | teste.elf | 16,1 | 3,5 | — | — | −78% | sim, com folga |
| Saturn | teste.cue | 52,1 | 49,8 | — | — | −4% | não |

- **De onde vem cada ganho:** Dreamcast, N64 e DS, dos laços de espera e do gerador ARM64 do Prompt 2 (D-245 a D-258); o PS2
  pelo processador, do desenho por trechos de linha da Correção (D-373), que deixou cada camada de tela cheia umas 10 vezes mais
  rápida; o Saturn, dos laços do Prompt 2 e da espera das memórias lentas (D-392), que muda pouco no programa de teste. Nos 2D e
  no PSP não houve trabalho de velocidade na v0.4: a diferença é a oscilação de uma rodada para outra (o NES 240pee já deu 3,2
  e 3,4 com o mesmo código).
- O `ps2.iso` da v0.3 foi medido no Prompt 1 (D-237), com o mesmo código de desenho da v0.3. O `label.elf` do PS2 (2,2 ms) só
  monta a tela uma vez, por isso a linha usa o `ps2.iso`, que é o que o Teste de velocidade roda.
- **Outros programas (v0.4):** PSP `cube.pbp` 4,9 e `blend.pbp` 10,4; N64 Mandelbrot 1,6; SNES Axel-F 5,0 e Perspective 6,4;
  GBA `cartucho.gba` 0,3 e `ucity-advance.gba` 2,2; Mega Drive `estrelas.md` 3,0; PS1 240p 4,7; PS2 `signal.elf` 2,2.
- **O ms do PC** (o primeiro número das linhas do log do job) não entra: a máquina do Actions muda de um run para outro.

### O Teste de velocidade e a razão

O "Teste de velocidade" do menu da lista roda no console os programas do DS, do Dreamcast, do Saturn (cada um pelo processador e
pela placa), do PS1, do PS2 (pelo processador) e do GBA, 600 quadros sem esperar a tela, e grava em `teste-velocidade.txt`, para
cada um, o **ms real** (média e p99), a **estimativa** desta tabela (a 1785 MHz e levada ao clock que o console estava de verdade:
estimativa × 1785 ÷ clock real) e a **razão = real ÷ estimativa**. Razão 1,0 quer dizer que a conta do qemu acertou; acima de 1,
que o Switch é mais lento do que a conta (o qemu não conta cache, memória nem a espera da placa); abaixo de 1, mais rápido. As
estimativas dentro do app (`src/app/velocidade.hpp`) foram trocadas pelas desta medição: Saturn 50,9 → 49,8 e PS2 129,6 → 30,6
(D-331); as outras não mudaram (DS 11,9, Dreamcast 3,5, PS1 8,9, GBA 0,3). Os programas pela placa saem sem estimativa (o qemu não
conta a GPU). **O número real só vem do console:** o dono roda o teste no portátil e na TV (`teste-final.md`, parte 7.0) e manda o
`rhemu-teste-velocidade.txt`; com a razão de cada console, as estimativas daqui passam a valer como tempo do Switch.

## Uma linha por console (o programa mais pesado de cada um)

| Console | Pior programa | Antes (ms no Switch a 1785 MHz) | Depois | 60 FPS (16,7 ms)? |
|---|---|---|---|---|
| NES | 240pee.nes | 3,1 | 3,2 | sim, com folga |
| Game Boy | gb240p.gb | 25,6 | 5,5 | sim, com folga |
| Game Boy Color | ucity.gbc | 58,2 | 12,4 | sim, com pouca folga |
| Game Boy Advance | 240pee_mb.gba | 3,6 | 2,4 | sim, com folga |
| Mega Drive | cubo.md | 3,2 | 3,2 | sim, com folga |
| Master System | SMSTestSuite.sms | 1,7 | 1,7 | sim, com folga |
| SNES | MonsterFarmJump.sfc | 36,5 | 8,4 | sim, com folga |
| PlayStation | 240pTestSuitePS1-EMU.cue | 4,7 | 4,7 | sim, com folga |
| PSP | celshading.pbp | 0,2 | 19,7 | não |
| PlayStation 2 | label.elf | 2,2 | 2,2 | sim, com folga |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 54,7 | 54,7 | não |
| Nintendo DS | teste.nds | 13,2 | 13,2 | sim, com pouca folga |
| Dreamcast | teste.elf | 16,1 | 16,1 | sim, com pouca folga |
| Saturn | teste.cue | 52,1 | 52,1 | não |

O PSP "antes" estava parado de tela preta (só 0,4 milhão de instruções por quadro): os ELF fixos não achavam as
informações do módulo (D-187). Agora o cubo gira, e o número é o do trabalho de verdade.

## O que mudou

- **Game Boy e Game Boy Color:** o mapa de memória só é refeito quando o banco muda (D-176): gb240p 25,6 → 5,5 ms;
  ucity 58,2 → 12,4 ms.
- **SNES:** a PPU desenha por linha, com a saída de 256 de largura (D-177), e numa segunda thread (D-188):
  MonsterFarmJump 36,5 → 8,4 ms; Perspective 17,4 → 6,4 ms; Axel-F 10,4 → 4,9 ms. Mesmos hashes de imagem e som.
- **Game Boy Advance:** composição com tabela de cores e caminho rápido sem efeito de cor (D-179): ucity-advance
  3,5 → 2,2 ms; 240p 3,6 → 2,4 ms. O status mostra as invalidações do tradutor por segundo.
- **CPU a 1785 MHz** no jogo (D-178): todas as contas acima já estão a 1785 MHz; a 1020 MHz, multiplique por 1,75.
- **Som** (D-180): fila que só tira o excesso, com emenda, e silêncio suave quando o núcleo atrasa. O hash do som de
  todos os consoles saiu igual ao de antes (NES, GB, GBC, GBA, MD, SMS, SNES, PS1, N64).
- **Voltar no tempo** (D-181): a foto do estado ficou abaixo de 1 ms em todos os 2D (SNES 1,37 → 0,03 ms); nos que
  passam de 1 ms (PSP, PS2, N64, Dreamcast), a foto passa a ser a cada 60 quadros, sozinha.

## Todos os programas

| Console | Programa | PC antes (ms) | PC depois (ms) | ARM64 antes (mi instr./quadro) | ARM64 depois | Switch 1785 MHz antes (ms) | depois (ms) | Observações |
|---|---|---|---|---|---|---|---|---|
| NES | 240pee.nes | 0,72 | 0,71 | 6,0 | 6,0 | 3,1 | 3,2 | estado salvo 20 KB em 0,002 ms |
| Game Boy | gb240p.gb | 3,42 | 0,76 | 48,6 | 10,5 | 25,6 | 5,5 | estado salvo 81 KB em 0,005 ms |
| Game Boy Color | ucity.gbc | 8,39 | 1,62 | 110,7 | 23,5 | 58,2 | 12,4 | estado salvo 209 KB em 0,011 ms |
| Game Boy Advance | ucity-advance.gba | 0,95 | 0,86 | 6,6 | 4,1 | 3,5 | 2,2 | estado salvo 420 KB em 0,027 ms |
| Game Boy Advance | 240pee_mb.gba | 0,57 | 0,45 | 6,9 | 4,5 | 3,6 | 2,4 | estado salvo 388 KB em 0,028 ms |
| Mega Drive | estrelas.md | 1,16 | 1,15 | 5,8 | 5,8 | 3,1 | 3,1 | estado salvo 202 KB em 0,020 ms |
| Mega Drive | cubo.md | 1,24 | 1,28 | 6,2 | 6,2 | 3,2 | 3,2 | estado salvo 202 KB em 0,021 ms |
| Master System | SMSTestSuite.sms | 0,51 | 0,54 | 3,1 | 3,1 | 1,7 | 1,7 | estado salvo 56 KB em 0,005 ms |
| SNES | MonsterFarmJump.sfc | 6,16 | 2,36 | 69,4 | 16,0 | 36,5 | 8,4 | numa thread 28,4 mi; CPU 12,4 + PPU 16,0 em paralelo; estado salvo 258 KB em 0,027 ms |
| SNES | Perspective.sfc | 3,85 | 2,17 | 33,0 | 12,1 | 17,4 | 6,4 | numa thread 16,6 mi; CPU 12,1 + PPU 4,5 em paralelo; estado salvo 258 KB em 0,028 ms |
| SNES | Axel-F.sfc | 2,23 | 1,09 | 19,7 | 9,4 | 10,4 | 4,9 | numa thread 9,4 mi; CPU 9,4 + PPU 0,0 em paralelo; estado salvo 258 KB em 0,031 ms |
| PlayStation | 240pTestSuitePS1-EMU.cue | 3,43 | 2,81 | 8,9 | 8,9 | 4,7 | 4,7 | estado salvo 3805 KB em 0,318 ms |
| PSP | cube.pbp | 0,06 | 2,19 | 0,4 | 9,4 | 0,2 | 4,9 | estado salvo 34871 KB em 4,714 ms |
| PSP | celshading.pbp | 0,07 | 3,76 | 0,4 | 37,4 | 0,2 | 19,7 | estado salvo 34871 KB em 3,829 ms |
| PSP | blend.pbp | 0,09 | 3,15 | 0,4 | 19,7 | 0,2 | 10,4 | estado salvo 34871 KB em 3,757 ms |
| PlayStation 2 | label.elf | 0,62 | 0,40 | 4,1 | 4,1 | 2,2 | 2,2 | estado salvo 250 KB em 1,524 ms |
| PlayStation 2 | signal.elf | 0,39 | 0,39 | 4,1 | 4,1 | 2,2 | 2,2 | estado salvo 254 KB em 1,674 ms |
| Nintendo 64 | Mandelbrot32BPP320X240.N64 | 4,22 | 4,63 | 4,2 | 4,2 | 2,2 | 2,2 | estado salvo 12660 KB em 1,116 ms |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 32,34 | 25,74 | 104,0 | 104,0 | 54,7 | 54,7 | estado salvo 12660 KB em 1,139 ms |
| Nintendo DS | teste.nds | 14,19 | 15,69 | 25,1 | 25,1 | 13,2 | 13,2 | estado salvo 5115 KB em 0,532 ms |
| Dreamcast | teste.elf | 43,42 | 34,27 | 30,5 | 30,5 | 16,1 | 16,1 | estado salvo 26922 KB em 2,636 ms |
| Saturn | teste.cue | 10,62 | 10,67 | 99,0 | 99,0 | 52,1 | 52,1 | estado salvo 8725 KB em 0,876 ms |


## Teste de velocidade e memória (v0.4, Prompt 1, D-234 e D-237)

O "Teste de velocidade" do menu da lista roda no console os mesmos programas desta tabela (os nossos, de `tests/dados`;
o `rhemu-programas` os grava em `build/tmp-velocidade`) e grava `teste-velocidade.txt` com o ms real ao lado da
estimativa abaixo (levada ao clock real) e a razão entre os dois. Os três novos, medidos nesta sessão como os outros
(600 quadros, qemu 9.2.0 com o plugin insn, headless ARM64 `-mcpu=cortex-a57`, ÷ 1,9 bilhão de instruções por segundo):

| Console | Programa | PC (ms) | ARM64 (mi instr./quadro) | Switch 1785 MHz (ms) | Observações |
|---|---|---|---|---|---|
| PlayStation | teste.cue (o disco do `teste_ps1`) | 3,29 | 16,7 | 8,8 | com a OpenBIOS; estado salvo 3805 KB em 0,388 ms |
| PlayStation 2 | ps2.iso (o disco do `teste_app`) | 23,27 | 246,2 | 129,6 | DMA, VU, GS e IPU juntos; estado salvo 2918 KB em 4,900 ms |
| Game Boy Advance | cartucho.gba (o do `teste_gba`) | 0,47 | 1,0 | 0,5 | estado salvo 396 KB em 0,038 ms |

O DS, o Dreamcast e o Saturn entram no teste com as estimativas da tabela de cima (13,2, 16,1 e 52,1 ms) e, uma
segunda vez, com o desenho na placa (sem estimativa: o qemu não conta a GPU). **Depois do Prompt 2 da v0.4** (laços de
espera e gerador ARM64, tabela "antes e depois" abaixo), o `velocidade.hpp` usa os números novos: DS 11,9, Dreamcast
3,5, Saturn 50,9, PS1 8,9 (16,9 milhões) e GBA 0,3 ms (0,5 milhão); o PS2 segue 129,6.

Memória que cada núcleo pede (headless do PC, 600 quadros; linha "Memória:" do `resumo.txt`: o pico residente e o que
fica alocado no fim, malloc mais o código do tradutor). A tabela do app para o modo applet (`memoria_console_mb`) usa
uns 25% a mais, em passos de 8 MB, e soma 64 MB de folga; os 2D não entram (abrem sempre):

| Console | Programa | Núcleo e jogo, pico (MB) | Alocado no fim (MB) | Tabela do app (MB) |
|---|---|---|---|---|
| PlayStation | teste.cue / 240pTestSuitePS1-EMU.cue | 22 / 21 | 20 / 19 | 32 |
| PSP | cube.pbp / celshading.pbp | 49 / 51 | 47 / 49 | 64 |
| PlayStation 2 | ps2.iso | 93 | 90 | 120 |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 / Mandelbrot | 91 / 90 | 89 / 89 | 120 |
| Nintendo DS | teste.nds | 23 | 21 | 32 |
| Dreamcast | teste.elf | 117 | 115 | 152 |
| Saturn | teste.cue | 163 | 160 | 208 |
| SNES, GBA, MD (2D) | MonsterFarmJump.sfc, cartucho.gba, cubo.md | 23, 23, 9 | 21, 22, 6 | — |

## Laços de espera e gerador ARM64: antes e depois (v0.4, Prompt 2, D-245 a D-258)

O mesmo job "Medição de desempenho" (600 quadros), antes no `a2a0f27`
([run 51840441601](https://github.com/Rholow/rhos/actions/runs/51840441601)) e depois no `e7334b3`
([run 51857293647](https://github.com/Rholow/rhos/actions/runs/51857293647)). O programa mais pesado de cada console:

| Console | Programa | ARM64 antes (mi instr./quadro) | Depois | Switch 1785 MHz antes (ms) | Depois (ms) | Mudou |
|---|---|---|---|---|---|---|
| Dreamcast | teste.elf | 30,5 | 6,6 | 16,1 | 3,5 | −78% |
| Nintendo 64 | CubeFillTriangle16BPP320X240.N64 | 104,0 | 55,9 | 54,7 | 29,4 | −46% |
| Nintendo DS | teste.nds | 25,1 | 22,7 | 13,2 | 11,9 | −10% |
| Saturn | teste.cue | 99,0 | 96,7 | 52,1 | 50,9 | −2% |
| PlayStation | 240pTestSuitePS1-EMU.cue | 8,9 | 8,9 | 4,7 | 4,7 | 0 |
| PSP | celshading.pbp | 38,9 | 38,9 | 20,5 | 20,5 | 0 |
| Game Boy Advance | 240pee_mb.gba | 4,5 | 4,5 | 2,4 | 2,4 | +0,6% |
| NES | 240pee.nes | 6,0 | 6,0 | 3,2 | 3,2 | 0 |
| Game Boy | gb240p.gb | 10,5 | 10,5 | 5,5 | 5,5 | 0 |
| Game Boy Color | ucity.gbc | 23,5 | 23,5 | 12,4 | 12,4 | 0 |
| Mega Drive | cubo.md | 6,2 | 6,1 | 3,2 | 3,2 | −0,9% |
| Master System | SMSTestSuite.sms | 3,1 | 3,1 | 1,7 | 1,6 | −0,3% |
| SNES | MonsterFarmJump.sfc | 16,0 | 16,0 | 8,4 | 8,4 | 0 |
| PlayStation 2 | label.elf | 4,1 | 4,1 | 2,2 | 2,2 | 0 |

- **O ganho aparece onde o programa espera num laço.** Dreamcast e N64 esperam assim. O DS ganhou só pelo gerador: o programa
  dele espera parado (HALT). No Saturn os laços são pulados, mas quase todo o tempo é do vídeo. O 240p do PS1, os demos do PSP
  e os dois programas do GBA quase não esperam em laço. Quanto os jogos de verdade ganham só se sabe no console.
- **Mais programas:** Mandelbrot do N64, 4,2 → 3,0 milhões (−28%). O nosso `cartucho.gba`, que espera o VCOUNT num laço, 1,0 → 0,5
  (−47%). O nosso `teste.cue` do PS1, 16,7 → 16,9 (+1,3%: os laços dele leem registradores com efeito, e a procura custa um
  pouco). Nesses dois últimos o "antes" foi contado na sessão, com o mesmo qemu, porque o job de antes não os tinha.
- **O PSP `blend.pbp` oscila.** O job de depois deu 23,3 milhões (+18%); o do `ea86f8b`, 19,7 (+0,2%); e, repetido na sessão com
  o mesmo código, 600 quadros deram 11,88 bilhões contra 12,04 do antes, com a mesma imagem e o mesmo som. Ele já oscilava antes
  deste trabalho.
- **O ms do PC não entra na comparação:** a máquina do Actions do "depois" era quase duas vezes mais rápida (o NES, que não
  mudou, foi de 0,80 para 0,41 ms). Na mesma máquina da sessão, 120 quadros: Dreamcast 3,83 → 0,22 s e N64 (cubo) 2,65 → 0,51 s.
- As duas primeiras tabelas deste arquivo são as de antes daqui; as estimativas do "Teste de velocidade" (D-237) já são as de depois.

## Gerador ARM64 (v0.4, Prompt 2, D-249 a D-257)

Instruções ARM64 por operação da IR nos nossos programas de teste do DS, Dreamcast e Saturn, 60 quadros, no caminho comum
(`--opcao conta_arm64=1` no `rhemu-headless` do PC, D-250). Os sete maiores gastos de cada um, antes e depois:

| CPU | Operação | Vezes (milhões) | Parte do total antes | Instruções por vez antes | Depois |
|---|---|---|---|---|---|
| DS (ARM9) | `carryde de subf` | 8,9 | 11,1% | 5,36 | 1,83 |
| DS (ARM9) | `escreg` | 43,5 | 10,9% | 1,07 | 1,05 |
| DS (ARM9) | `saik` | 8,3 | 9,7% | 5,00 | 5,00 |
| DS (ARM9) | `sel` | 18,5 | 8,8% | 2,05 | 2,00 |
| DS (ARM9) | `overflowde de subf` | 6,3 | 8,0% | 5,51 | 1,18 |
| DS (ARM9) | `subf32` | 12,4 | 6,6% | 2,30 | 1,09 |
| DS (ARM9) | `ler32` | 3,3 | 6,5% | 8,55 | 4,45 |
| Dreamcast (SH-4) | `ler32` | 0,2 | 14,7% | 8,13 | 6,73 |
| Dreamcast (SH-4) | `saik` | 0,4 | 14,4% | 5,00 | 5,00 |
| Dreamcast (SH-4) | `escreg` | 1,8 | 13,5% | 1,03 | 1,02 |
| Dreamcast (SH-4) | `lerreg` | 1,4 | 10,2% | 1,00 | 0,99 |
| Dreamcast (SH-4) | `shr` | 0,7 | 5,1% | 1,00 | 0,94 |
| Dreamcast (SH-4) | `igual` | 0,3 | 4,9% | 2,00 | 2,00 |
| Dreamcast (SH-4) | `esc32` | 0,1 | 4,6% | 8,01 | 7,01 |
| Saturn (SH-2 mestre) | `saik` | 3,0 | 20,9% | 5,00 | 5,00 |
| Saturn (SH-2 mestre) | `ler16` | 1,0 | 13,2% | 9,09 | 7,73 |
| Saturn (SH-2 mestre) | `esc32` | 0,9 | 11,7% | 9,00 | 8,00 |
| Saturn (SH-2 mestre) | `lerreg` | 7,5 | 10,5% | 1,00 | 1,00 |
| Saturn (SH-2 mestre) | `escreg` | 6,3 | 9,2% | 1,03 | 1,03 |
| Saturn (SH-2 mestre) | `igual` | 2,8 | 7,8% | 2,00 | 1,98 |
| Saturn (SH-2 mestre) | `saisek` | 3,9 | 5,5% | 1,00 | 1,01 |

O ganho de cada mudança, na ordem em que entraram (cada linha sobre a anterior; o Dreamcast com o SH-4 e com o ARM7 do som):

| Mudança | DS ARM9 | DS ARM7 | Dreamcast SH-4 | Dreamcast ARM7 | Saturn SH-2 |
|---|---|---|---|---|---|
| Endereço sem cópia (D-256) | −0,9% | −2,7% | −2,5% | −3,3% | −2,9% |
| Comparação dentro do desvio (D-251) | −0,3% | 0 | 0 | 0 | 0 |
| Flags da própria conta (D-252) | −20,1% | −2,4% | 0 | −6,9% | 0 |
| Deslocamento dentro da conta (D-253) | −1,3% | −2,1% | −0,6% | 0 | −0,2% |
| Registradores vizinhos (D-254) | −0,8% | −1,1% | −0,2% | 0 | −0,1% |
| Endereço conhecido (D-255) | −5,1% | −10,1% | −1,8% | −7,4% | −2,4% |
| **Todas** | **−26,7%** | **−17,4%** | **−5,1%** | **−16,7%** | **−5,5%** |
| Saída com destino conhecido (D-249, no otimizador) | −8,9% | −5,0% | 0 | −26,5% | 0 |

A linha da D-249 foi medida à parte, com as outras já ligadas. São instruções do código traduzido, não o tempo do quadro
todo: o vídeo e o som não mudam.

## Filtros da tela (Prompt U1, D-204)

Cada filtro é um passo de sombreador na placa (o `jogo.frag` com o `src/video/tv.glsl`; o FSR 1 são o `easu.frag` e o
`rcas.frag`), compilado pelo UAM no build do Switch; nada roda no processador. Medido com a imagem do jogo na tela toda
(proporção "tela cheia", o pior caso).

**Estimativa no Tegra X1** (`tools/medir-filtros.sh`): as instruções Maxwell que o UAM gera para cada filtro, compilado à
parte com as constantes dele (intensidade média), e a conta pontos × maior(instruções ÷ 256, texturas ÷ 16, 1 ÷ 16) × 1,3 ÷
clock (2 SM de 128 pistas, 16 unidades de textura e 16 de saída; 1,3 para o que a conta não vê). Portátil: 1280×720 com a placa
a 384 MHz; TV: 1920×1080 a 768 MHz. O limite é 4 ms no portátil.

| Filtro | Instruções Maxwell | Leituras de textura | Portátil 1280×720 a 384 MHz (ms) | TV 1920×1080 a 768 MHz (ms) |
|---|---|---|---|---|
| Sem filtro | 36 | 1 | 0,44 | 0,49 |
| Nítido | 48 | 1 | 0,58 | 0,66 |
| Suave | 36 | 1 | 0,44 | 0,49 |
| Linhas de TV | 60 | 1 | 0,73 | 0,82 |
| TV de tubo | 126 | 2 | 1,54 | 1,73 |
| TV de tubo leve | 90 | 2 | 1,10 | 1,23 |
| Tela de portátil | 60 | 1 | 0,73 | 0,82 |
| FSR 1 (EASU + RCAS + esticar) | 426 + 120 + 36 | 12 + 5 + 1 | 3,40 | 3,45 |

O FSR 1 antes passava de 4 ms (EASU e RCAS na tela toda: 6,58 ms no portátil e 7,40 na TV). Agora o EASU e o RCAS desenham no
máximo 409.600 pontos no portátil e 819.200 na TV, e o suave estica o resto até a tela (D-204). Na cena de teste ele continua
uns 3 dB mais perto da imagem certa que o suave (35,9 a 36,4 dB contra 33,0 em 1280×720; 37,6 a 38,0 contra 34,8 em 1920×1080).

**Na placa da nuvem** (o llvmpipe do Mesa, no processador; o teste `video`, 8 quadros de cada): só para comparar os filtros
entre eles, não para o Switch.

| Filtro | 1280×720 (ms) | 1920×1080 (ms) |
|---|---|---|
| Sem filtro | 1,94 | 4,11 |
| Nítido | 2,03 | 4,44 |
| Suave | 1,75 | 4,04 |
| FSR 1 | 6,37 | 12,51 |
| Linhas de TV | 2,29 | 5,86 |
| TV de tubo | 3,51 | 7,51 |
| TV de tubo leve | 2,91 | 6,57 |
| Tela de portátil | 2,15 | 4,41 |

## PlayStation 2: onde vai o quadro (Prompt PS2, D-441)

Medido com `tools/partes.py --nucleo ps2` (qemu 9.2.0 com o plugin de instruções, headless ARM64 `-mcpu=cortex-a57`, ÷ 1,9 bilhão por
segundo a 1785 MHz), desenho pelo processador e tudo numa thread (`vu_thread=0`), no `54eef2c`, antes de qualquer mudança deste prompt.

**O ponto de partida não é 129,6 ms.** Esse número é o da v0.3; a D-373 (Prompt Correção, já na v0.4) o tinha levado a 30,8 ms, abaixo dos
33 ms pedidos. E o `ps2.iso` quase só espera: ele não diz quanto custa um jogo. Por isso entrou o **`ps2-jogo.iso`**
(`tests/dados/ps2-jogo.c`, código nosso): ossos e pele de dois personagens pela VU0, colisão, ordenação, descompressão, MMI, 116 lotes de
60 vértices pela VU1, uma textura nova por quadro e camadas transparentes de tela cheia.

| Peça | ps2.iso: mi instr. | ms | % | ps2-jogo.iso: mi instr. | ms | % |
|---|---|---|---|---|---|---|
| GS, desenho | 43,64 | 22,97 | 74,4 | 469,94 | 247,34 | 89,0 |
| GS, montar a tela | 5,90 | 3,10 | 10,1 | 5,90 | 3,10 | 1,1 |
| GS, GIF, registradores e imagens | 0,47 | 0,25 | 0,8 | 2,26 | 1,19 | 0,4 |
| EE, código traduzido | 0,48 | 0,25 | 0,8 | 32,80 | 17,26 | 6,2 |
| EE, registradores dos chips, relógios e kernel | 2,61 | 1,37 | 4,4 | 0,49 | 0,26 | 0,1 |
| VU0 (dentro do EE, em modo macro) | — | — | — | — | — | — |
| VU1 | 0,01 | 0,00 | 0,0 | 2,40 | 1,26 | 0,5 |
| VIF | 0,01 | 0,01 | 0,0 | 3,37 | 1,77 | 0,6 |
| DMA | 0,07 | 0,04 | 0,1 | 0,23 | 0,12 | 0,0 |
| IOP | 0,28 | 0,15 | 0,5 | 0,32 | 0,17 | 0,1 |
| SPU2 | 2,80 | 1,47 | 4,8 | 2,79 | 1,47 | 0,5 |
| IPU (nenhum dos dois toca vídeo) | 0 | 0 | 0 | 0 | 0 | 0 |
| Executor e tradução | 1,36 | 0,71 | 2,3 | 0,45 | 0,24 | 0,1 |
| Headless, memcpy e memset | 0,99 | 0,52 | 1,7 | 6,91 | 3,63 | 1,3 |
| **Total** | **58,63** | **30,86** | | **527,87** | **277,82** | |

As 20 funções que mais pesam (milhares de instruções ARM64 por quadro):

| ps2.iso | mil | % | ps2-jogo.iso | mil | % |
|---|---|---|---|---|---|
| `Rapido::trecho` | 41886 | 71,4 | `Rapido::trecho` | 221585 | 42,0 |
| `Gs::tela` | 5898 | 10,1 | `Rapido::amostras<8>` | 127376 | 24,1 |
| `Spu2::voz` | 1416 | 2,4 | `endereco_gs` | 53363 | 10,1 |
| `Spu2::amostra` | 1181 | 2,0 | `LinhaGs::por` | 42996 | 8,1 |
| `XXH3 (o hash do headless)` | 770 | 1,3 | `Software::primitiva` | 20442 | 3,9 |
| `leitura de registrador (lambda do mapa)` | 746 | 1,3 | `Gs::tela` | 5898 | 1,1 |
| `Rapido::linha_tex<8>` | 684 | 1,2 | `Ps2::desempacotar` | 3166 | 0,6 |
| `Ps2::valor_reg` | 680 | 1,2 | `preparar_gs` | 3029 | 0,6 |
| `jit::Executor::ler_chip_larg` | 647 | 1,1 | `Spu2::voz` | 1413 | 0,3 |
| `jit::Executor::ler_lento` | 493 | 0,8 | `Spu2::amostra` | 1180 | 0,2 |
| `Gs::ler_priv` | 445 | 0,8 | `bits_gs` | 1146 | 0,2 |
| `Ps2::juntar` | 430 | 0,7 | `XXH3 (o hash do headless)` | 770 | 0,1 |
| `Software::primitiva` | 401 | 0,7 | `Gs::gif` | 706 | 0,1 |
| `endereco_gs` | 370 | 0,6 | `Gs::vertice` | 596 | 0,1 |
| `Gs::linha (lambda)` | 338 | 0,6 | `Gs::imagem` | 557 | 0,1 |
| `LinhaGs::por` | 290 | 0,5 | `esc_px` | 301 | 0,1 |
| `Iop::vencer` | 158 | 0,3 | `Iop::vencer` | 177 | 0,0 |
| `Ps2::vencer` | 105 | 0,2 | `Ps2::vencer` | 119 | 0,0 |
| `Ps2::proximo` | 72 | 0,1 | `jit::Executor::rodar_normal` | 108 | 0,0 |
| `Spu2::envelope` | 68 | 0,1 | `Ps2::vif` | 99 | 0,0 |

**No PC** (x86-64, a mesma cena, uma thread; `--medidor`): `ps2.iso` 4,23 ms de média por quadro e `ps2-jogo.iso` 117,1 ms. Pelo
callgrind, o `ps2.iso` é 62% desenho do GS (`Rapido::trecho`), 9% a montagem da tela e 9% a IR interpretada; no `ps2-jogo.iso` a IR
interpretada leva mais de 60% (o PC não tem gerador de código, só a IR), e o desenho 30%. Por isso as decisões saem da conta do ARM64.

### Depois (Prompt PS2, D-442 a D-448)

A mesma conta. "Um núcleo" é tudo somado, como na tabela de cima; no Switch o trabalho se divide: EE, IOP, som e tela no núcleo 0; VIF1, VU1 e
GS no núcleo 1; pelo processador, a segunda metade do desenho no núcleo 2 (D-446; a tabela conta **uma** metade).

| Cena e desenho | Antes, um núcleo | Agora, núcleo 0 | Agora, núcleo 1 | O quadro (o maior) | 30 FPS (33,3) | 60 FPS (16,7) |
|---|---|---|---|---|---|---|
| `ps2.iso`, processador | 30,9 ms | 5,9 | 2,4 | **5,9 ms** | cabe | cabe |
| `ps2.iso`, placa | — | 6,0 | 0,4 | **6,0 ms** + placa | cabe | cabe |
| `ps2-jogo.iso`, processador | 277,8 ms | 7,1 | 43,6 | **43,6 ms** | faltam 10 | faltam 27 |
| `ps2-jogo.iso`, placa | — | 8,3 | 7,2 | **8,3 ms** + placa | cabe | cabe |

- **"+ placa":** o qemu não tem placa de vídeo. A linha usa uma de mentira, que aceita tudo e não desenha: conta o que o processador faz para ela, e
  não o tempo dela. Só o Switch diz se a placa dá conta.
- **O `ps2-jogo.iso` é pesado de propósito:** pinta umas 17 telas por quadro, várias com transparência. São 150 quadros; os primeiros pesam menos.

| Peça (ms, numa thread) | ps2.iso antes | agora | ps2-jogo.iso antes | agora | O que mudou |
|---|---|---|---|---|---|
| GS, desenho | 22,97 | 2,17 (uma metade) | 247,34 | 41,03 (uma metade) | D-442, D-446 |
| GS, montar a tela | 3,10 | 1,07 | 3,10 | 1,07 | D-442 |
| GS, GIF, registradores e imagens | 0,25 | 0,25 | 1,19 | 0,84 | D-443, D-445 |
| EE, código traduzido | 0,25 | 0,30 | 17,26 | 2,96 | D-444: as voltas de espera são puladas |
| EE, chips, relógios e kernel | 1,37 | 1,37 | 0,26 | 0,26 | — |
| VU1 | 0,00 | 0,00 | 1,26 | 1,28 | — |
| VIF | 0,01 | 0,00 | 1,77 | 0,43 | D-445 |
| DMA | 0,04 | 0,04 | 0,12 | 0,12 | — |
| IOP | 0,15 | 0,15 | 0,17 | 0,17 | — |
| SPU2 | 1,47 | 1,47 | 1,47 | 1,47 | não vale outra thread (D-448) |
| Executor e tradução | 0,71 | 0,96 | 0,24 | 0,24 | a tradução pesa mais numa medição curta |

**O número do console:** na v0.4, o jogo do dono fez 17,6 FPS, com 56,4 ms de núcleo. A nossa cena pesada, no mesmo código e sem o desenho, dava 30,5 ms.
Não é uma medida do erro da estimativa: são programas diferentes, e o "núcleo N ms" da tela inclui a espera pela placa. Se a mesma razão (1,85) valesse
hoje, 8,3 ms na conta seriam uns 15 no Switch. O número que vale é o que sair do roteiro da v0.4.2.

## A lista de jogos na TV (Prompt V, D-457)

O desenho da lista nova (fundo com as ondas, linha dos consoles, coluna dos jogos com o quadro das capas e as dicas),
medido como os núcleos: qemu 9.2.0 com o plugin insn, `rhemu-medir-lista` ARM64 (`-mcpu=cortex-a57`), 300 jogos de
5 consoles, a seleção mudando a cada 8 quadros (a lista quase sempre em transição) e o fundo animado; a diferença entre
360 e 60 quadros, ÷ 300. Na lista o app pede 1020 MHz (÷ 1,086 bilhão de instruções por segundo).

| Tela | ARM64 (mi instr./quadro) | Switch 1020 MHz (ms) | Switch 1785 MHz (ms) |
|---|---|---|---|
| TV, 1920x1080 | 3,72 | 3,4 | 2,0 |
| Portátil, 1280x720 | 1,99 | 1,8 | 1,0 |

O que mais pesa, na TV (mi instr./quadro): o texto 1,28, a borda dos retângulos arredondados 0,45, a mistura do
realce do jogo escolhido 0,45, os ícones e as capas 0,44 e o degradê 0,39. A primeira versão dava 26 milhões (um laço
por byte, `sqrt` e `lround` por pixel, os ícones redesenhados a cada tamanho da transição): ficou em 3,72 com a mistura
em inteiros (dois canais por conta) e em NEON no ARM64, os ícones e os quadros "sem capa" guardados prontos em dois
tamanhos, o realce só do tamanho do que está escrito, a cobertura das letras com a curva já aplicada e as imagens
copiadas de 4 em 4 pixels quando opacas. Para medir de novo:

    tools/compilar.sh arm64   # ou só o alvo rhemu-medir-lista do build-arm64
    qemu-aarch64 -L /usr/aarch64-linux-gnu -plugin libinsn.so -d plugin -D a.txt build-arm64/rhemu-medir-lista /tmp/l 60
    qemu-aarch64 -L /usr/aarch64-linux-gnu -plugin libinsn.so -d plugin -D b.txt build-arm64/rhemu-medir-lista /tmp/l 360
