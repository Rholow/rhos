# RH-Emu — Plano

> **Comece pelo `ESTADO.md`** (resumo: versão, onde fica cada parte, consoles, pendências, regras e próximo passo).

> **Onde parou (02/01/2027, Prompt P2):** o PS2 parando no quadro 1 (D-675 a D-685) está no main, para a v0.4.5; a versão continua 0.4.4.
> As chamadas trocadas vão para a função do jogo e voltam para EPC + 4, e um tratador que não volta não fecha mais o jogo. Reproduzido e
> corrigido com programas nossos, não provado com o jogo. **Próximo passo:** publicar a v0.4.5; com o `log.txt`, o `comparacao-<jogo>.txt` e
> o `comparacao-ps2-preso.txt` do dono, ler as linhas da tabela "PS2: as linhas do log desde o Prompt P2" (`diagnostico.md`) e o topo do
> `ps2-preso.txt`, que dizem qual tratador não volta e o que ele espera.

> **Prompt F4 (02/01/2027):** RH-Emu 0.4.4 (D-665), com os Prompts P1 e R, publicado no RH Pack
> [v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4) (tag no `18a5541`, D-667), e o roteiro da v0.4.4 no topo do `teste-final.md`
> (D-666: o login das conquistas, o Budokai 3 pela placa por 30 s e o God of War). A v0.4.3 foi apagada. **Próximo passo:** com o `log.txt` e,
> se existir, o `ps2-preso.txt` que o dono mandar, ver até onde o Budokai 3 foi e o que o God of War faz; depois, a v0.5.

> **Prompt P1 (02/01/2027):** o Prompt P1 (PS2 sem imagem, D-625 a D-636) está no main, para a v0.4.4; a versão continua 0.4.3. A tela
> preta do Budokai 3 era a troca da chamada do sistema 0x83, que o nosso kernel recusava: reproduzida e corrigida num programa nosso, não
> provada com o jogo. **Próximo passo:** publicar a v0.4.4 (a compilação do Windows, que o Prompt R
> tinha quebrado, foi consertada no `fab8dcc`) (o roteiro é a parte 7.0m do `rhpack/docs/teste-final.md`); com o `log.txt` e o
> `ps2-preso.txt` do dono, ver até onde o jogo foi. Se ele parar de novo, o arquivo traz o laço desmontado, as últimas chamadas do sistema
> e o que foi lido do kernel. No pack, pôr `ps2-preso.txt` na lista do "Pegar do console" (`rhpack/apps/rhtransfer/source/pegar.c`)
> dispensa a cópia `comparacao-ps2-preso.txt` (D-628).

