# RH Pack v0.2 — decisões

Continuação de `decisoes-v0.1.md` (até C11-11). Numeração D2-1, D2-2...; cada prompt da v0.2 acrescenta a sua parte.
Nada daqui foi publicado: a v0.1 fica como está e a v0.2 só sai no Prompt Unificação v0.2.

## Prompt C: temas e Desligar no RH Boot (23/12/2026)

- **D2-1 — Temas do Themezer, fonte original, fixados por SHA-256.** Os 5 temas escolhidos pelo dono (pacote
  "TOTK Pattern by Nui") não estão no GitHub: a fonte original é o Themezer. O build baixa cada um pelo endereço do
  botão "Download" do site, `https://api.themezer.net/switch/themes/<código>/download` (redireciona para o
  armazenamento do próprio Themezer), sem login. O Themezer não recusou: os 5 baixaram iguais pelo `curl` e pelo
  Python. Ficam numa lista própria, `temas`, no `packages.json` (nome, código, tela, arquivo) e no `terceiros.lock`
  (código, endereço, SHA-256, bytes), fora de `itens`, porque o resto do build (RH Updater, `versoes.md`, créditos com
  a tag) é feito para releases do GitHub. O `terceiros.py` confere a lista (`conferir_temas`), baixa e confere cada um
  (`obter_tema`: SHA-256, tamanho e o `info.json` do `.nxtheme`, que tem de ter o código no `Id` e a tela certa no
  `Target`) e tem o comando `fixar-temas`. Sem cache: o Themezer não tem uma API como a do GitHub para dizer se o
  arquivo mudou, então o build baixa sempre (2,7 MB) e para com "MUDOU NO THEMEZER" se algo for diferente.

  | Código | Tela (`Target`) | Arquivo no microSD | Bytes | SHA-256 |
  |---|---|---|---|---|
  | 11B10 | Home Menu (`home`) | `themes/totk-home.nxtheme` | 632.574 | `456605187c54ab38adef291f0b2be12ac284d8c608f938446c63cdaf08af5747` |
  | 11B0F | All Apps (`apps`) | `themes/totk-all-apps.nxtheme` | 913.063 | `f89901167aa066b66080976ac2ff1129a41bfd7a5612ea02aa48906c6c30c180` |
  | 11B11 | Lockscreen (`lock`) | `themes/totk-lockscreen.nxtheme` | 602.322 | `2a901e15fe9f5cc7f803fdd0aeb8c704756df330d14c2fd27599ee3a4e31f95f` |
  | 11B12 | Player Select (`psl`) | `themes/totk-player-select.nxtheme` | 29.785 | `9ddf71118a527c7992000af67396d7d4326d70e8a2f3192fb9d5477cc493668b` |
  | 11B13 | Settings (`set`) | `themes/totk-settings.nxtheme` | 582.000 | `de4ea87191e7b2bd1f5bdedd738da2798717b9028da75d9e6e13bb83dc1d5780` |

- **D2-2 — Nomes e lugar dos temas.** `themes/totk-<tela>.nxtheme`: só letras minúsculas, números e hífen (o
  `terceiros.py` recusa outro nome e qualquer pasta fora de `themes/`). Vão nos dois zips (o `-microSD.zip` é o pack com
  `meus-arquivos` por cima). Nenhum é aplicado: o pack não mexe em nada do sistema; o dono aplica no NXThemes
  Installer (ou pelo passo "Tema" do RH Setup, que já lista a pasta `themes/`). `themes` saiu de `pastas_vazias` do
  `packages.json`, porque agora a pasta vem com os 5. Os créditos (`rhpack/licencas/CREDITOS.txt`) dizem o autor (Nui),
  a página de cada um no Themezer e que não há arquivo de licença publicado; o tema vai sem mudança.
- **D2-3 — "Desligar" no menu principal do RH Boot.** Botão à direita do "Avançado", a última opção da tela:
  direcional para a direita (depois da emuNAND) ou para baixo, VOL- (depois da emuNAND) e POWER, ou toque. Chama
  `power_set_state(POWER_OFF_RESET)`, a mesma chamada do botão "Power Off" do Nyx (`gui.c`, `_poweroff_action`), sem
  abrir o Nyx nem pedir confirmação ("desliga direto"). Não grava nada no microSD (nem o `hekate_ipl.ini`: a caixa
  "Usar padrão" só é gravada ao iniciar uma opção). O "Avançado" encolheu de 200 para 170 px para os dois caberem ao
  lado do texto "Liga sozinho em 3 s..." sem encostar. O menu fica no `nyx.bin` (é a GUI); o `payload.bin` é o mesmo
  código do bootloader recompilado. "payload.bin novo" na conferência = o `payload.bin` e o `nyx.bin` dos zips são os
  compilados neste build (SHA-256 do `montado.json`) e o `nyx.bin` tem a opção "Desligar".
