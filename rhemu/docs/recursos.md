# Recursos do RH-Emu antigo (o `rhos-emu` do RhOS)

Levantamento de 17/12/2026, feito **só lendo** a pasta `RhOS` do Google Drive do dono (nada foi criado,
alterado ou apagado lá). Versão de referência: **alfa 27** (`RhOS_3.0-v27alfa-20261211-4f4f032`), a última
montada e testada no console.

**Sobre a coluna "Arquivo no RhOS":** o código-fonte do RhOS não está legível no Drive (só dentro do
`ubuntu-backup.tar.gz` de 68,6 GB; ver `pendencias.md`, P-1). Os caminhos abaixo são os que os documentos
de projeto do próprio RhOS citam (`RHOS - WORK/.../docs/12-*.md`, `13*.md`, `15-barra.md`, `9/10/11-*.md`).
Quando o documento não cita o arquivo, está escrito "não citado". Nada foi inventado.

**Sobre a coluna "Depende do RhOS?":**
- **Não**: lógica própria do emulador, portável (só precisa ser reescrita em C++ no RH-Emu).
- **Parcial**: a ideia é portável, mas hoje usa uma peça do RhOS (compositor, interface, `rhos-runtime`,
  systemd, `/run/rhos/...`) que não existe no Switch homebrew nem no Windows.
- **Sim**: só existe por causa do sistema RhOS (kernel, compositor, imagem); no RH-Emu vira outra coisa.

Programas do RhOS que aparecem na tabela: `rhos-emu` (o emulador, Rust, pasta `emu/`), `rhos-ui`
(interface, `ui/`), `rhos-compositor` (`compositor/`), `rhos-runtime` (abre os jogos), `rhos-nuvem`
(`nuvem/`), `rhos` (coleta e RESUMO, `system/rhos/`), `rhos-teste` (aplicativo de estresse, `teste/`).

