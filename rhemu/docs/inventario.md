# Inventário do RH-Emu (o emulador do RhOS)

Feito em 17/12/2026 lendo, **só para consulta**, a pasta `RhOS` do Google Drive do dono e os branches
de consulta do `Rholow/rhos` (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`). Nada foi criado, alterado ou
apagado no Drive nem nesses branches.

## Onde está cada coisa

| Fonte | O que tem | Situação |
|---|---|---|
| Drive `RhOS/RHOS - WORK/.../docs` (`12-emuladores.md` … `13.13`, `15-barra.md`) | Documentos de projeto de cada etapa do rhos-emu (E1–E11, alfa 27 E1–E6, M1–M6, barra) | **lidos**; resumo abaixo |
| Drive `RhOS/RHOS - WORK/C--SGO-Work/memory` (`MEMORY.md`, `rhemu-pc.md`, `rhos-alfa27-teste.md`) | Memória das sessões: decisões, versões, testes no console | **lidos** |
| Drive `RhOS/RHOS - WORK/ubuntu-backup.tar.gz` (68,6 GB) | Cópia do WSL com o repositório `~/rhos` (onde fica `emu/`, `ui/`, `lib/` em Rust) | **não lido**: grande demais para baixar por esta sessão (ver `pendencias.md`) |
| Drive: capturas de tela (`emu-*.png`, `emuladores.png`, `menu-y-*.png`, `resolucao-degraus*.png`) | Telas da aba Emuladores, RA por QR, capas, barra lateral, degraus de resolução | conferidas pelo texto extraído |
| Drive: registros de partidas (`*-emu-..._roms_<sistema>_<jogo>.txt`, CSV de engasgos) | Medidas por partida (GoW II PS2, Rayman GBA, Pokémon 3DS, NDS...) | listados; servem de referência de desempenho |
| Branches `cloud/*`, `importa/rhos-2.5.0`, `pc/*` | RhOS 2.5 / trilha A (imagem, kernel, serviços, legado SGO) | **não têm** o rhos-emu (só `teste-lse-emu`, que é outra coisa) |
| Drive `SGO_WORK/.../src` (`ui.c`, `sgo_*.c`) | SGO OS antigo em C | não é o RH-Emu; não copiado |

Consequência: **nenhum arquivo de código do rhos-emu pôde ser copiado** para `rhemu/` nesta sessão.
Os recursos abaixo foram levantados pelos documentos e serão reescritos (C++) no RH-Emu novo,
seguindo o comportamento documentado. Quando o código Rust estiver acessível, ele entra em
`rhemu/consulta/rhos-emu/` só para consulta (ver `pendencias.md`).

## O rhos-emu de hoje (v26b/alfa 27)

- Programa em **Rust**, pasta `emu/` do repositório do RhOS: ~14.000 linhas, binário aarch64 ~4,0 MB.
- Carrega **núcleos libretro** fixados por commit em `manifest/components.yaml`, compilados por
  `componentes/emu/nucleos.sh` (cadeias "antiga" GCC 13, "gcc14" GCC 14 + LTO, "clang" Clang 23 +
  ThinLTO; `-mcpu=cortex-a57 -mno-outline-atomics`, sem LSE).
- Aberto pelo `rhos-runtime emu jogar`; a interface (`rhos-ui`, Rust + Wayland) tem a aba Emuladores.

| Núcleo (hoje) | Sistemas | Observação dos testes |
|---|---|---|
| fceumm | NES | ok |
| snes9x | SNES | ok |
| gambatte | GB/GBC | ok |
| mgba | GBA | ok |
| genesis_plus_gx | Mega Drive / SMS / GG | ok |
| pcsx_rearmed | PS1 | ok (new_dynarec ari64) |
| mupen64plus_next | N64 | GLideN64 em GLES 3 |
| ppsspp | PSP | núcleo 5 ms, mas 26–39 FPS |
| melondsds | DS | estoura o quadro em 42–53% a 1,7 GHz |
| azahar | 3DS | 28% dos quadros acima do tempo |
| armsx2 | PS2 | GoW II a 22–26 FPS, 576–1.500 travadas em 2 min |

O RH-Emu novo cobre **NES, SNES, GBA, Mega Drive, PS1, PS2, PSP, Dreamcast e Saturn** (pedido do
dono). GB/GBC, N64, DS e 3DS ficam fora da lista desta versão (ver `decisoes.md`, D-12).

## Recursos que continuam nas duas versões (Switch e PC)

| # | Recurso | Origem (doc) | Comportamento a manter |
|---|---|---|---|
| R1 | **Biblioteca de jogos** | E3 (12.3) | Lista por sistema, `plataformas.tsv` lido uma vez, tipo pelo `readdir`, capas por pasta; ~150 chamadas ao sistema para 2.100 jogos |
| R2 | **Capas** | E3, capturas `emu-capa*.png` | Foto da capa (também pelo celular via QR), gravação atômica |
| R3 | **Menu do HOME / barra lateral** | 13, 15-barra | Continuar, Salvar/Carregar estado (slots + "onde parou"), Conquistas, Vídeo e tela, Controles, Trapaças, Velocidade, Voltar no tempo, Fechar; barra **por cima do jogo** (estilo Steam Deck) com Desempenho (perfil de energia, limite de FPS, resolução, ampliação, contador de FPS) |
| R4 | **Estados (save states)** | E3 | Slots `.N.state` e `.auto.state`; gravação atômica (`.tmp` + rename + fsync do arquivo e da pasta); save periódico a cada 30 s sem fsync; save ao sair com fsync |
| R5 | **Saves do cartucho** | E3, 13 | `saves/<sistema>/<jogo>.srm`; PS2 no cartão de memória; atômico |
| R6 | **Ritmo pela tela** | E2 (12.2) | Se o núcleo está a ≤1% da taxa da tela, o quadro roda no "pode desenhar" (vblank); senão (PAL, PS2, limite de FPS, compositor mudo 30×), ritmo pelo som; `RHOS_EMU_RITMO=som` para diagnóstico |
| R7 | **Reamostragem própria** | E2 | Sinc com janela Kaiser, 32 coeficientes, 512 fases; controle dinâmico da taxa ±0,5% pela ocupação do buffer; buffer começa pela metade; `recomecar` após menu/estado sem xrun falso |
| R8 | **FSR e pixel nítido** | Otimizações 2/3, E11 | Ampliação: FSR (nitidez Suave/Média/Alta), bilinear, pixel nítido; resolução automática (degraus 1280×720 → 640×360); padrão por sistema (2D pixel nítido; 3D FSR) |
| R9 | **Ajustes em camadas** | E11 (12.11) | `config/<sistema>/.sistema.conf` + arquivo do jogo; fábrica → sistema → jogo, chave por chave; "Vale para: só este jogo / todos do sistema" |
| R10 | **Perfil de energia por sistema** | E11 | Nintendo / Economia / tetos validados; no Switch homebrew vira a escolha de clock do `apm/pcv` quando permitido (ver decisões) |
| R11 | **RetroAchievements** | 12.12 | Login por token (QR ou teclado), `rc_client`; hash em thread de prioridade baixa; filas só quando há resposta; **jogo não reconhecido**: escolha pelo nome (`gameslist` + `hashlibrary`, cache 7 dias), modo espectador (nada vai à conta), lembrar escolha; sem hardcore |
| R12 | **Velocidade** | 13.3 | 1× · 1,5× · 2× · 3× · Máximo pela barra; "pedido X×, chegou Y×"; som agudo sem estalo (mudo no Máximo); volta a 1× ao fechar |
| R13 | **Voltar no tempo** | 13.12 | Liga por jogo se estado ≤ 8 MB e salvar ≤ 6 ms; foto por segundo só com folga; até 1 min |
| R14 | **Hacks / trapaças** | 13.4, 13.4b, 13.4c | Busca na hora só do jogo aberto: base `.cht` da libretro (10 sistemas), Sharkive (3DS), `.pnach` (PS2, shadowninja826 / xs1l3n7x); liga/desliga por item; aviso de RA |
| R15 | **Saves na nuvem (Google Drive)** | 13.1, 13.2, 13.2b, 13.7–13.9 | Login por QR (`google.com/device` + código), escopo `drive.file`, só o token de renovação (arquivo 0600); pasta `RhOS/saves`, `RhOS/estados`; baixa antes de abrir, sobe depois de fechar, nada durante o jogo; conflito "console / nuvem" pelo md5 + manifesto; fila sem internet; **Desfazer** save; ajustes e "Continuar" na nuvem; estado da nuvem (em dia / subindo / sem internet / conflito / erro) |
| R16 | **Jogos pelo link do Drive** | 13.6 | Página da rede local com QR ("Adicionar jogos"): manda arquivo ou cola link (inclusive link do Drive) |
| R17 | **Medida repetível (`medir`)** | E1 B3, 12.4 | Roda o núcleo sem limite a partir de um estado, mede ms por quadro (mediana, p99, piores) e o hash da imagem final |
| R18 | **Registro e coleta** | E2, E11, M4 | Linha a cada 5 s; por partida: ritmo, xruns, tempo do núcleo, RA (média/pior/hash), nuvem, velocidade pedida × real; seção "Por emulador" |
| R19 | **Menu com ab_glyph** | E3 | Fonte lida letra a letra, com kerning (no RH-Emu: o mesmo princípio, atlas sob demanda) |
| R20 | **Controles por jogo/sistema** | E11 | "Vale para" também nos controles; vibração (v25) |
| R21 | **Limite de FPS** | Otimizações 3 | 30/40/60/sem limite pela barra |

Descartado pelo dono e que **não volta**: mods (13.5), sincronia da pasta de jogos do Drive (13.6, parte 2).

## Problemas conhecidos (a evitar no RH-Emu)

- Nuvem dava "conflito" na primeira subida (12/12): erro de sincronia, não conflito real.
- PS2 lento (GoW II 22–26 FPS) com ARMSX2 (Vulkan, 2 threads de software): é o motivo do tradutor
  próprio do EE/VU e do GS em ubershader.
- Travadas por compilação de sombreador (shaderc no PS2): motivo dos ubershaders.