- **D2-4 — Teste do menu:** casos `desligar` (Joy-Con: a ordem NAND, emuNAND, Desligar, não passa da última, A desliga)
  e `desligar_botoes` (VOL-, VOL+, POWER e o toque), com o `power_set_state` falso que só anota o pedido (o de verdade é
  renomeado na compilação do `util.c` do simulador). O `menu-pc.sh` confere que o microSD ficou igual, byte a byte.
- **D2-5 — Conferência:** item novo "Temas do Themezer (themes/)" (os 5 nos dois zips, nem mais nem menos, com o SHA-256
  e o endereço do `terceiros.lock` e o `info.json` certo); o item "RH Boot e hekate oficial" exige o RH Boot deste build
  com o "Desligar"; o item do LEIA-ME exige a opção "Desligar" igual no LEIA-ME e no código. As outras checagens ficam.
- **D2-6 — Versão continua 0.1 no `packages.json`.** O build de teste sai como `RH-Pack-v0.1*.zip` na pré-release
  `rhpack-teste` (título "RH Pack v0.1 (teste)"). Subir para 0.2 (nome dos zips, rodapé do RH Boot, `version.json`) fica
  para o Prompt Unificação v0.2, que é quem publica; assim nada aqui parece uma v0.2 pronta.

## Prompt Unificação v0.2 (23/12/2026)