## 1. Biblioteca, abertura e núcleos

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 1 | Núcleos libretro | 11 núcleos fixados por commit: fceumm (NES), snes9x (SNES), gambatte (GB/GBC), mgba (GBA), genesis_plus_gx (MD/SMS/GG), pcsx_rearmed (PS1), mupen64plus_next (N64), ppsspp (PSP), melondsds (DS), azahar (3DS), armsx2 (PS2) | `emu/src/libretro.rs`; `manifest/components.yaml`; `componentes/emu/nucleos.sh`, `ps2.sh` | 12, 12.1, 12.4, 12.10 | **Parcial**: carrega `.so` por `dlopen` (Linux). O Switch homebrew não carrega `.so`; o RH-Emu usa núcleos próprios |
| 2 | Biblioteca (`listar`) | Lista os jogos por sistema; `plataformas.tsv` lido uma vez; tipo do arquivo pela leitura da pasta; 19.018 → 150 chamadas ao sistema em 2.100 jogos | `emu/src/biblioteca.rs` (`Plataformas`) | 12.3 | Não |
| 3 | Detecção do sistema | Pela pasta, pela plataforma escolhida e pelo conteúdo (DVD de PS2 dentro do `.chd`, código do disco lido da ISO); comando `rhos-emu sistema <rom>` | `emu/src/biblioteca.rs`, `capas.rs` | 12.10, 13.2, 13.4 | Não |
| 4 | Capas | Foto da capa por pasta de sistema; envio pelo celular (QR); gravação atômica | `emu/src/capas.rs` | 12.3 | Parcial: o envio pelo celular usa a página da rede local (#33) |
| 5 | Aba Emuladores | Lista de jogos, tela do jogo, cartões do RetroAchievements e da Nuvem, "Continuar de onde parei" | `ui/src/emu.rs`, `ui/src/jogo.rs`, `tela_primeiro.rs` | 12.1, 13.1, 13.9 | **Sim**: é a interface do RhOS; no RH-Emu vira a tela inicial do próprio app |
| 6 | Abrir o jogo | `rhos-runtime emu jogar <rom>` → unidade `rhos-emu.service` (`systemd-run --user`) | `rhos-runtime` (não citado o arquivo) | 12.1, 13.2b | **Sim** (systemd) |

## 2. Laço do jogo: imagem, som, ritmo

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 7 | Ritmo pela tela | Com o núcleo a ≤1% da taxa da tela, cada quadro espera o "pode desenhar" (frame callback no vblank) | `emu/src/ritmo.rs` | 12.2 | Parcial: usa o frame callback do compositor Wayland; no Switch vira vsync do `nwindow`, no PC o vsync do Vulkan |
| 8 | Ritmo pelo som | PAL, PS2, limite de FPS ou compositor mudo (30 callbacks): o ritmo passa ao som; `RHOS_EMU_RITMO=som` | `emu/src/ritmo.rs` | 12.2 | Não |
| 9 | Reamostragem própria | Sinc Kaiser, 32 coeficientes × 512 fases, para 48 kHz; controle dinâmico da taxa ±0,5% pela ocupação do buffer | `emu/src/reamostrar.rs` | 12.2, 13.3 | Não |
| 10 | Buffer de som sem xrun falso | Começa pela metade; `recomecar` (drop + prepare) depois de menu, estado ou reinício | `emu/src/reamostrar.rs`; `lib/alsa` (`ocupacao`, `recomecar`) | 12.2 | Parcial: ALSA (Linux) |
| 11 | Vídeo 2D e 3D | 2D: imagem pela CPU; 3D: GL/GLES (nvc0) ou Vulkan (NVK), entregue ao compositor **sem cópia** (dmabuf) ou com cópia; ampliação pela GPU (viewporter) | `emu/src/gpu.rs`, `gpu_vk.rs` | 12.1, 13.3, RESUMO | **Sim** (Wayland, dmabuf, Mesa do RhOS) |
| 12 | Entrada | Controles "RhOS Controle" e "RhOS Sistema" (evdev); vibração repassada aos Joy-Cons | não citado | RESUMO, v25 | **Sim** (controle virtual do RhOS) |
| 13 | Vigia de jogo pesado ("Automático") | Mede o núcleo e sobe o nível de otimização (`emu_otimizacao=nível 3 (subiu com o jogo a 24%)`) | `emu/src/pesado.rs` | 13.3, medida do GoW II | Parcial: o nível mexe no perfil de energia do RhOS. **Aqui:** o pulo de quadros automático e os modos de velocidade (Prompt O, D-476 e D-484) |

## 3. Menu do HOME e barra lateral

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 14 | Menu do HOME (pausa) | Continuar, Salvar/Carregar estado, Conquistas, Trapaças, Vídeo e tela, Controles, Reiniciar, Sair; desenhado pelo `rhos-emu` no centro do quadro (1.676 linhas) | `emu/src/menu.rs`, `jogo.rs` | 12.3, 13.4, 15 | Não (é do próprio emulador) |
| 15 | Fonte do menu | ab_glyph, letra a letra, com kerning | `emu/src/menu.rs` | 12.3 | Não |
| 16 | Barra lateral por cima do jogo | HOME abre a barra (estilo Steam Deck) com o jogo pausado atrás: seção **Jogo** (Continuar, Ir ao Início, Salvar estado, Carregar estado slot 1–4, Voltar no tempo, Velocidade, Sair) e **Opções do jogo** (Conquistas, Trapaças, Vídeo e tela, Controles, Reiniciar); depois Rápidos, Desempenho, Avisos, Energia | `ui/src/painel.rs`, `janela.rs`; `emu/src/barra.rs`; `compositor/src/politica.rs`, `estado.rs` | 15 | **Sim** hoje: a barra é da interface e do compositor do RhOS. No RH-Emu ela passa a ser desenhada pelo próprio app (mesmas seções) |
| 17 | Canal emulador ↔ barra | `/run/rhos/jogo/emu-estado` ("jogo", "barra", "menu") e `emu-pedido` ("continuar", "salvar N", "carregar N", "reiniciar", "sair", "pagina …"); lido só com o jogo pausado; sem resposta em 1 s, abre o menu do centro | `emu/src/barra.rs` | 15 (L3, L5) | **Sim** (arquivos em tmpfs entre dois programas); some no RH-Emu, que é um programa só |
| 18 | Páginas fundas na coluna da barra | Vídeo e tela, Controles, Trapaças, Conquistas e a escolha do jogo do RA numa coluna de 480 px à direita (`Menu::funda`) | `emu/src/menu.rs` | 15 (L5) | Não |
| 19 | Desempenho na barra | Perfil de energia, Limite de FPS, Resolução, Ampliação, Contador de FPS, Fechar o jogo | `ui/src/painel.rs`; gravação em `/run/rhos/jogo/config` | 10 (O4) | **Sim** (quem aplica é o compositor) |

## 4. Saves, estados, voltar no tempo, velocidade

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 20 | Save do cartucho | `saves/<sistema>/<jogo>.srm`; os núcleos gravam o resto em `saves/<sistema>/` (cartão de memória do PS2, SAVEDATA do PSP, dados do 3DS); save periódico a cada 30 s (sem fsync) e ao sair (com fsync) | `emu/src/biblioteca.rs` (`gravar_atomico`) | 12.3, 13-alfa27, 13.2 | Não |
| 21 | Estados (save states) | `estados/<sistema>/<jogo>.state`, `.2.state`…`.4.state` (slots 1–4) e `.auto.state` ("Continuar de onde parei"); temporário + rename + fsync do arquivo e da pasta | `emu/src/biblioteca.rs` | 12.3, 13.9 | Não |
| 22 | Desfazer save (M1) | Antes de sobrescrever um save (da nuvem ou não), guarda a cópia anterior no cartão; "Desfazer" por jogo; feito ao abrir, antes do 1º quadro | `rhos-copias` (crate), não citado o arquivo | 13-alfa27, 13.13 | Não |
| 23 | Velocidade | 1× · 1,5× · 2× · 3× · Máximo; várias rodadas do núcleo por quadro (até 8), orçamento de 3/4 do quadro, som agudo sem estalo (mudo no Máximo), mostra "chegou X×"; volta a 1× ao fechar; **fora no PS2** | `emu/src/velocidade.rs`, `reamostrar.rs`, `jogo.rs`; `ui/src/painel.rs`; arquivos `/run/rhos/jogo/velocidade`, `velocidade-real` | 13.3 | Parcial: a lógica é do emulador; o canal com a barra é do RhOS |
| 24 | Voltar no tempo | Até 1 min, uma foto por segundo de jogo, só em quadro com folga; liga por jogo se o estado ≤ 8 MB e salvar ≤ 6 ms; diferenças XOR em thread nice 19, teto 32 MB; 5 s · 10 s · 30 s · 1 min; **fora no PS2 e 3DS** (lista) e no N64/DS/PSP (medida) | `emu/src/voltar.rs`, `libretro.rs`, `medir.rs`; `ui/src/painel.rs` | 13.12, 13.13 | Parcial (canal com a barra) |

## 5. Vídeo, filtros e ajustes

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 25 | FSR 1 | Ampliação EASU + nitidez (Suave/Média/Alta/Texto), feita **no compositor** | `compositor/src/fsr.rs` | 9 (Otimizações 2), 10 | **Sim** (compositor); no RH-Emu vira passe de sombreador do próprio app |
| 26 | Pixel nítido e Suave | Outras ampliações; 2D com pixel nítido de fábrica, 3D com FSR (`Video::padrao`) | `emu` (`Video::padrao`, `ajustes::ler_video`), compositor | 12.11, v25 | Parcial |
| 27 | Resolução automática | Degraus 1280×720 → 960×540 → 853×480 → 753×424 → 640×360 pela "tela virtual"; desce com FPS < 92% da meta e GPU ≥ 85%; sobe com GPU ≤ 55% | `compositor/src/auto.rs` (`Controle`); kernel `0012-gk20a-devfreq-gpu-busy.patch` | 10 (O1, O2) | **Sim** (compositor e patch do kernel) |
| 28 | Limite de FPS | 30/20/15 pelo compositor (segura o frame callback) | `compositor/src/auto.rs` (`Limitador`), `drm.rs` | 10 (O3) | **Sim** |
| 29 | Contador de FPS | FPS, "· 2,0×" quando acelerado, GPU ocupada | `fps.rs` (rhos), `/run/rhos/jogo/fps-atual` | 10, 13.3 | Parcial |
| 30 | Ajustes em camadas | fábrica → sistema (`config/<sis>/.sistema.conf`) → jogo (`config/<sis>/<jogo>.conf`), chave por chave; "Vale para: só este jogo / todos do sistema" no vídeo e nos controles | `emu` (`ajustes::ler_video`); `rhos-runtime`; `ui` (`ler_conf_emu`) | 12.11, 13.9 | Não (o formato); a leitura em três programas some no RH-Emu |
| 31 | Controles por jogo/sistema | `config/<sis>/<jogo>.controles.conf` e `controles.conf` | não citado | 13.9 | Não |
| 32 | Perfil de energia por sistema | Nintendo / Economia / Automático; por sistema via "Todos os jogos do sistema" | `rhos-runtime`, `rhos-power` | 12.11, 4-energia | **Sim** (clocks do kernel do RhOS). No Switch homebrew vira a escolha de clock do `apm/pcv` quando permitido |
| 33 | Opções por núcleo | Ex.: `armsx2_renderer=Vulkan`, `armsx2_sw_threads=2`, `armsx2_cheats=enabled`; `ppsspp_*`, `citra_*` | `emu` (variáveis libretro) | medidas, 13.4c | Parcial (opções libretro) |

## 6. Conquistas, trapaças

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 34 | RetroAchievements | Login por token (QR ou teclado; a senha só vai ao RA), `rc_client` do rcheevos; **sem hardcore**; hash em thread nice 10; filas só quando há resposta (flag atômica); tempo do RA por quadro na medida | `emu/src/ra.rs`, `emu/src/ra_lista.c` (`rhos_ra_hash`) | 12.12 | Não |
| 35 | RA: jogo não reconhecido | Escolha pelo nome (`gameslist` + `hashlibrary`, cache 7 dias em `~/.cache/rhos/retroachievements/jogos-<console>.tsv`), modo espectador (nada vai à conta), QR de `/game/<id>/hashes`, lembra em `~/.config/rhos/retroachievements-escolhas` | `emu/src/ra.rs`, `ra_lista.c` | 12.12 | Não |
| 36 | Trapaças (hacks) | Busca na hora só do jogo aberto: base `.cht` da libretro (10 sistemas), Sharkive (3DS, patch no Azahar), `.pnach` do PS2 (shadowninja826, xs1l3n7x de reserva, patch `0003-rhos-trapacas.patch` no ARMSX2); `cheats/<sis>/<jogo>.cht`, tudo desligado de fábrica, liga/desliga na hora, volta ao abrir | `emu` (leitor `.cht`/`.pnach`; arquivo não citado); `componentes/emu/ps2-patches/0003-rhos-trapacas.patch` | 13.4, 13.4b, 13.4c | Não (só os patches nos núcleos de terceiros) |
| 37 | Correções do PS2 | "Widescreen Patches" e "No-Interlacing Patches" do próprio ARMSX2 | núcleo | 13.4c | Não |

## 7. Nuvem (Google Drive) e rede

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 38 | Login Google por QR | Fluxo de dispositivo (`google.com/device` + código grande), escopos `drive.file` + `openid email`; só o token de renovação em `~/.config/rhos/nuvem` (0600); "Desconectar" revoga | `nuvem/` (`rhos-nuvem entrar/sair/testar/conta`), `lib/nuvem`, `lib/http` | 13.1 | Parcial: o fluxo é portável; o cliente OAuth fica fora do Git (`~/rhos-stage/google/nuvem-cliente`) |
| 39 | Saves na nuvem | `RhOS/saves`, `RhOS/estados`, `RhOS/config` no Drive; baixa antes de abrir, sobe depois de fechar, **nada durante o jogo**; decisão por 3 md5 (console, Drive, base); conflito "console / nuvem"; fila sem internet; "Sincronizar tudo" | `nuvem/src/sinc.rs`, `drive.rs`, `main.rs` | 13.2, 13.2b | Parcial: hoje roda como programa separado chamado pelo `rhos-runtime` (systemd) |
| 40 | Estado da nuvem | em dia / conferindo / sincronizando / subindo / na fila / sem internet / conflito / erro, no Início e na barra | não citado | 13.8 | Parcial |
| 41 | Ajustes e "Continuar" na nuvem | Ajustes por jogo e `.auto.state` sempre; estados 1–4 só com a opção; conflito de ajuste fica o do console | `nuvem/src/sinc.rs` (`ajuste_do_jogo`, `trouxe_continuar`); `ui/src/emu.rs` | 13.9 | Parcial |
| 42 | Teste da nuvem | Sobe e baixa 1 MB e confere o md5 (aba Nuvem do teste) | `rhos-nuvem testar` | 13.11 | Parcial |
| 43 | Adicionar jogos pela rede local | Página com QR: o celular manda o arquivo ou cola um link (inclusive link do Drive) | `emu/src/servir.rs` | 13.6 | Não |

## 8. Medida e registro

| # | Recurso | O que faz | Arquivo no RhOS | Doc | Depende do RhOS? |
|---|---|---|---|---|---|
| 44 | `rhos-emu medir` | Roda o núcleo sem limite a partir de um estado; ms por quadro (mediana, p99, piores), hash da imagem final, tamanho do estado, tempo de salvar e comprimir | `emu/src/medir.rs` | 12.1 (B3), 12.4, 13.12 | Não |
| 45 | Registro da partida | Linha a cada 5 s; no fim: FPS, travadas, tempo do núcleo, som, xruns, ritmo, RA, velocidade, voltar, opções do núcleo | `emu`; medidor do `rhos-runtime` (`medidas/<unix>-emu-<rom>.txt`) | 12.2, 12.11, medidas | Parcial (o medidor externo é do RhOS) |
| 46 | Coleta e RESUMO | `rhos/logs` no cartão; seções "Partidas", "Medidas por partida", "Por emulador", "Núcleos", "Nuvem", "Velocidade", "Voltar no tempo", "FPS por partida" (MangoHud) | `system/rhos/src/medidas.rs`, `coleta.rs`, `resumo` | 12.11, 13.10 | **Sim** |
| 47 | Núcleos dos emuladores (estresse) | Mede cada jogo no núcleo atual e nos candidatos de compilação, com sensores | `teste/` (`rhos-teste`) | 12.4, 12.11 | **Sim** |

## O que não volta

- **Mods** (13.5): descartados pelo dono.
- **Sincronia da pasta de jogos do Drive** (13.6, parte 2): deixada de lado pelo dono.
- Nenhum console ficou de fora: GB e GBC entraram na S4b; N64, DS, Dreamcast e Saturn abrem jogos desde a v0.3; o 3DS tem o tradutor da S5 e espera os chips
  (`decisoes.md`, D-97, que muda a D-12).

## Atalhos e botões (os que os documentos citam)

| Onde | Botão | Ação |
|---|---|---|
| Jogo | HOME (toque) | Pausa e abre a barra (antes do L3: o menu do centro) |
| Jogo | HOME segurado | Fecha o jogo |
| Barra / menu | B ou HOME | Volta ao jogo (ou fecha a página funda) |
| Barra / menu | Direcional | Muda o valor e para nas pontas; o A dá a volta |
| Barra | Tocar fora | Fecha a barra (o toque não chega ao jogo) |
| Listas longas (RA, trapaças) | ← → / L R / A / B / X | Pula 10 / troca a letra / escolhe / volta / troca o jogo ou a versão |
| Conferindo a nuvem | B | Jogar sem esperar |
| Conflito | B | Não jogar agora |
| Teste de botões | + e − por 2 s | Sair |