> **Prompt R (02/01/2027):** o login das conquistas mais claro (D-645 a D-654) está no main, para a v0.4.4: o teclado com "Passo 1 de
> 2"/"Passo 2 de 2", a página "Entrar no RetroAchievements", as mensagens em português, "Digitar pelo celular" com QR e código, e o
> `--conquistas --voltar`, que o RH Setup 0.4.1 e o RH Launcher 0.3.5 usam. A bateria do Actions ficou verde no `fab8dcc`
> ([53250307798](https://github.com/Rholow/rhos/actions/runs/53250307798)) e o build do pack no `bafbc11` ([53267104580](https://github.com/Rholow/rhos/actions/runs/53267104580)). **Próximo passo:** com a v0.4.4,
> o dono faz "Novo na v0.4.4: login das conquistas" do `teste-final.md` (parte 7.0n do pack).

> **Prompt F3 (01/01/2027):** RH-Emu 0.4.3 (D-615), com os Prompts U e L, publicado no RH Pack
> [v0.4.3](https://github.com/Rholow/rhos/releases/tag/v0.4.3) (tag no `ed173a7`, D-617), e o roteiro da v0.4.3 no topo do `teste-final.md`
> (D-616). **Próximo passo:** o dono faz o roteiro no console e manda os logs; depois, a v0.5.

> **Prompt L (01/01/2027):** o jogo escolhido numa faixa clara de ponta a ponta e a cena do jogo de fundo (D-590 a D-594) estão no
> main, para a próxima release (v0.4.3). **Próximo passo:** a parte 7.0l do `rhpack/docs/teste-final.md` no portátil e na TV.

> **Prompt U (01/01/2027):** o `--nuvem` (D-605 a D-608) está no main, para a próxima release: o RH Setup e o RH Launcher abrem a
> tela da nuvem do RH-Emu e ele volta para quem chamou. **Próximo passo:** a parte 7.0k do `rhpack/docs/teste-final.md` no console.

> **Onde parou (01/01/2027):** o Prompt 4 (2 jogadores, vibração, trapaças e patches de fã, D-500 a D-511 e D42-10 a D42-13) está no
> main, para a v0.4.2 (a publicada é a 0.4.1). **Próximo passo:** o Prompt O (otimizações dos núcleos e barra lateral), se ainda não
> entrou, e depois publicar a v0.4.2; o dono faz as partes 7.0c a 7.0i do `rhpack/docs/teste-final.md` com ela.

> Mantido a cada fase. Última atualização: **26/12/2026 (Prompt 7: RH-Emu 0.4.0 publicado no RH Pack v0.4; ver o fim da "Situação")**. **A v0.1 está fechada** (Fases 0 e 1, S2,
> S3, S3b, S4, S4b e S5) e a **S6 (PS2) está feita no código**: onze consoles prontos nos testes da nuvem (NES, Super
> Nintendo, Game Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega Drive, PlayStation, PlayStation 2 e
> PSP). **A v0.2 saiu** (release v0.2 do RH Pack, RH-Emu 0.2.0). **A S7 está feita no código (24/12, RH-Emu 0.3.0).** **O que faltava no PS2 e no PSP também (D-117 a D-122).** **Os outros consoles 3D também, menos o 3DS (D-123 a D-138).** **Próximo passo: publicar a v0.3 (Prompt 6)**. O teste no
> Switch é um só, no fim: o roteiro único `rhpack/docs/teste-final.md` (o detalhe do RH-Emu fica em `teste-final.md`).

## Visão

O RH-Emu, o emulador que hoje roda dentro do RhOS (`rhos-emu` + a parte de emuladores da `rhos-ui`),
vira um **app próprio**, na pasta `rhemu/` do repositório `Rholow/rhos`, em duas versões:

| Versão | Plataforma | Base | Entrega |
|---|---|---|---|
| **Switch** | homebrew nativo do Nintendo Switch | devkitPro + libnx (CMake, alvo `switch`), vídeo em deko3d/OpenGL (ubershaders) | `sdmc:/switch/rhemu/rhemu.nro` |
| **PC** | Windows e Linux | SDL3 + Vulkan | `rhemu.exe` / `rhemu` |

No Switch, o RH-Emu entra no **RH Pack** (hoje a v0.2) como `rhemu.nro`, com as pastas
`sdmc:/switch/rhemu/bios` e `sdmc:/switch/rhemu/cache` criadas **vazias**. Um **forwarder `.nsp`
opcional** na tela inicial abre o `.nro` em modo aplicativo (memória cheia); ele é gerado pelo workflow
`forwarders` do GitHub Actions, com a chave do segredo `PROD_KEYS`, e vem **nos dois zips**, em `rhpack/instalar/`
(`RH-Emu.nsp`, com os outros quatro forwarders; C11-4 do `rhpack/docs/decisoes-v0.1.md`). O **RH Updater** atualiza o
RH-Emu trocando o `rhemu.nro`. O RH-Emu em si **não usa** `prod.keys`.

**Consoles:** os 16 do `rhemu/consoles.json` (gerado de `src/core/sistemas.cpp`). Prontos: NES, Super Nintendo, Game
Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega Drive, PlayStation, PlayStation 2, PSP, Nintendo 64,
Nintendo DS, Dreamcast e Saturn. "(em breve)": Nintendo 3DS.

**BIOS:** a de PS1/PS2 (e Saturn/Dreamcast quando o sistema pedir) é **sempre a do console do dono**,
colocada por ele na pasta `bios/`. Nada de BIOS no repositório, na nuvem ou no pacote.

### O centro: um tradutor universal

```
  código do jogo ─► tradutor de entrada (por CPU) ─► IR comum ─► otimizador comum ─► gerador de código
                    6502 · 65816 · 68000 · Z80                                       ├─ ARM64  (Switch)
                    ARM (ARMv4T/ARMv5)                                               └─ x86-64 (PC)
                    MIPS: R3000 · Allegrex · EE
                    SH: SH-2 · SH-4
                    VU (PS2)
```

- **Um tradutor de entrada por tipo de processador**, todos gerando a **mesma IR**.
- **Um otimizador comum** (dobra de constantes, propagação, código morto, flags mortas, e depois
  alocação de registradores e fusões) e **dois geradores**: ARM64 e x86-64. Um interpretador da IR
  serve de referência e de reserva.
- **Cache em disco:** cada bloco traduzido é salvo com a chave **xxh3 do código original + versão do
  tradutor** (+ CPU e endereço). Ao abrir o jogo de novo, o bloco já vem pronto; se o código mudou ou
  o tradutor mudou de versão, o bloco é descartado e refeito.
- **Reotimização em segundo plano:** o bloco traduzido às pressas (nível rápido) roda na hora; uma
  thread de prioridade baixa refaz com o otimizador completo e grava no cache como nível otimizado.
- **Dois modos opcionais, no mesmo cache:**
  - **Pré-converter:** a pessoa escolhe jogos ainda não traduzidos; o app percorre a ISO a partir do
    ponto de entrada (e dos outros executáveis do disco), seguindo os desvios, e traduz antes de
    jogar. O que não for alcançado fica para a tradução ao vivo.
  - **Otimizar jogos:** reotimiza no próprio aparelho os blocos traduzidos às pressas, de preferência
    no dock ou carregando.
- **O cache é pessoal e nunca é compartilhado** entre pessoas (não vai para a nuvem nem para o pacote).

### Em cima do tradutor

- **HLE onde der** (BIOS do PS1 em chamadas comuns, syscalls do PSP, IOP/SPU2 parciais do PS2);
  LLE quando o jogo precisar.
- **Gráficos traduzidos para a GPU:** OpenGL/deko3d com **ubershaders** no Switch (sem travadas de
  compilação), Vulkan no PC.
- **Banco de ajustes por jogo** (hacks de compatibilidade e de velocidade, por serial/CRC/hash).
- **Saves na nuvem** (Google Drive, login por QR, escopo `drive.file`, como na alfa 27).
- **Todos os recursos que o RH-Emu já tem**, nas duas versões (lista completa em `inventario.md`):
  FSR, RetroAchievements (com escolha manual de jogo não reconhecido, modo sem envio), controle de
  velocidade (1×–Máximo), barra lateral por cima do jogo, hacks/trapaças (`.cht`, Sharkive,
  `.pnach`), saves e estados no Google Drive (conflito, desfazer, ajustes e "Continuar" na nuvem),
  voltar no tempo, estados com gravação atômica, ritmo pela tela + reamostragem própria,
  ajustes em camadas fábrica → sistema → jogo, pixel nítido, medida repetível (`medir`), registro.

### Reaproveitamento (sempre da página original no GitHub, licença conferida)

- **Dynarmic** (ARM → ARM64/x86-64): referência e, se a licença e o tamanho couberem, back-end do GBA.
- **ARMSX2/PCSX2** (EE, VU, GS): ideias e partes do recompilador e do GS para o PS2.
- **MAME UML**: ideias de IR universal (formato de instrução, flags preguiçosas).
- **Chips de vídeo e som de núcleos existentes** (PPU/APU, VDP/YM2612, SPU, GPU do PS1...) adaptados
  ao nosso laço quando a licença permitir.

## Versões

| Versão | O que tem | Estado |
|---|---|---|
| **v0.1** | Fases 0, 1, S1 a S5. Prontos (vídeo, som e controle nos testes da nuvem): NES, Super Nintendo, Game Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega Drive, PlayStation e PSP. "(em breve)": PlayStation 2, Saturn, Dreamcast, Nintendo 64, Nintendo DS e Nintendo 3DS. Lista no `rhemu/consoles.json` (gerado de `src/core/sistemas.cpp`, C10-1 do rhpack) | ✅ fechada em 23/12/2026 |
| **v0.2** | **S6**: PlayStation 2 pronto nos testes da nuvem, com vídeo na placa, som, controle, cartão e perfis por jogo. Sai pelo Prompt Unificação v0.2 | ✅ publicada em 23/12/2026 (release v0.2 do RH Pack, tag no `6643a4c`) |
| **v0.3** | **S7 (feita em 24/12, D-108 a D-116)**: barra lateral, velocidade no menu e deko3d da S1; saves na nuvem; RetroAchievements; FSR; voltar no tempo; pré-converter em todos. **Prompt 4 (feito em 24/12, D-117 a D-122)**: overclock pelo Horizon OC, vídeos e estado salvo do PS2, som comprimido e vídeos do PSP, `.chd` e `.cso`. **Prompt 5 (feito em 24/12)**: Nintendo 64 (D-123, D-124), Nintendo DS (D-125 a D-128), Dreamcast (D-129 a D-132) e Saturn (D-133 a D-138); o que ficou aberto está na P-19. O Nintendo 3DS fica para a v0.4 | ⏳ |

## Fases

Legenda: ✅ feita · 🔄 em andamento · ⏳ a fazer.

### Fase 0 — Inventário e fundação ✅

- Ler o RhOS no Drive (só leitura) e nos branches de consulta; inventário do RH-Emu
  (`docs/inventario.md`); o que não deu para abrir vai para `docs/pendencias.md`.
- `rhemu/.gitignore` (chaves, BIOS, firmware, jogos, ISO, NSP, builds, `bios/`, `cache/`,
  `forwarders/`).
- Estrutura da pasta, CMake do PC, decisões em `docs/decisoes.md`, este plano.

### Fase 1 — Núcleo do tradutor ✅

- IR comum (valores de 32 bits, blocos lineares com saídas laterais, chamadas de ajuda para HLE).
- Otimizador comum (nível rápido e nível completo).
- Interpretador da IR (referência).
- Geradores **x86-64** e **ARM64** (memória executável portável: Linux/Windows/Switch).
- Cache em disco (xxh3 + versão do tradutor), invalidação por byte escrito (filtro por página), reotimizador em
  segundo plano.
- Primeiro tradutor de entrada: **6502** (NES/2A03 sem BCD e 6502 com BCD), validado pelo teste
  funcional público do 6502 nos três caminhos (interpretador da IR, x86-64 e ARM64 sob qemu).

### Fase 1 (complemento) — biblioteca `rhemu-core` ✅

- Interface **`rhemu::Core`** (`include/rhemu/core.hpp`): carregar jogo, rodar um quadro, entrada, saída de
  áudio e vídeo, salvar e carregar estado, SRAM, opções, trapaças, medidor. É própria, não a API libretro
  (D-26).
- **Adaptador libretro** (`NucleoLibretro`, só no PC): roda os núcleos que o RhOS usava, entre eles o LRPS2
  (PS2) para comparação.
- Recursos portáveis do `rhos-emu` reescritos sem RhOS/Linux: estados com slots e gravação atômica, `.srm`,
  ajustes em camadas, trapaças `.cht`, reamostrador sinc-Kaiser e velocidade (`origem.md`).
- **Front-end headless** (`rhemu-headless`): 60 s de jogo, hash xxh3 por quadro, roteiro de botões, estado.
- **Medidor por quadro**: EE, VU1, GS, áudio (tempo de CPU por thread, patch de nomes no LRPS2 e perfil
  interno do LRPS2 para o SPU2).
- CMake com os alvos `pc` e `switch` (D-25); passo a passo do God of War no PC em `teste-fase1.md`.

### Trilha Switch

| Fase | Conteúdo | Estado |
|---|---|---|
| **S1** | App homebrew: `rhemu.nro` (libnx), pastas `bios/` e `cache/`, biblioteca de jogos, entrada, áudio (ritmo pela tela + reamostragem), vídeo deko3d/OpenGL, menu e barra lateral, estados atômicos, saves locais, velocidade, registro. **Feito:** `rhemu.nro` com OpenGL ES (switch-mesa), audren, HID, log no nxlink e no `log.txt`, aviso do modo Álbum, lista de SNES, pausa com estado, `.srm`, contador e resumo de FPS, SNES (LakeSnes, interpretador). **Falta:** barra lateral, velocidade no menu, deko3d | 🔄 |
| **S2** | Consoles 8/16 bits: **NES** (6502), **SNES** (65816 + SPC700 por HLE/LLE), **Mega Drive** (68000 + Z80); tradutores 65816, 68000 e Z80; PPU/VDP e som; pixel nítido; trapaças `.cht`; RetroAchievements. **Feito:** IR comum em `src/core/jit` (registradores virtuais, flags preguiçosas, memória por console, ciclos, espaço para vetores), gerador ARM64 com `jitCreate`, ligação direta entre blocos, modo de comparação tradutor × interpretador, tradutor 6502 e núcleo de NES (mappers 0, 1, 2, 3, 4, 7). **Falta:** 65816 (SNES pelo tradutor), 68000/Z80, gerador x86-64 na IR nova (P2, P-10) | 🔄 |
| **S3** | **Cache em disco e thread de tradução** (D-61 a D-65): cada bloco salvo em `cache/<jogo>/` com a chave xxh3 do código original + versão do tradutor (versão diferente = descartado); cache lido e instalado antes da primeira tela; tradução numa thread no 3º núcleo com prioridade baixa; limite por jogo (`cache_mb` no `rhemu.ini`) e limpeza dos blocos velhos; uso registrado e os mais usados otimizados primeiro na sessão seguinte; teste `cache` (a mesma ROM duas vezes, a 2ª com menos quadros acima de 33 ms); `tools/testar-ci.sh` e o workflow do Actions | ✅ |
| **S3b** | **Pré-converter** e **Otimizar jogos** (D-66 a D-70): leitor de jogos (vetores dos cartuchos; executável do disco no PS1/PS2/PSP/Saturn/Dreamcast e os módulos IRX do PS2; ISO, BIN/CUE e GDI); descoberta estática a partir das entradas, com os bancos do mapper, para o cache da S3; Otimizar termina os blocos rápidos e gera o código que falta; tela **Biblioteca** com marcação, Pré-converter, Otimizar e barra por jogo; só no dock ou carregando (`so_dock_ou_carregando`), com pausa e retomada; teste `preconverter` (pré-convertida, a ROM de estresse tem menos quadros acima de 33 ms em 1 minuto de jogo) | ✅ |
| **S3c** | **GBA** (tradutor ARM/Thumb, com Dynarmic como referência ou back-end); FSR; voltar no tempo (era a "S3" antes da D-61) | ⏳ |
| **S4** | **Tradutores de entrada dos consoles 2D e do PS1** (D-71 a D-78): MIPS R3000A + GTE (PS1), ARM7TDMI (GBA), 65C816 (o SNES troca a CPU do LakeSnes pelo tradutor), 68000 (Musashi como referência) e Z80 (Mega Drive, Master System, Game Gear), SM83 (Game Boy e Color); código que se reescreve no mesmo bloco na IR comum; modo de comparação no CI com um teste livre por processador; tabela de consoles (`sistemas.cpp`) com pastas e extensões na biblioteca; seção "Consoles 2D e PS1 (S4)" do `teste-final.md` | ✅ |
| **S4b** | **Núcleos dos consoles 2D e do PS1** com os chips reaproveitados (licença conferida, D-78) e a CPU pelo tradutor: GB/GBC (SameBoy, Expat; `dmg-acid2`/`cgb-acid2` no CI), MD/SMS/GG (VDP, YM2612 pelo ymfm, SN76489), GBA (PPU e som), PS1 (GPU em ubershader, SPU, CD-ROM, HLE da BIOS onde der, BIOS do dono obrigatória) **Feito:** GB/GBC (D-81), MD/SMS/GG (D-82), GBA (D-83), PS1 (D-84; GPU por software, o ubershader fica para depois) | ✅ |
| **S5** | **Consoles 3D** (D-85 a D-100): **PSP** (Allegrex com VFPU, sistema em HLE, GE, som; abre jogos, com as faltas da P-18); tradutores **SH-4** (Dreamcast) e **SH-2** duplo (Saturn), **VR4300** (N64), **ARMv5TE** (DS) e **ARMv6K com VFPv2** (3DS), todos na IR comum; camada 3D comum com ubershader compilado pelo UAM; chips dos outros cinco escolhidos (`origem.md`), ainda não trazidos: eles aparecem com "(em breve)" (P-19) | ✅ |
| **S6** (v0.2) | **PS2** (D-101 a D-107): tradutor EE com MMI e FPU, VU0/VU1 na mesma IR, IOP com o R3000A da S4 e o sistema em HLE, kernel do EE em HLE, GS num sombreador de computação só, SPU2, disco, cartão, VU1 e GS em thread própria, perfis por jogo e overclock opcional pelo sys-clk. Na v0.3 ganhou os vídeos dos jogos (D-118), o estado salvo (D-119), `.chd`/`.cso` (D-120) e o Horizon OC (D-117). O que falta: P-20 | ✅ |
| **S7** (v0.3) | Feita: barra lateral (D-108), som sem estalo (D-109), velocidade (D-110), voltar no tempo (D-111), deko3d no app (D-112), FSR 1 (D-113), pré-converter em todos (D-114), Google Drive (D-115) e RetroAchievements (D-116). O teste no console está em `teste-final.md`, "S7 parte 1" e "S7 parte 2" | ✅ |
| **Chips 3D** (v0.3; o 3DS na v0.4) | Nintendo 64, Nintendo DS, Dreamcast e Saturn feitos. Vídeo e som do **Nintendo 3DS** sobre os tradutores da S5 e a camada 3D comum (escolhidos em `origem.md`, P-19) | ⏳ |

### Trilha PC

| Fase | Conteúdo | Estado |
|---|---|---|
| **P1** | Base do PC: SDL3 (janela, controle, som) + Vulkan, mesmo layout e telas do Switch, pastas `bios/` e `cache/` ao lado do executável (ou em `%APPDATA%`/`~/.local/share`) | ⏳ |
| **P2** | Consoles 2D e GBA no PC com o gerador x86-64 (o que já roda no Switch). No começo da P2 sai o tradutor antigo da Fase 1 (`src/tradutor`, `src/cpu`; lista na D-56). | ⏳ |
| **P3** | PS1, Saturn, Dreamcast e PSP no PC com Vulkan | ⏳ |
| **P4** | PS2 no PC | ⏳ |
| **P5** | Recursos de nuvem/RA/FSR completos no PC, instalador/pacote Windows e Linux, builds limpas | ⏳ |

As trilhas andam juntas: tudo o que é comum (tradutor, núcleos dos consoles, recursos) é escrito uma
vez; cada fase S/P traz só a parte específica da plataforma.

## Regras que valem em todas as fases

- **O dono não roda nada no PC:** compilar, testar e publicar é só na nuvem e no GitHub Actions.
- **Nenhum teste no Switch entre fases:** um teste só, no fim, depois da release do RH Pack
  (`teste-final.md`). Cada fase acrescenta a seção dela nesse arquivo.
- Trabalhar só dentro de `rhemu/`; commit e push no `main`.
- Nunca enviar jogos, BIOS, firmware, `prod.keys` ou qualquer chave ao GitHub.
- O Drive (`RhOS`) é só consulta; sem exceção (os forwarders saem pelo Actions, não pelo Drive; D-79).
- Ao gerar uma build nova, apagar as builds antigas (`rhemu/build*`); **nunca** apagar código de
  consulta.
- Nada pode depender só desta sessão: o código fica no `main` do `Rholow/rhos` (nada no PC do dono). Dependências
  externas são baixadas por script, com versão fixa (ver `docs/compilar.md`).
- Decisões tomadas sem perguntar vão para `docs/decisoes.md`; o que ficou faltando, para
  `docs/pendencias.md`.

## Situação

- **17/12/2026** — Fase 0 concluída (inventário pelas notas do Drive; código-fonte do rhos-emu
  pendente, ver `pendencias.md`).
- **17/12/2026** — Fase 1 concluída. O tradutor 6502 passa no teste funcional público do 6502
  (Klaus Dormann, decimal ligado, sucesso em $3469, 96.241.370 ciclos) em 4 rodadas nos três
  caminhos: interpretador da IR, gerador x86-64 e gerador ARM64 (qemu), com cache em disco frio,
  cache lido do disco e reotimização em segundo plano. Com cache, 305 mil traduções viram 2.639
  (o teste reescreve o próprio código). `teste_ir`: 3.000 blocos aleatórios sem divergência em
  x86-64 e ARM64; mutações propositais nos geradores são detectadas. Próximas: S1 (.nro) e P1
  (base PC).
- **17/12/2026** — Fase 0 complementada (pedido novo, só leitura do Drive, sem código):
  `recursos.md` (47 recursos com o arquivo do RhOS e se dependem dele), `diagnostico.md` (PS2 = ARMSX2,
  derivado do PCSX2, GPL-3.0, com JIT ARM64 para EE, IOP, VU0 e VU1; dependências do RhOS/Linux;
  gráficos; build; saves e nuvem) e `medir-fps.md` (passo a passo para o dono anotar o FPS do God of
  War II e de mais dois jogos de PS2 no RhOS atual). Os números do dono entram aqui como "antes".
- **17/12/2026** — Fase 1 complementada (pedido novo): biblioteca **`rhemu-core`**, com a interface
  `rhemu::Core` própria (avaliação da libretro em D-26), o adaptador libretro, os recursos portáveis do
  `rhos-emu` reescritos em C++ (o código Rust segue inacessível, D-28, `origem.md`), o front-end
  **`rhemu-headless`** e o **medidor por quadro** (EE, VU1, GS, áudio). Testes: 5 de 5 no Linux x86-64 e em
  ARM64 (qemu), e o hash do núcleo "teste" é o mesmo nos dois. Compila para Windows (MinGW, sem rodar, D-33)
  e para Switch (`rhemu-headless.nro`). O LRPS2 com o patch de nomes de thread compilou e carregou no
  adaptador; sem BIOS na nuvem, o God of War fica para o PC do dono (`teste-fase1.md`, P-8). Próximas: S1
  (`.nro`) e P1 (base PC).
- **17/12/2026** — **Fase S1** (primeira parte): front-end do Switch `rhemu.nro` (devkitA64 + libnx 4.12):
  - vídeo OpenGL ES 2 pelo switch-mesa, som audren a 48 kHz com reamostragem pela fila, controles HID;
  - log no nxlink e em `sdmc:/switch/rhemu/log.txt`;
  - pastas `bios/` e `cache/` criadas vazias;
  - aviso quando aberto pelo Álbum;
  - núcleo de SNES leve só com interpretador (LakeSnes, MIT, D-35).

  A lógica do app (`src/app`) é portátil e testada no PC com uma plataforma falsa (D-41). Testes: 8 de 8
  no x86-64, e o hash do SNES (`72c84029ad679531`) é igual no ARM64 (qemu). O `.nro` compila sem avisos,
  mas não rodou num Switch: o dono testa os 60 FPS no portátil e na TV com `teste-s1.md` (P-9).
- **17/12/2026** — **Fase S2** (primeira parte): o **tradutor universal novo** em `src/core/jit` (D-44 a D-50):
  - IR SSA com registradores virtuais, flags calculadas só quando usadas (`SomaF`/`SubF` + `CarryDe`/`OverflowDe`;
    N e Z do 6502 guardados como valor), memória definida pelo console (página direta = RAM/ROM, nula =
    chip), contagem de ciclos e a faixa `V128` reservada para vetores. O que veio de ideia do MAME UML e
    do Dynarmic está em D-44;
  - gerador ARM64 (alocação linear de registradores, caminho rápido de memória em linha, ciclos
    acumulados), memória executável pela `jitCreate` da libnx, ligação direta entre blocos por remendo, e
    invalidação por troca de banco e por escrita em código;
  - modo de comparação: cada fatia roda no tradutor e de novo no interpretador independente, e para na
    primeira diferença de registrador, memória, acesso ou ciclos, com relatório;
  - tradutor de entrada 6502/2A03 e o núcleo de NES (D-51).

  Testes: `jit`, `nes` e `app` no x86-64 (a IR interpretada) e no ARM64 pelo qemu (o gerador). O nestest
  bate com o `nestest.log` linha a linha, o Klaus Dormann chega em $3469 e os `instr_test-v5` do blargg
  passam nos três modos e com a comparação ligada. O `.nro` compila sem avisos, mas não rodou num Switch:
  o teste no Switch ficou para o teste final único (`teste-final.md`, D-58).
- **17/12/2026** — **Fase S3**: cache em disco e thread de tradução (D-61 a D-65), em `src/core/jit`
  (`cache_disco`, `fila_traducao` e o executor):
  - cada bloco vai para `sdmc:/switch/rhemu/cache/<jogo>/<cpu>.rhc` (no NES, `nes-<xxh3 da ROM>/2a03.rhc`)
    com a chave PC + xxh3 do código original, a IR, o código ARM64 pronto e o uso; o cabeçalho tem as
    versões (formato, IR, tradutor, gerador) e versão diferente descarta tudo;
  - ao abrir o jogo, o cache é lido e instalado antes da primeira tela (os mais usados primeiro; o código
    dos outros bancos já vai para a memória executável);
  - o bloco novo roda na hora pela IR sem otimizar, e uma thread no núcleo 2 com prioridade baixa otimiza e
    gera o código; o resultado volta para o bloco e para o cache;
  - limite `cache_mb` (padrão 128) no `rhemu.ini`, com os blocos usados há mais tempo saindo primeiro; uso
    com meia-vida por sessão; na sessão seguinte, os blocos que ficaram no nível rápido vão para a thread
    em ordem de uso.

  Testes: 11 de 11 no x86 e no ARM64 (qemu). O `teste_cache` confere o arquivo (versão, corrupção, limite,
  meia-vida), a ordem de uso da thread, a ROM livre 240pee duas vezes (2ª: 152 de 152 blocos antes da 1ª
  tela, nada traduzido, mesmo resultado) e uma ROM de estresse duas vezes: no ARM64 pelo qemu, 57 → 0
  quadros acima de 33 ms. O `.nro` compila sem avisos. `tools/testar-ci.sh` e
  `.github/workflows/rhemu.yml` rodam tudo isso no GitHub. O teste no Switch é a seção "Cache (S3)" do
  `teste-final.md`.
- **17/12/2026** — **Fase S3b**: Pré-converter e Otimizar jogos (D-66 a D-70):
  - leitor de jogos (`src/core/leitor`): NES, SNES, GBA e Mega Drive pelos vetores; PS1 e PS2 pelo
    `SYSTEM.CNF` (PS-X EXE, ELF e os módulos `.IRX` soltos e dentro dos `IOPRP*.IMG`), PSP pelo `PARAM.SFO`,
    Saturn e Dreamcast pelo cabeçalho; ISO, BIN/CUE de 2352 e GDI; `.chd` e `.cso` desde a v0.3 (D-120); `.cdi`/`.pbp` ainda não;
  - descoberta estática (`jit/descoberta`): segue saltos, desvios, chamadas e a volta delas, em todos os
    bancos que o mapper pode trocar, e traduz cada bloco alcançado para o cache da S3;
  - Otimizar: termina no cache os blocos que ficaram no nível rápido e gera o código ARM64 que falta;
  - tela **Biblioteca** (X na lista): marcar, Pré-converter, Otimizar, Pausar, barra por jogo; uma thread
    no núcleo 2 com prioridade baixa, só no dock ou carregando por padrão, parada enquanto um jogo está
    aberto, com retomada do ponto onde parou.

  Testes: 12 de 12 no x86 e no ARM64 (qemu). O `teste_preconverter`: leitor com imagens montadas pelo teste,
  240p test suite com 95% dos blocos achados pela varredura, pausa e retomada com o mesmo resultado,
  Otimizar, e a ROM de estresse sem e com pré-conversão: no ARM64 pelo qemu, **57 → 0** quadros acima de
  33 ms em 1 minuto de jogo. O teste no Switch é a seção "Pré-converter e Otimizar (S3b)" do
  `teste-final.md` (passo 7 de 4a e seção 4c).
- **17/12/2026** — **Fase S4** (em andamento; primeira parte): IR comum ampliada para todos os consoles (D-71:
  64 registradores, 32 ajudas, `MulAlto`, `Ror`, leitura/escrita de 16/32 bits direto com ordem de bytes,
  PC de até 32 bits com tabela de dois níveis) e três tradutores de entrada novos, todos com o modo de
  comparação no CI: **MIPS R3000A + GTE** (PS1, D-71; SingleStepTests r3000 sem diferença e programas
  aleatórios), **ARM7TDMI** (GBA, D-72, sem o Dynarmic; `arm.gba` e `thumb.gba` do jsmolka passam e 300
  programas aleatórios sem diferença) e **65C816** (SNES, D-73; referência = CPU do LakeSnes; SingleStepTests
  65816 sem diferença tradutor × referência). O modo de comparação passou a guardar só as páginas do mapa
  que mudam (o teste do R3000 caiu de 45 s para 7 s). **Próximo passo:** trocar a CPU do LakeSnes pelo
  tradutor no núcleo de SNES; 68000 e Z80 (Mega Drive), SM83 (GB/GBC), Z80 (SMS/GG); núcleos com os chips
  reaproveitados; biblioteca com extensões e pastas; seção "Consoles 2D e PS1 (S4)" do `teste-final.md`.
- **18/12/2026** — **Fase S4** (tradutores) concluída. SNES pela CPU traduzida 65C816 (D-74). **Z80** (D-75;
  referência = `z80.h` do floooh/chips, zlib; SingleStepTests z80 sem diferença tradutor × referência e ~780 mil
  instruções aleatórias). Os aleatórios acharam código que reescreve a instrução seguinte no mesmo bloco: a IR
  comum ganhou o registrador `kRegCodigoEscrito` e `Montador::fim_instrucao`, que sai do bloco logo depois da
  escrita (vale para 6502, 65C816, ARM7TDMI, Z80, SM83 e 68000). **SM83** (D-76; interpretador próprio;
  SingleStepTests sm83 47.936 testes sem diferença). **68000** (D-77; referência = Musashi 4.60, MIT;
  SingleStepTests 680x0 29.263 testes e ~190 mil instruções aleatórias sem diferença tradutor × Musashi).
  **Biblioteca** (D-78): tabela `src/core/sistemas.cpp` com pasta e extensões de cada console; GB, GBC, GBA,
  SMS, GG, MD e PS1 aparecem com "(em breve)". PC Engine não estava no RH-Emu antigo e fica de fora.
  Testes: 18 de 18 no PC; `tools/testar-ci.sh pc` (PC, ARM64 pelo qemu e Windows) passou. No qemu o
  `nes` leva ~15 min e o `jit` ~8: os testes ARM64 passaram a rodar em paralelo (menos `cache` e
  `preconverter`, que medem tempo e rodam sozinhos) e o limite do job no Actions subiu de 60 para 90 min. **Próximo passo: S4b**,
  começando pelo GB/GBC com os chips do SameBoy (Expat) e a CPU pelo tradutor SM83, andando junto na fatia
  do executor como o LakeSnes na D-74, com `dmg-acid2`/`cgb-acid2` (MIT) no CI; depois MD/SMS/GG, GBA e PS1.
- **18/12/2026** — **Forwarders pelo GitHub Actions** (prompt à parte, D-79; D-59 e D-60 atualizadas).
  Workflow `forwarders` (só manual: todos, rhemu, rhlauncher, geforcenow, xboxcloud, moonlight) gera e confere
  os cinco `.nsp` e publica só como artefato de 1 dia. O hacBrewPack original não existe mais: o `.nsp` é montado
  por `rhpack/tools/nsp_pack.py` e conferido pelo hactool original. Rodou com chave de teste: os cinco saíram e
  passaram na conferência (Title ID, nome, ícone, hashes, CNMT). O segredo `PROD_KEYS` **não** foi criado pela
  sessão (proxy recusa a API de segredos; o Drive só entrega a chave dentro da conversa): P-4 diz como o dono
  cria. `teste-final.md` seção 10 e `rhpack/docs/testes.md` seção 15 trocadas pelo passo a passo do Actions.
  **Próximo passo:** o dono cria o segredo `PROD_KEYS` e roda o workflow com "todos"; o desenvolvimento segue na
  **S4b** (GB/GBC primeiro), como acima.
- **22/12/2026** — **Fase S4b** (em andamento), um console por vez, com commit e push no fim de cada um:
  - **GB/GBC feito** (D-81): chips do SameBoy, CPU pelo tradutor SM83 (acessos no ciclo de máquina exato);
    `dmg-acid2`, `cgb-acid2`, blargg, 240p e µCity no teste `gb` do CI. Perderam o "(em breve)".
  - **MD/SMS/GG feitos** (D-82): VDPs e PSG reescritos a partir do ares, FM do ymfm, 68000 e Z80 pelo tradutor, com
    interrupção na instrução certa; exemplos do SGDK, SMS Test Suite e GG Test Suite no teste `md` do CI. Perderam o
    "(em breve)".
  - **GBA feito** (D-83): vídeo, som, DMA e timers reescritos a partir do SkyEmu, esperas da memória pela IR comum
    (`CiclosTab`), BIOS do dono ou a livre do Cult-of-GBA; gba-tests, 240p e µCity Advance no teste `gba` do CI.
    Perdeu o "(em breve)". O teste `nes` virou três (`nes-cpus`, `nes-comparar`, `nes-quadros`), que correm juntos:
    numa máquina lenta do Actions ele passava dos 25 min pelo qemu.
  - **PS1 feito** (D-84): GPU, SPU, MDEC, CD-ROM, controle e cartão de memória reescritos a partir do ares, BIOS do dono
    obrigatória; ps1-tests (com as capturas do console), um CD nosso (dados, faixa de áudio, XA, cartão) e a 240p Test
    Suite no teste `ps1` do CI, com a OpenBIOS só ali. Perdeu o "(em breve)". O app passou a abrir discos.
  - **Próximo passo: S5**, Saturn (dois SH-2, 68000 de som, VDP1/VDP2, SCSP) e Dreamcast (SH-4, PowerVR2, AICA): os
    tradutores SH-2 e SH-4 na IR comum, com testes livres e o modo de comparação, e depois os chips. Pendente da S4b, sem
    travar a S5: `.chd` e `.pbp`, troca de disco, vibração e segundo cartão no PS1; medir o PS1 no Switch no teste final.
- **23/12/2026** — **Fase S5** concluída, um item por commit:
  - **PSP** (D-85 a D-90): ponto flutuante e vetores na IR comum, tradutor Allegrex com VFPU, sistema em HLE, GE e som.
    Programas livres do pspautotests, com a saída de um PSP de verdade, nos testes `psp-*` do CI. Perdeu o "(em breve)".
  - **SH-4 e SH-2** (D-91, D-92), com os dois SH-2 do Saturn; SingleStepTests `sh4` e programas aleatórios no teste `sh`.
  - **VR4300, ARMv5TE e ARMv6K** (D-93 a D-95), com gabaritos nossos do qemu nos testes `vr4300` e `arm_novas`.
  - **Chips avaliados** (D-96) e **biblioteca** (D-97, D-98): Saturn, Dreamcast, N64, DS e 3DS com "(em breve)".
  - **Ubershader** (D-99): um shader de computação só, compilado pelo UAM no CMake do Switch. No CI roda no OpenGL por
    software do Mesa contra o desenhista por software (`g3d`) e com os programas de vídeo do PSP (`psp-placa`).
  - **Ficou de fora:** os chips de vídeo e som de Saturn, Dreamcast, N64, DS e 3DS (P-19); no PSP, ATRAC3/3+, MP3, vídeo PMF
    e o resto da P-18. Nenhum jogo comercial foi testado (P-17) e a velocidade no Switch não foi medida.
  - **Próximo passo: S6, o PS2.** Começar pelo tradutor do EE: partir de `src/core/mips/vr4300*` (registradores de 64 bits em
    pares) e acrescentar os de 128 bits, a MMI e o COP1 (que não tem NaN nem infinito); gabaritos do `qemu` e programas do
    ps2autotests (`unknownbrackets/ps2autotests`; conferir a licença); depois VU0/VU1, o IOP com o R3000A da S4 e o GS sobre `src/core/g3d`.
- **23/12/2026** — **Prompt B: unificação e v0.1 fechada.** `rhemu/consoles.json` gerado pela ferramenta `rhemu-consoles` a partir
  de `src/core/sistemas.cpp` (campo novo `aviso`), com o teste `consoles` no CI; o pack lê só ele (a reserva do rhpack saiu).
  O roteiro do teste final passou a ser um só, `rhpack/docs/teste-final.md`; `teste-final.md` daqui aponta para ele e a
  tabela de pastas mostra os dez consoles que já vêm no pack. Release v0.1 refeita no lugar (veja `rhpack/docs/PLANO.md`).
  **Próximo passo: a v0.2**, começando pela S6 (PS2): o tradutor do EE a partir de `src/core/mips/vr4300*` (registradores de
  64 bits em pares) com os de 128 bits, a MMI e o COP1; gabaritos do `qemu` e do ps2autotests (conferir a licença).
- **23/12/2026** — **Prompt 11: fase S6 (PS2)**, um item por commit:
  - **EE** (D-101), **VUs** (D-102) e **IOP** (D-103) na IR comum, com o modo de comparação no CI.
  - **Console e GS** (D-104): kernel em HLE, DMA, VIF, GIF, SPU2, cartão e disco; o GS desenha na placa, com o desenhista por
    software de referência; fastmem na RAM.
  - **O que travava o God of War** (D-105): nada compila durante o jogo, VU1 e GS em thread própria com resultado sempre igual,
    ritmo pela tela e espera vazia do EE pulada.
  - **Perfis e overclock** (D-106), com `overclock=0` de fábrica.
  - **PS2 pronto na tabela** (D-107), com aviso do que falta, e "Medir 3 minutos" no menu de pausa.
  - **Testes livres:** ps2autotests (44 dos 55 programas iguais ao console, 11 diferenças conhecidas; 23 módulos do IOP) e um disco
    nosso que confere imagem, som, controle e leitura. No PC e no ARM64 pelo qemu.
  - **Não dá para saber na nuvem:** se um jogo comercial abre, e a velocidade no Switch. O roteiro é "PS2 (S6)" no `teste-final.md`.
  - **Próximo passo: Prompt Unificação v0.2** (o pack já lê o `consoles.json`; pôr o PS2 no roteiro único do rhpack e publicar).
    **A S7 foi feita em 24/12 (v0.3).** Se um jogo de PS2 parar na abertura, começar pela IPU (P-20).
- **24/12/2026** — **Prompt 4 da v0.3: PS2 e PSP, o que faltou**, um item por commit:
  - Horizon OC (D-117); IPU e vídeos do PS2 (D-118); estado salvo do PS2 (D-119); `.chd` e `.cso` no PS1, PS2 e PSP (D-120); MP3,
    ATRAC3, ATRAC3+ e PMF no PSP (D-121); ps2autotests de 11 para 9 diferenças (D-122).
  - **Testes livres:** 311 programas do pspautotests iguais ao PSP (eram 246), também com o estado salvo a cada 3 quadros; 46 dos 55
    do ps2autotests iguais ao PS2.
  - **Não dá para saber na nuvem:** se os vídeos e o som andam na velocidade certa no Switch. Roteiro: "PS2 e PSP na v0.3".
  - **Próximo passo: Prompt 5 da v0.3** (chips de N64, DS, Dreamcast, Saturn e 3DS, P-19). Depois o Prompt 6 publica e leva o texto
    da LGPL no pack (`pack/rhpack-entrada.md`, item 5).
- **24/12/2026** — **Prompt 5 da v0.3: Nintendo 64, Nintendo DS, Dreamcast e Saturn**, um console inteiro por commit:
  - **Nintendo 64: feito** (D-123, D-124). **Nintendo DS: feito** (D-125 a D-128). **Dreamcast: feito** (D-129 a D-132).
  - **Saturn: feito** (D-133 a D-138). O 3DS continua "(em breve)", para a v0.4.
  - **Próximo passo: Prompt 6 da v0.3**, que junta tudo e publica.
- **24/12/2026** — **Prompt 5B da v0.3: conquistas sem internet guardadas no microSD** (em paralelo ao Prompt 5), D-170 a D-174:
  estudo do rcheevos e do RAWeb (o site aceita o desbloqueio atrasado com `o`, até 14 dias); fila `conquistas/fila.json` gravada na
  hora do desbloqueio, envio em ordem quando a internet volta, troca de conta, "Enviar ao site: Não", jogar sem internet pelo cartão,
  "Enviar agora" e os avisos no app. Testes `conquistas`, `app-conquistas` e `app-nuvem` com o site de mentira.
  - **Próximo passo:** nada do Prompt 5B; o Prompt 6 põe no Relatório do RH Launcher a quantidade da fila (`pack/rhpack-entrada.md`,
    item 6) e o console confere em `rhpack/docs/teste-final.md`, 7v3, "Conquistas sem internet (Prompt 5B)".
- **25/12/2026** — **Prompt 6 da v0.3: publicada.** O RH-Emu 0.3.0 saiu no RH Pack v0.3 (tag `v0.3` no `933633f`,
  [release](https://github.com/Rholow/rhos/releases/tag/v0.3)), com a licença do FFmpeg nos dois zips e a quantidade de
  conquistas na fila no Relatório do RH Launcher (D3-19 a D3-25 do `rhpack/docs/decisoes-v0.3.md`). Roteiro do console:
  `rhpack/docs/teste-final.md`, parte 7. **Próximo passo:** o teste no console e a v0.4 (3DS e o resto em `ESTADO.md`).
- **25/12/2026** — **Prompt 9B: RH-Emu rápido e com som limpo (D-175 a D-190).** Números antes e depois em `desempenho.md`
  (SNES 36,5 → 8,4 ms, GB 25,6 → 5,5, GBC 58,2 → 12,4, GBA 3,6 → 2,4, estimados no Switch a 1785 MHz); CPU a 1785 MHz nos
  2D sem FSR, som com emenda e silêncio suave, PPU do SNES por linha e numa segunda thread, LTO, Pré-converter visível,
  PSP `cube.pbp` girando, log de applet e FPS com ms e clock. A v0.3 é republicada com isso (`rhpack/docs/decisoes-v0.3.md`,
  "Prompt 9B"). **Próximo passo:** o teste no console (`rhpack/docs/teste-final.md`, 7b2) e a escolha do dono entre os caminhos
  da D-189 para N64, Saturn, DS, Dreamcast e PSP; depois a v0.4.
- **25/12/2026** — **Prompt U1: botões e filtros (D-195 a D-204).** Tela "Controles" (trocar os botões do console e os
  atalhos, nas camadas de ajuste, com a proteção do menu e os 3 s de − e +) e oito filtros da tela num passo de sombreador
  (os de TV e o de portátil escritos aqui, também no OpenGL de reserva; FSR 1 abaixo de 4 ms no portátil). Tempos em
  `desempenho.md`; passos do console em `teste-final.md` ("Controles e filtros"). **Próximo passo:** o Prompt U3 republica a
  v0.3; depois o teste no console (`rhpack/docs/teste-final.md`, 7b2 e 7b3) e a v0.4.
- **25/12/2026** — **v0.4, Prompt 1: sem perder nada ao fechar, e medidas no console (D-230 a D-241; D-242 a D-244 sem
  uso).** Fechar pelo HOME salva (appletLockExit), clock com marca e devolvido em todo caminho, foco e sono como a pausa,
  `fsync` e `.tmp` conferido no Switch, applet com limite de memória por console (pico medido no headless), raiz do RSP
  sem laço, testes sem externos pulam com 77, `medidas.txt`, **Teste de velocidade** (estimativas novas: PS1 8,8 ms, PS2
  `ps2.iso` 129,6 ms, GBA 0,5 ms) e a espera da placa no "Mostrar FPS"; job do ASan e UBSan no `rhemu.yml` com quatro
  correções (D-241) e a P-22 aberta. Passos do console em `teste-final.md`, "Fechar pelo HOME, clock, foco e Teste de
  velocidade". **Próximo passo:** o Prompt 2 da v0.4; a P-22 (separar ASan e UBSan, reduzir a cena 1 do DS); com o
  `teste-velocidade.txt` do console, acertar as estimativas do `desempenho.md`.
- **25/12/2026** — **v0.4, Prompt 2: tradutor sem gastar tempo em laço de espera (D-245 a D-258; D-259 sem uso).** Laços de
  espera pulados até o próximo evento no GBA, DS, N64, Dreamcast, Saturn, PS1 e PSP, sem mudar nenhum resultado, com tabela de
  leituras sem efeito por console, `laco_espera=0` e contagem no status; gerador ARM64 mais enxuto e contado por operação da
  IR; testes `espera-*`. Dreamcast 16,1 → 3,5 ms, N64 54,7 → 29,4, DS 13,2 → 11,9, Saturn 52,1 → 50,9 (`desempenho.md`). Passos do
  console em `teste-final.md`, "Laços de espera e tradutor mais enxuto". Bateria inteira e `rhemu.yml` verdes no
  `b86c670` ([run 51863881876](https://github.com/Rholow/rhos/actions/runs/51863881876)). **Próximo passo:** o próximo prompt da
  v0.4; a P-22.
- **26/12/2026** — **Prompt Correção RH-Emu: sem travas, PS2, PSP e correções gerais (D-370 a D-395; D-396 a D-399 sem uso).** Nenhum
  núcleo recusa mais um jogo por escolha nossa (a lista na D-370). GPL 3.0; o erro da placa não fecha mais o app e a marca "jogo aberto"
  volta para o processador; PSP com `EBOOT.BIN` e saves criptografados, AAC e MP4; PS1 pela OpenBIOS; formatos, `.zip`, `.7z`, `.m3u` e
  troca de disco; mappers do NES; chips do SNES; MMU do SH-4 e disco do Dreamcast; exceções do N64; cartuchos e esperas do Saturn;
  voltar no tempo em todos; `rhemu.ini` numa fonte só; P-16, P-17 e P-22 fechadas, P-23 aberta. **Não achado sem o jogo:** o desenho
  exato que faz a placa falhar no Budokai 3 e a causa da tela sem imagem pelo processador. **Próximo passo:** o próximo prompt da v0.4;
  no console, a parte 9c do `rhpack/docs/teste-final.md`, com o log do Budokai 3 para fechar a P-20.
- **26/12/2026** — **Prompt 7: RH-Emu 0.4.0 publicado** no RH Pack v0.4 (tag `v0.4` no `3139ba5`, D-330 a D-332). A v0.4 é a Parte 1:
  Prompts 1, 2 e Correção; os Prompts O e 4 e os 3, 5 e 6 ficam para a 0.5.0 (D4-40 do pack). Medição v0.3 → v0.4 em `desempenho.md`
  (run 51934143976) e as estimativas do Teste de velocidade do PS2 (30,6 ms) e do Saturn (49,8) trocadas (D-331). Roteiro único do
  novo na v0.4 em `teste-final.md` ("Novo na v0.4") e na parte 7.0 do `rhpack/docs/teste-final.md`; a seção dos forwarders saiu.
  **Próximo passo:** o teste no console (parte 7.0 primeiro) e, com o resultado, a v0.5.
- **30/12/2026** — **Prompt S: som sem ruído em todos os consoles (D-535 a D-542; D-543 a D-549 sem uso).** Teste do caminho do som
  inteiro com o código do Switch num audren de mentira; thread só do som, reamostrador e ajuste de taxa novos, `ritmo=som|tela`, SNES com as
  amostras do DSP, jogos europeus a 50, som no `log.txt`, **Teste de som** no menu da lista. De 10 dB com 7 a 11 buracos por segundo para
  94 dB sem buracos. Bateria inteira verde no `ca513e0` ([run 52792328099](https://github.com/Rholow/rhos/actions/runs/52792328099)). P-24 aberta. **Próximo passo:** publicar a v0.4.1 (outro prompt) e ouvir no console: `rhpack/docs/teste-final.md`, parte
  7.0b, e mandar `rhemu-log.txt`, `rhemu-teste-som.txt` e `rhemu-teste-som.wav`.
- **30/12/2026** — **Prompt PS2 Correção: jogos de PS2 com imagem (D-435 a D-440; D-441 a D-454 sem uso).** Partida dos jogos (IOP, FILEIO por
  versão, módulos pelo nome interno, multitap, chip SIO2), miudezas do kernel e do GS, rede de segurança da imagem e o log que diz por
  que a tela está preta. A causa no Budokai 3 é a mais provável, não provada: o log do dono não chegou. **Próximo passo:** publicar (o
  roteiro já chama de v0.4.1), o dono fazer o "Novo na v0.4.1" do `teste-final.md` e mandar os dois logs; com eles, fechar a P-20 ou seguir
  de onde o jogo parou (as linhas `PS2: EE:` e `PS2: RPC:`).
- **30/12/2026** — **Prompt F1: RH-Emu 0.4.1, só as correções (D-515).** Entram o Prompt S e o PS2 Correção; `CMakeLists.txt` em `0.4.1`;
  roteiro curto da v0.4.1 no topo do `teste-final.md` (PS2 primeiro, depois o som). **Publicado** no RH Pack v0.4.1, com a tag no `b82cc3b`;
  a bateria ficou verde no run 52831716414. D-516 a D-524 ficaram sem uso. **Próximo passo:** o dono faz o roteiro curto e manda os dois
  logs do Budokai 3, o `log.txt`, o `teste-som.txt` e o `teste-som.wav`. Com eles, fechar a P-20 e a P-24 ou seguir de onde pararam.
  Depois vem a 0.5.0, com os Prompts 5, 6, PS2 de velocidade, V, O e 4.
- **31/12/2026** — **Prompt 5: vídeo do Saturn, do Dreamcast, do DS e do PSP noutra thread, e a placa sem espera no meio do quadro (D-400 a D-407;
  D-408 a D-414 sem uso).** Estimativas: Saturn 49,8 → 45,7 ms (CPU 4,1, vídeo 45,7), Dreamcast 3,5 → 3,3 ms (CPU 3,3, vídeo 0,2), DS 11,9 → 7,8 ms (CPU 7,8, vídeo 4,6) e PSP celshading 20,5 → 11,4 ms (CPU 9,4, vídeo 11,4) ([run 52944870790](https://github.com/Rholow/rhos/actions/runs/52944870790)). O SH-2 escravo não foi para outra thread (D-402). P-25 aberta. **Próximo
  passo:** o Prompt F2 publica a v0.4.2; no console, `rhpack/docs/teste-final.md`, parte 7.0c, e mandar o `rhemu-log.txt` de cada jogo.
  - **Tempo dos testes no Actions:** o [run 52955375831](https://github.com/Rholow/rhos/actions/runs/52955375831) foi cancelado no ARM64 pelo limite de 150 minutos: a máquina
    estava de 1,5 a 2 vezes mais lenta, o `snes-programas` passou dos 1800 s e a 2ª tentativa não coube. O limite dele foi para 3600 s. O do `app` foi para 6000 s no
    `08e6ebf` (no ARM64 ele já levou 4194 s). Prompt 5 terminado, com a bateria verde no [run 52976532705](https://github.com/Rholow/rhos/actions/runs/52976532705).
- **31/12/2026** — **Prompt 6: N64, Game Boy Color e chips do SNES mais rápidos (D-415 a D-425).** RSP do N64, CPU do SA-1 e SuperFX no
  tradutor universal; RDP do N64 na segunda thread; vídeo do Game Boy por passos juntos. Números em `desempenho.md` e no topo do
  `ESTADO.md`. A versão continua 0.4.1; vai na v0.4.2. **Próximo passo:** publicar a v0.4.2 com os Prompts 5 e 6; o dono faz as partes 7.0c
  e 7.0d do `rhpack/docs/teste-final.md`. Se o N64 ficar lento pela placa ou pelo processador, seguir a lista da D-425. Prompt 6 terminado, com a bateria
  verde no [run 52990607665](https://github.com/Rholow/rhos/actions/runs/52990607665).
- **31/12/2026** — **Prompt PS2: PlayStation 2 mais rápido (D-441 a D-448; D-449 a D-454 sem uso).** Programa novo de medida (`ps2-jogo.iso`), GS pelo processador
  refeito e em duas metades, GS noutra thread, esperas puladas, VIF em vetores, EFU igual à do console. `ps2.iso` de 30,9 para 5,9 ms; `ps2-jogo.iso` de 277,8 para
  43,6 ms pelo processador e 8,3 ms de núcleo pela placa. Números em `desempenho.md` e no topo do `ESTADO.md`. A versão continua 0.4.1; vai na v0.4.2.
  Bateria inteira verde no main, no `d310e68` ([run 53017721801](https://github.com/Rholow/rhos/actions/runs/53017721801)). Prompt terminado.
  **Próximo passo:** publicar a v0.4.2; o dono faz a parte 7.0e do `rhpack/docs/teste-final.md` e manda os dois logs do Budokai 3. Se pela placa ele ainda
  ficar lento, olhar a espera da placa no log; se for o núcleo 0, medir de novo por peça com `tools/partes.py --nucleo ps2`.
- **31/12/2026** — **Prompt V: visual novo, letra lisa e capas (D-455 a D-463; D-464 a D-474 sem uso).** Inter 4.1 pelo stb_truetype, a Tela no tamanho da
  tela, a lista no estilo do menu do PSP (3,4 ms por quadro na TV), tudo dentro da tela (teste `app-telas`) e as capas da Libretro (teste `capas`, hash
  igual no PC e no ARM64). No pack: `capas/` só com o LEIA-ME, a licença da Inter e o RH Updater e o RH Transfer sem apagar as capas (D42-1 a D42-3).
  A versão continua 0.4.1; vai na v0.4.2. **Próximo passo:** publicar a v0.4.2; o dono faz a parte 7.0f do `rhpack/docs/teste-final.md` (a lista no
  portátil e na TV, a barra de baixo inteira, as capas com internet, "Escolher capa"). Se o desenho da lista passar de 4 ms no console, a lista parada
  pode redesenhar só a faixa das ondas (D-457).
- **31/12/2026** — **Prompt Correção PS2 e PSP: jogos abrindo e com imagem (D-560 a D-570; D-571 a D-579 sem uso).** Pelos logs da v0.4.1: a leitura errada da
  placa no PS2 (provada, D-561), a partida do Budokai 3 presa no `scePrintf` (provável, D-566), as esperas do PSP que não acabavam (prováveis, D-563 e
  D-564), log gravado na hora com o relatório do Atmosphère (D-560) e a rede de segurança da imagem no PSP (D-568). A versão continua 0.4.1; vai na v0.4.2.
  Bateria inteira verde no `0cbe8de` ([run 53072139252](https://github.com/Rholow/rhos/actions/runs/53072139252)). Prompt terminado.
  **Próximo passo:** publicar a v0.4.2; o dono faz a parte 7.0h do `rhpack/docs/teste-final.md` e manda os logs. Com eles: se o Budokai 3 continuar
  parado, as linhas "código em volta de" e "registradores" dizem o laço; se o God of War continuar preto, olhar "funções:" nas linhas "PSP N s" e as
  linhas por thread dos 5 s; se fechar, o deslocamento no `rhemu.nro` do resumo do relatório.
- **31/12/2026** — **Prompt N: a nuvem só com o QR Code, sem nuvem.ini (D-580 a D-585; D-586 a D-589 sem uso).** Cliente do Google embutido no
  `rhemu.nro` pelos secrets do repositório (embaralhado), o `nuvem.ini` do cartão vale primeiro, o item Nuvem mostra o QR na hora, "Sair da conta",
  mensagens de "Em produção" e a página Arquivos na nuvem (enviar, baixar, trocar e apagar). A versão continua 0.4.1; vai na v0.4.2. **Próximo passo:**
  o dono grava os dois secrets e publica o app do Google (P-21); depois, publicar a v0.4.2 e o dono faz a parte 7.0g do `rhpack/docs/teste-final.md`.
- **01/01/2027** — **Prompt O: otimizações de velocidade em todos os consoles (D-475 a D-490; D-491 a D-499 sem uso).** Modos Exato, Equilibrado e Rápido,
  página Otimizações, pulo de quadros em todos, velocidade da CPU, atalhos de vídeo, disco rápido e a lista por jogo (`config/otimizacoes-jogos.txt`).
  Medido nos três modos (`desempenho.md`); estudo em `otimizacoes.md`. Nada rodou num Switch nem com jogos comerciais. A versão continua 0.4.1; vai na
  v0.4.2. Bateria inteira verde no `1290ee5` ([run 53111517145](https://github.com/Rholow/rhos/actions/runs/53111517145)). Prompt terminado.
  **Próximo passo:** publicar a v0.4.2; o dono faz a parte 7.0j do `rhpack/docs/teste-final.md` (um jogo pesado em Exato, Equilibrado e Rápido, com o
  Mostrar FPS), manda o log e diz que jogos quebram no Rápido e com qual opção: isso entra nas seções nossas da lista por jogo. Para medir o pulo no
  PS1, N64 e Dreamcast falta um programa de teste com dois buffers.
- **01/01/2027** — **Prompt F2: RH-Emu 0.4.2 publicado no RH Pack v0.4.2 (D-550 a D-553; D-554 a D-559 sem uso).**
  - Entram os Prompts 5, 6, PS2, V, Correção PS2 e PSP, N, O e 4; o `CMakeLists.txt` está em `0.4.2`.
  - Os secrets do Google chegaram: a chave do cache é `-g837e650b96ed`, e o `rhemu.nro` da release traz o cliente embutido, sem `nuvem.ini` no zip.
  - A tabela v0.4.1 → v0.4.2 está no `desempenho.md`.
  - A bateria ficou verde no [run 53132778848](https://github.com/Rholow/rhos/actions/runs/53132778848), e a tag `v0.4.2` está no `cb832db`.
  - O roteiro único da v0.4.2 está no topo do `teste-final.md`.

  **Próximo passo:** o dono faz o roteiro e manda o `teste-velocidade.txt`, o `medidas.txt` e os `log.txt`. Com eles:
  - as razões real/estimativa viram a conta do Switch;
  - a P-20 (Budokai 3), a P-21 (nuvem) e a P-24 (som) fecham ou voltam a ser trabalho.

  Depois vem a v0.5: Nintendo 3DS, jogos só de DSi e o resto de `pendencias.md`.