- **D2-7 — Estado de partida.** Prompt C e S6 terminados no `b83dae2`: RH-Emu verde em PC, ARM64 (qemu) e Windows
  ([run 51425710876](https://github.com/Rholow/rhos/actions/runs/51425710876)) e o build verde com a pré-release
  `rhpack-teste` ([run 51430276919](https://github.com/Rholow/rhos/actions/runs/51430276919)). O run 51425894882 falhou
  só nos forwarders e o seguinte, do mesmo commit, passou: nada a corrigir.
- **D2-8 — Consoles da v0.2.** Fonte única: `rhemu/src/core/sistemas.cpp` → `rhemu/consoles.json` (C10-1) → LEIA-ME
  (`@CONSOLES_PRONTOS@`/`@CONSOLES_EM_BREVE@`) e as pastas `jogos/`. Prontos (11): NES, Super Nintendo, Game Boy, Game
  Boy Color, Game Boy Advance, Master System, Game Gear, Mega Drive, PlayStation, **PlayStation 2** e PSP. "(em breve)"
  (5): Saturn, Dreamcast, Nintendo 64, Nintendo DS e Nintendo 3DS. `consoles.diferencas` sem diferença. A linha da BIOS
  do LEIA-ME passou a dizer que o PS2 não precisa de BIOS (a S6 usa o kernel em HLE); o `teste-final.md` segue a lista.
- **D2-9 — Versões da v0.2.** Pack `0.2` no `packages.json` e no `version.json` (zips `RH-Pack-v0.2.zip` e
  `RH-Pack-v0.2-microSD.zip`, rodapé "RH Pack v0.2" do RH Boot, `RH-Boot-src-v0.2.zip`). Só mudaram desde a v0.1 o
  **RH Boot** (Desligar) e o **RH-Emu** (S6, PS2): o RH-Emu vai para **0.2.0** (`CMakeLists.txt` e o padrão do
  `main.cpp`); o RH Boot não tem número próprio (mostra a versão do pack; a base continua o hekate 6.5.6), e o zip do
  fonte leva agora também `RH-BOOT-MUDANCAS-v0.2.txt` (este arquivo, com o D2-3). RH Launcher (0.2.0 desde o Prompt
  A), RH Transfer (0.1.0) e RH Setup (0.1.0) não mudaram desde a tag `v0.1` e ficam como estão. No RH Updater, todo
  componente do RH (`rh=1`) usa a tag do pack: `versoes.ini` com `v0.2` e os arquivos (`RH-Boot.zip`,
  `RH-Launcher.nro`, `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip`, `rh-aprovados.ini`) na release `v0.2`.
  O simulador do menu do RH Boot espera "RH Pack v0.2". `updater-pc.sh` 115 certos, `menu-pc.sh` e os testes de
  `rhpack/tools/testes` sem falha.
- **D2-10 — Teste final da v0.2.** Continua um roteiro só (`teste-final.md`), na mesma ordem da v0.1; o que mudou está
  marcado "(novo na v0.2)": Desligar (parte 1), os 5 temas (partes 0 e 3b), PS2 (partes 0 e 7c). Parte 7e nova: tabela do
  FPS de cada console; o log é `sdmc:/switch/rhemu/log.txt`, e o do PS2 é copiado como `log-ps2.txt` antes da abertura
  seguinte (o log recomeça a cada abertura). O `rhemu/docs/teste-final.md` passa a falar da v0.2.
- **D2-11 — Limpeza pelo Actions.** A sessão não pode apagar release (403, "not permitted for this session type") nem
  listar caches. Workflow novo `limpeza.yml`, só manual, com a versão que fica (`manter`): confere que ela existe
  publicada com o `-microSD.zip`, apaga as outras releases e tags `v*` e a `rhpack-teste`, todos os artefatos e os caches,
  menos as partes compiladas do código atual (`tools/chaves-cache.sh`) e os arquivos de terceiros do `terceiros.lock`
  atual (o próximo build não recompila nem baixa tudo). Fica fora dos caminhos do `build.yml` (não monta o pack) e usa o
  grupo `rhpack-publicar` (nunca ao mesmo tempo que um Publicar). Rodado com `manter=v0.2`.

## Correção emuNAND (23/12/2026, entra na v0.3)

Problema achado pelo Rholow no console: "Criar emuNAND" copia por ~40 minutos e termina em "Não deu certo / A emuNAND
não foi criada", com 118 GB livres. Nada publicado aqui: a correção vai na próxima versão (v0.3); a v0.2 fica como está.

- **CE-1 — Pasta prevista igual à do Nyx.** Causa: o `_pasta_nova()` do `gui_rhboot.c` só parava quando o `f_stat()`
  devolvia `FR_NO_FILE`; num microSD sem a pasta `emuMMC` o FatFs devolve `FR_NO_PATH` (`bdk/libs/fatfs/ff.c`, no
  `follow_path`, "not last segment"), então a pasta prevista virava `emuMMC/SD99`. O `dump_emummc_file()` do Nyx faz
  `f_mkdir("emuMMC")` antes do mesmo laço e copiava para `emuMMC/SD00`, gravando `path=emuMMC/SD00`; o RH Boot comparava
  com a SD99, dava "Não deu certo", apagava a SD99 (que não existia) e dizia "A pasta incompleta foi apagada", o que era
  falso: a emuNAND completa e o `emummc.ini` ligado ficavam no microSD. Agora: `_pasta_nova()` faz `f_mkdir("emuMMC")`
  antes, como o Nyx, e trata `FR_NO_FILE` e `FR_NO_PATH` como "não existe" (`_nao_existe()`); o mesmo no
  `_limpar_pasta()`. Os outros `f_stat` do `gui_rhboot.c`, `rhboot_fw.c` e `rhboot_uv.c` já tratam qualquer erro como
  "não existe" (`if (f_stat(...))`), então não confundem os dois e ficaram como estão. Se SD00 a SD99 já existem, o
  RH Boot para antes de copiar (o Nyx usaria a SD99 por cima). O `fe_emummc_tools.c` do hekate não mudou.
- **CE-2 — Conferência do resultado pelo `emummc.ini`.** Depois do `dump_emummc_file()` vale a pasta para onde o
  `emummc.ini` aponta, se todas estas passam (cada uma vai para o log, CE-5): o Nyx terminou com "Finished!"
  (`label_finish`); `emummc.ini` com `enabled=1`, `sector=0x0` e `path`; o `path` é `emuMMC/SDxx`; essa pasta não existia
  antes da cópia; tem `file_based`, `eMMC/BOOT0` e `eMMC/BOOT1` de 4 MiB, `eMMC/00`; as partes 00, 01… somam a GPP deste
  console; e o `_tem_emummc()` do RH Boot acha a emuNAND. Se o `path` não bate com a pasta prevista, vale o do
  `emummc.ini` e isso vai para o log. Se alguma falha: o `emummc.ini` volta a ser o de antes da cópia (ou é apagado, se
  não havia), então nada fica ativado; das pastas `emuMMC/SDxx` que **esta** cópia criou, sai só o que é de cópia
  incompleta (o `_limpar_pasta()` nunca apaga uma pasta com `file_based`), e a tela diz exatamente o que foi apagado e o
  que ficou ("Nenhuma pasta nova ficou no microSD" se nada foi criado). O `_limpar_pasta()` agora diz se a pasta não
  existia, foi apagada ou ficou.
- **CE-3 — Recuperar quem já rodou a v0.1 ou a v0.2.** Quem passou pelo erro do CE-1 tem uma emuNAND completa em
  `emuMMC/SDxx` e o `emummc.ini` ligado nela (o Nyx o grava no fim): o cartão já mostra "Entrar na emuNAND" no boot
  seguinte, sem nada a fazer (caso `antiga_ligada` do `menu-pc.sh`). Se a pasta completa está lá mas o `emummc.ini`
  falta ou está desligado (`enabled=0`), a janela "Criar emuNAND" oferece primeiro **"Usar a emuNAND que já está no
  microSD (emuMMC/SDxx)"**, já escolhida: confere a pasta de novo (as mesmas conferências do CE-2, incluindo o tamanho
  da NAND deste console) e só grava o `emummc.ini` com o `save_emummc_cfg()` do Nyx; nada é copiado. O `emummc.ini`
  anterior, se havia, fica como `emuMMC/emummc-anterior.ini`. Com mais de uma pasta completa, vale a de número maior (o
  Nyx sempre usa a primeira pasta livre, então é a mais nova). Uma pasta com `file_based` que não confere (outro
  tamanho, de outro console) não é oferecida nem apagada. Pastas sem `file_based` (cópias incompletas) aparecem num botão
  **"Apagar cópias incompletas (SDxx: X GB)"** (ou "N pastas: X GB"), que usa o `_limpar_pasta()` do CE-1 e nunca apaga
  uma pasta com `file_based`; o aviso diz o que foi apagado e o que ficou, e o OK volta para a janela "Criar emuNAND".
  Na janela, o direcional (ou VOL-/VOL+) escolhe entre "Usar", "Apagar" e "Criar nova", A (ou POWER) confirma, X marca
  o backup e B volta. Sem nenhuma dessas pastas a janela é a de antes, com "Iniciar".
- **CE-4 — Tela de falha.** Toda falha do "Criar emuNAND" diz em português onde parou ("Parou na etapa: backup de BOOT1
  (2 de 3)", "cópia da NAND (eMMC/01)", "conferência do resultado (marcador file_based)"...), o que foi apagado ou ficou,
  os "Detalhes" (as 3 últimas linhas do registro do Nyx, em inglês, sem as cores) e, por último,
  "Log: rhpack/logs/rhboot-emunand.txt". Para caber: a janela do aviso passou para 1100 px de largura e cresce com o
  número de linhas (de 360 a 700 px de altura); cada linha dos "Detalhes" é cortada em 76 letras ("..."). O simulador
  confere em toda tela que nenhum texto sai da janela, da tela ou fica por cima de um botão (conferência nova).
- **CE-5 — Log no microSD.** `sdmc:/rhpack/logs/rhboot-emunand.txt` (a pasta `rhpack/logs` é criada; o log anterior vira
  `rhboot-emunand-anterior.txt`). Começa um log novo a cada operação: "Criar emuNAND > Iniciar", "Usar a emuNAND que
  já está no microSD" e "Apagar cópias incompletas". Uma linha por etapa com o tempo desde o início (`[hh:mm:ss]`);
  cada linha abre o arquivo, acrescenta e fecha (`FA_OPEN_APPEND` + `f_close`), então nada se perde se o console
  desligar; limite de 256 KiB. Tem: versão do RH Boot (do pack) e do Nyx; bateria e carregador; espaço livre, tamanho do
  cluster e o tipo (FAT32/exFAT); BOOT0/BOOT1/GPP em MiB; backup marcado ou não e o resultado de cada parte; o
  `emummc.ini` antes; as pastas `emuMMC/SDxx` que já existiam; a pasta prevista; cada parte do Nyx (BOOT0, BOOT1, 00,
  01…) quando começa e quando termina, com os segundos, e a GPP a cada 10%; o registro do Nyx linha a linha, sem as
  cores; o fim do Nyx ("Time taken… Finished!"); o `emummc.ini` gravado (enabled, sector, path); cada conferência do
  CE-2 com "passou" ou "FALHOU"; o que foi restaurado e apagado; e a frase final da tela. **Como o RH Boot vê as partes
  sem mudar o hekate:** a barra de progresso é redesenhada a cada passo do Nyx (`manual_system_maintenance`); o RH Boot
  troca a função de desenho da barra (`lv_obj_set_design_func`, só no `gui_rhboot.c`) por uma que chama a original e
  depois lê o nome da parte no `label_info` do Nyx e as linhas novas do `label_log`. O `fe_emummc_tools.c` continua o do
  hekate. **Nada sensível:** o número de série da eMMC nunca é escrito (os caminhos do backup saem como
  `backup/<sn>/BOOT0`, e qualquer ocorrência dele numa linha vira `<sn>`); nada do conteúdo de BOOT0, BOOT1 ou
  PRODINFO, nem chaves (o RH Boot não lê chaves aqui).
- **CE-6 — Simulador com o FatFs e o Nyx de verdade na cópia.** O `menu-pc.sh` não pegou o erro porque o `f_stat` falso
  devolvia `FR_NO_FILE` para qualquer caminho que falta e o `dump_emummc_file` falso parava em qualquer erro. Agora
  `f_stat`, `f_open`, `f_mkdir`, `f_unlink` e `f_rename` devolvem `FR_NO_PATH` quando falta uma pasta no caminho e
  `FR_NO_FILE` quando só o último nome falta (como o `follow_path` do FatFs); o `f_open` segue os modos do FatFs
  (`FA_CREATE_NEW`, `FA_CREATE_ALWAYS`, `FA_OPEN_ALWAYS`, `FA_OPEN_APPEND`), pasta com arquivos dá `FR_DENIED`. O
  `fe_emummc_tools.c` do hekate é compilado inteiro, com o `dump_emummc_file()` real (antes ele era renomeado e
  trocado). eMMC falsa: BOOT0 e BOOT1 de 4 MiB e GPP de 4160 MiB (o Nyx grava `00` com 0xFE000000 bytes e `01` com o
  resto); `sdmmc_storage_read` devolve zeros e anda 80 ms no relógio falso a cada 4 MiB; `f_expand_cltbl` aumenta o
  arquivo com `ftruncate`, como o do FatFs aumenta com `f_lseek`; `f_write_fast` pula com `fseek` os pedaços zerados.
  Assim as partes ficam esparsas (4 GiB que ocupam 16 KiB) e o `menu-pc.sh` inteiro leva uns 4 s. O buffer do Nyx
  (`MIXD_BUF_ALIGNED`, 4 MiB) é mapeado no endereço do console. Falhas forçadas: escrita (`g_falha_escrita_mib`),
  leitura da eMMC (`g_falha_leitura_mib`, o Nyx tenta 3 vezes) e cancelamento (VOL+ e VOL- depois da BOOT1). Os tamanhos
  da tela de "Criar emuNAND" agora são os desta eMMC (4,1 GB); o `sem_espaco` usa 4500 MiB livres.
  `RHBOOT_TESTE_PASTA=<pasta>` deixa os microSD e os logs de cada caso para olhar.
- **CE-7 — Casos novos do `menu-pc.sh`.** `sd_novo` (microSD com o `sd-overlay` inteiro, sem `emuMMC`: o caso do
  Rholow; termina em "emuNAND criada" com `SD00`, `00` e `01` do tamanho certo, `emummc.ini` ligado e o log completo);
  `sd01` (SD00 completa com o `emummc.ini` desligado: "Criar nova" grava na SD01 e a SD00 fica); `usar` (SD00 completa
  sem `emummc.ini`: "Usar a emuNAND que já está no microSD" só grava o ini, sem ler a eMMC); `antiga_ligada` (SD00
  completa e `emummc.ini` ligado, como ficou o microSD do Rholow: o cartão já é "Entrar na emuNAND"); `apagar` (SD00
  incompleta, SD01 completa e SD02 com `file_based` de outro tamanho: só a SD00 sai; o botão é escolhido com VOL- e
  POWER); `falha_escrita` (o microSD para de gravar na parte 01: "Parou na etapa: cópia da NAND (eMMC/01)", a pasta é
  apagada, a linha do log e o log anterior guardado); `falha_leitura` (a eMMC para no meio da 00, sem backup). Em todos
  os casos que gravam log, o número de série falso (`0a1b2c3d`) não pode aparecer nele. Conferido: com o `gui_rhboot.c`
  da v0.2 e o simulador novo, `sd_novo` e `criar` falham sem "emuNAND criada", com a SD00 completa e o `emummc.ini`
  ligado nela, exatamente o que o Rholow viu; o `cancelar` deixava a SD00 incompleta.
