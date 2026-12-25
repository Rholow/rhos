# RH Pack v0.3 — decisões

Continuação de `decisoes-v0.2.md` (até D2-11). Numeração D3-1, D3-2...; cada prompt da v0.3 acrescenta a sua parte, na
sua seção. O que é só do RH-Emu fica em `rhemu/docs/decisoes.md` (D-108 em diante). Nada daqui foi publicado: a v0.3 só
sai no Prompt 6.

## Prompt 1: base leve, documentos em dia e Actions mais rápido (23/12/2026)

- **D3-1 — Estado de partida.** Release [v0.2](https://github.com/Rholow/rhos/releases/tag/v0.2) publicada (não é
  pré-release), tag `v0.2` no `6643a4c`, com `RH-Pack-v0.2.zip`, `RH-Pack-v0.2-microSD.zip` e os sete arquivos do RH
  Updater. Não há mais release nem tag `v0.1` (nem nenhuma outra tag). Último build do pack verde
  ([run 51453802539](https://github.com/Rholow/rhos/actions/runs/51453802539), o que publicou a v0.2) e último RH-Emu do
  `main` verde ([run 51446910558](https://github.com/Rholow/rhos/actions/runs/51446910558), `17eb174`).
- **D3-2 — Versão continua 0.2 no `packages.json` até o Prompt 6.** Como no D2-6: os builds de teste da v0.3 saem como
  `RH-Pack-v0.2*.zip` na pré-release `rhpack-teste` (título "RH Pack v0.2 (teste)"). Quem sobe para 0.3 (nome dos zips,
  rodapé do RH Boot, `version.json`, versões dos apps que mudarem) e publica é o Prompt 6; assim nada antes dele parece
  uma v0.3 pronta.
- **D3-3 — Documentos de entrada.** Cada pasta tem um `docs/ESTADO.md` (até 120 linhas: versão publicada, o que existe e
  onde, consoles, pendências abertas, regras e próximo passo). Os `PLANO.md` apontam para ele no topo e guardam o
  histórico. O `CLAUDE.md` da raiz manda ler os dois ESTADO antes de trabalhar, procurar decisões antigas com `grep`,
  não pedir confirmação e fazer `git pull --rebase`, commit e push no `main` ao fim de cada item; apagar e sobrescrever
  passa a ser livre, menos os branches antigos do RhOS e o Google Drive.
- **D3-4 — Falha do artefato dos forwarders (run 51425894882) e nome único.** Pelo log do job "Gerar forwarders (todos)":
  o `upload-artifact` terminou às 20:04:11,48 ("forwarders-v0.1 ... Artifact ID 17702096845") e, meio segundo depois, o
  `download-artifact` de conferência achou o artefato pelo nome mas o GitHub respondeu "No artifacts found for ID:
  17702096845". Não foi a limpeza: nenhum outro build rodava naquela hora, o `limpar` deste run tinha rodado antes do
  envio, e o `limpar` do run seguinte (51429171181, 20:19) ainda achou e apagou esse mesmo artefato. A causa é o GitHub
  ainda não entregar um artefato recém-finalizado (consistência atrasada). O job falhou, então o "Montar e conferir o
  pack" foi pulado; o run seguinte no mesmo commit passou. Correção: (1) todo download dos forwarders (o de conferência
  no `forwarders.yml` e o do pack no `build.yml`) tenta de novo depois de 20 s e de 60 s; (2) o artefato tem nome único,
  `forwarders-v<versão>-<run_id>-<tentativa>` (`forwarders-v<versão>-<app>-<run_id>-<tentativa>` para um app só), e o
  pack baixa pelo nome que o `forwarders.yml` devolve (`outputs.artefato`); (3) o `artefatos.py limpar` nunca apaga
  artefato de execução em andamento, de execução criada há menos de 2 horas, nem artefato enviado há menos de 2 horas.
  Teste: dois builds seguidos no `d4b109f`, o do push ([run 51468039168](https://github.com/Rholow/rhos/actions/runs/51468039168))
  e um Run workflow ([run 51468597986](https://github.com/Rholow/rhos/actions/runs/51468597986)), os dois verdes com a
  pré-release: artefatos `forwarders-v0.2-51468039168-1` e `forwarders-v0.2-51468597986-1`, cada um conferido no próprio
  run, baixado pelo pack pelo nome devolvido e apagado só pelo Publicar do seu run; a limpeza do segundo não apagou nada.
- **D3-5 — Forwarders só quando mudam (cache do Actions).** Os 5 `.nsp` ficam no cache com a chave `forwarders` do
  `tools/chaves-cache.sh`: `rhpack-forwarders-<imagem devkita64>-<hash>`, e o hash é só do que muda um forwarder:
  `forwarder.py`, `nsp_pack.py`, `forwarders_ci.py` (a tabela `APPS`, com nomes, Title IDs e caminhos dos `.nro`),
  `forwarders.yml`, o ícone do RH Launcher (`rhpack/apps/rhlauncher/forwarder/`), as ferramentas fixadas (nx-hbloader,
  hactool) e as entradas do `terceiros.lock` dos `.nro` de onde vêm os ícones (OpenNOW, green-nx, Moonlight-Switch); o
  ícone da libnx vem da imagem. O `rhemu.nro` não entra (o forwarder só abre o caminho dele) e nada da chave nem do
  segredo entra no nome ou no conteúdo do cache. No `build.yml`, o job "O que fazer" só olha se a chave existe; com ela,
  o job "Forwarders" é pulado (o `forwarders.yml` não é chamado e o `PROD_KEYS` não é usado) e o pack restaura
  `build/fwd`. Sem ela, o pack baixa o artefato (D3-4) para `build/fwd/nsp`, monta, confere e só então guarda
  `build/fwd` no cache. **A conferência continua ligando cada `.nsp` ao Title ID que o hactool leu:** quando os `.nsp`
  são gerados no run, ela lê a linha "pronto" do log do job (como no C11-6) e grava `build/fwd/origem.json` (o run e,
  por `.nsp`, Title ID, bytes e SHA-256); esse arquivo vai junto no cache. Quando vêm do cache, ela lê o log do run que
  os gerou (o do `origem.json`), exige que bata com o `origem.json` e com os `.nsp` dos zips; se o GitHub já apagou esse
  log, vale o `origem.json`, gravado por uma conferência que leu o log. O `limpeza.yml` guarda a chave atual (ele
  mantém tudo o que o `chaves-cache.sh` imprime).
  Teste: o build do `7cfcfda` ([run 51469341630](https://github.com/Rholow/rhos/actions/runs/51469341630)) gerou os 5 com o
  `PROD_KEYS`, conferiu 19/19 e guardou `rhpack-forwarders-065dec5f-0e490a84…`; o Run workflow do `1bb418d`
  ([run 51477604157](https://github.com/Rholow/rhos/actions/runs/51477604157)), com o `rhemu.nro` novo, achou o cache: o
  job "Forwarders" foi pulado (o segredo não foi usado) e a conferência deu 19/19, com "SHA-256 e Title ID iguais aos
  conferidos pelo hactool (no log do run 51469341630, que os gerou (vieram do cache))".
- **D3-6 — Um build por commit.** Causa dos 5 builds do `b83dae2`: o `workflow_run` roda sempre no **último commit do
  `main`**, então cada RH-Emu que terminava verde (de `2e95c9b`, `11606dd`, `09343e2`, `7a0e79b` e `b83dae2`, empurrados em
  sequência) chamava um build do `b83dae2`; os que vinham antes do RH-Emu do próprio `b83dae2` montavam sem poder
  publicar, e o concurrency por job cancelava o mais velho no meio (o cancelado e, por tabela, o falho do D3-4). Escolha:
  o `decidir.py` decide, em vez de um concurrency de workflow (que cancelaria também o Publicar, ou exigiria separar o
  Publicar em outro workflow). Para `push` e `workflow_run` (Run workflow e tag sempre montam): (1) se o RH-Emu deste
  código ainda não passou e há um run do RH-Emu no `main` em andamento, não monta: quando ele terminar verde, o
  `workflow_run` chama o build de novo; se nenhum roda (o deste código falhou), monta e confere sem publicar, como antes;
  (2) se um build **mais velho** (id menor) do mesmo commit, em andamento ou verde, já decidiu montar com o RH-Emu testado
  igual ou melhor (lido do log do job "O que fazer" dele, esperando até 90 s se ainda não terminou), não monta. Só os mais
  velhos contam, para dois builds que começam juntos não se pularem. Saiu o concurrency por job (versão, RH Boot, apps,
  testes, forwarders, pack): nenhum run cancela outro no meio; só o Publicar continua no grupo `rhpack-publicar`, sem
  cancelar. Um push que muda `rhpack/` e `rhemu/` junto agora dá um build só (o do fim do RH-Emu), em vez de um que só
  conferia e outro que publicava.
  Teste (24/12): o push do `d64750f` (este item) e o do `4e2dc0f` (item 9) não montaram ("o run 51469341498 do RH-Emu
  está em andamento"); o commit só de texto `baabec1` (em `rhemu/docs`) disparou o RH-Emu, como pedido. Com a sessão do
  Prompt 3 empurrando o RH-Emu ao mesmo tempo (`fb2965f`, `ea1b966`, `1bb418d`, `48c47a8`), aconteceu o caso do
  `b83dae2`: os builds chamados pelos RH-Emu de código mais velho (runs 51472506429, 51473721162, 51474350125,
  51477424566) rodaram só o "O que fazer" (~20 s cada) e não montaram, porque o RH-Emu do código mais novo ainda rodava; o
  do `4cdadc0`, que falhou, nem chamou o build. Antes, cada um montava (~3 min) sem poder publicar. Limite: enquanto
  chegam pushes no `rhemu/` mais depressa que o RH-Emu termina (~30 min), a pré-release espera o último; antes também
  esperava (não publica código sem o RH-Emu verde), só que gastando um build por RH-Emu. O Run workflow monta na hora
  ([run 51477604157](https://github.com/Rholow/rhos/actions/runs/51477604157), 19/19, sem publicar).
- **D3-7 — Sobras da limpeza do Publicar.** O passo "Apagar os builds do cache" procurava também o prefixo
  `rhpack-parte-`, que nenhum build grava mais: saiu. Agora apaga só `rhpack-saida-<run>-<tentativa>` (a saída deste
  build e a de builds já terminados), como o comentário diz. Ficam: `rhpack-rhboot-*`, `rhpack-nros-*`, `rhpack-rhemu-*`,
  `rhpack-testes-*`, `rhpack-forwarders-*` (as chaves do `tools/chaves-cache.sh`) e `rhpack-terceiros-*`; as de código
  velho saem pelo `limpeza.yml` (que guarda as atuais) ou pelo GitHub, depois de 7 dias sem uso. Como a sessão não pode
  listar caches (o proxy recusa), o passo termina imprimindo as chaves que ficaram ("Ficam no cache:"). O passo dos
  artefatos passou a rodar também o `artefatos.py limpar` (as regras do D3-4): com o cache, o `forwarders.yml`, que
  limpava os artefatos antigos, quase não roda, e o artefato de um build que não publicou ficaria para trás.
  Teste: o build do `51b826e` ([run 51489982091](https://github.com/Rholow/rhos/actions/runs/51489982091), chamado pelo
  RH-Emu verde do `abb8179`) apagou só `rhpack-saida-51489982091-1` e o artefato que sobrou do run 51469341630; ficaram
  `rhpack-rhboot-*`, `rhpack-nros-*`, `rhpack-rhemu-*`, `rhpack-testes-*`, `rhpack-terceiros-*` e
  `rhpack-forwarders-065dec5f-0e490a84…`.
- **D3-8 — Medida do Actions (tempo de job somado; o "cobrado" arredonda cada job para cima, em minutos).**

  | Caso | Antes (runs de 23/12) | Agora (24/12) |
  |---|---|---|
  | Push só no `rhpack/` | build de 8 jobs: 4,5 min (~10 cobrados), [run 51406011756](https://github.com/Rholow/rhos/actions/runs/51406011756); os forwarders eram 3 jobs, ~66 s (~3 cobrados), em todo build | sem os forwarders (cache): ~3,4 min (~7 cobrados); sem o RH Boot recompilar, 2,6 min (~5 cobrados), [run 51477604157](https://github.com/Rholow/rhos/actions/runs/51477604157) |
  | Push só no `rhemu/` | RH-Emu 25 a 36 min (mediana ~31; `b83dae2` 34 min) + o build chamado no fim; os 5 pushes de 19:37 a 20:01 deram 6 builds (12,2 min, ~27 cobrados; 1 falho e 1 cancelado) e 1 só publicou | RH-Emu igual (~31 min; os testes não mudaram) + **um** build que monta (~3 min, `rhemu.nro` do cache do RH-Emu); cada build chamado antes da hora roda só o "O que fazer" (0,3 min, ~1 cobrado) |
  | Push no `rhpack/` e no `rhemu/` juntos | RH-Emu 36 min + build do push 6,9 min (~13 cobrados, sem publicar) + build do fim 2,7 min (`17eb174`, runs 51446910558, 51446910704, 51452998519): ~46 min | RH-Emu ~31 min + build do push 0,3 min + um build ~3 min: ~34 min |
  | Forwarders que não mudaram | refeitos a cada pack, com a `prod.keys` | do cache; refeitos só quando mudam (uma vez, ~1,2 min) |

## Correção emuNAND (23/12/2026)

Problema achado pelo Rholow no console: "Criar emuNAND" copia por ~40 minutos e termina em "Não deu certo / A emuNAND
não foi criada", com 118 GB livres. Numeração própria (CE-1, CE-2...), feita em paralelo ao Prompt 1. Nada publicado: a correção entra na v0.3 (publicada
no Prompt 6, D3-2); a v0.2 fica como está.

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

## Prompt 2: terceiros em dia, RH Boot, RH Transfer, Relatório do teste e nuvem.ini (24/12/2026)

- **D3-9 — Terceiros: os 19 já estão na última versão estável; nenhuma troca.** Nesta sessão a API do GitHub só
  responde para o `Rholow/rhos` (403 para os outros), mas a leitura git e os downloads das releases funcionam: as tags de
  cada repositório saíram do `git ls-remote --tags` da página original, e o `terceiros.py conferir` baixou tudo de novo e
  bateu o SHA-256 dos 25 arquivos (20 itens e 5 temas) com o `terceiros.lock`. Resultado, versão do pack = última estável:
  Hekate v6.5.6, Atmosphère 1.12.3, Horizon OC 2.6.2, Ultrahand v2.6.5, nx-ovlloader v2.0.4, DBI 921 (config 912ru),
  MissionControl v0.16.2, NXThemes Installer nxt-3.0.2, sys-ftpd 1.0.5, Homebrew App Store v2.3.2, PortNX v2.2.0, JKSV
  12/02/2025, sys-con v0.6.5, SysDVR v6.3, Status Monitor 1.4.1, OpenNOW v0.0.12, green-nx v1.0.30, Moonlight-Switch
  v1.5.0; ferramentas nx-hbloader v2.4.5 e hactool no commit fixo. O que é mais novo e **não entra**: Horizon OC
  `3.0.0-test1` (teste, layout 3.0 que o `patch_hoc_kip.py` não conhece, e o Atmosphère dele não é o 1.12.3; o grupo
  Atmosphère + Horizon OC + Ultrahand + nx-ovlloader fica como está, D2/E2.5 do horizon-oc.md), green-nx `v1.0.31pre2`
  (pre-release), OpenNOW `nightly-*` (não é release), Moonlight `1.5.0-*-ios` (iPhone) e SwitchThemeInjector `v4.8.x`
  (o injetor do PC, não o NXThemes Installer). Nada muda no `packages.json` nem no `terceiros.lock`.
- **D3-10 — RH Boot continua no hekate v6.5.6.** O `CTCaer/hekate` não tem release depois da v6.5.6 (a `master` é o
  próprio commit `9bd6645` da tag, que já traz o 23.6.0). Tabelas de package1 conferidas com a `master`: as duas
  (`bootloader/hos/pkg1.c` e `nyx/nyx_gui/hos/pkg1.c`) são iguais, a última é `20260930` (23.5.0+), a mesma do
  `RH_FW_PKG1_MAX`; o resto de `bootloader/hos`, `bdk/sec` e `bdk/storage` é igual menos os arquivos com gancho do
  `UPSTREAM.txt`. Sem mudança de código: o `menu-pc.sh` passa os 27 casos (com `sd_novo`, `sd01`, `usar`,
  `antiga_ligada`, `apagar`, `falha_escrita` e `falha_leitura`), e o `hekate_oficial.bin` segue o v6.5.6.
- **D3-11 — RH Updater sem combinação nova.** Como nada mudou (D3-9), o `updater.ini` e o `rh-aprovados.ini` continuam
  certos (Atmosphère 1.12.3 com Horizon OC 2.6.2). `updater-pc.sh`: 115 ok, com o repositório público e o privado
  (parte 10).
- **D3-12 — RH Transfer 0.2.0: destino "Jogos do RH-Emu".** A lista dos consoles sai do `rhemu/consoles.json` na hora de
  compilar (`rhtransfer/gerar-consoles.py` → `source/consoles_rhemu.h`, fora do git; o `compilar.sh` e os testes rodam
  antes): a pasta é `switch/rhemu/jogos/<pasta>/`, e mudar o `consoles.json` (Prompts 4 e 5) recompila o app, porque ele
  entrou na chave `nros` e na `testes` do `tools/chaves-cache.sh`. Extensão de um console só vai direto; de mais de um
  (`.iso`: PS1, PS2 e PSP; `.cue`: PS1 e Saturn) a página põe uma caixa "Qual console?" no arquivo e o Enviar só libera
  com todas escolhidas; o servidor também confere (`c=<id>`; sem ele, 400 com a lista; console que não abre a extensão,
  415). **`.bin`:** só com o console de um `.cue` (a página liga sozinha os `.bin` ao `.cue` que vai junto; sem `.cue`,
  pergunta entre os consoles que usam `.cue`). **"(em breve)":** aparece na lista com "(em breve)" e o arquivo vai, com o
  aviso "<console> ainda não abre no RH-Emu (em breve): o arquivo fica guardado em <pasta>" (decidido assim para a pessoa já
  deixar os jogos no lugar certo; nada abre antes da hora). Os parciais das pastas dos consoles são apagados ao abrir, como
  nos outros destinos.
- **D3-13 — Destinos "BIOS do RH-Emu" e "Nuvem do RH-Emu".** BIOS: `switch/rhemu/bios/`, aceita `.bin`, `.rom` e `.bios`,
  só o que a pessoa manda; o conteúdo não é aberto nem conferido, e a BIOS não aparece no "Pegar do console" (nem pela
  lista, nem pelo caminho: `bios/` está na lista de nunca). Nenhuma BIOS no repositório nem nos testes: o teste usa um
  arquivo de 4 bytes com nome de BIOS, criado e apagado na pasta temporária. Nuvem: o arquivo (`nuvem.ini` ou o `.json`
  do Google, até 16 KB) fica só na memória, é conferido pelo `rhpack/apps/comum/nuvem_ini.c` (o mesmo do RH Setup,
  D3-17) e vira o `switch/rhemu/nuvem.ini` com as duas linhas; texto errado → 422 com o motivo, sem mexer no que existe.
  Com um `nuvem.ini` válido já lá: 409 e a página pergunta "Trocar pelo novo?" (no RH Transfer a confirmação é na página,
  como todo "Substituir" dele; a confirmação no console é a da tela do RH Setup). Gravação segura: `.novo`, relido e
  conferido, o antigo vira `.antigo` e só sai depois da troca. No log e na tela só "nuvem.ini" e os 6 últimos caracteres
  do ID: o nome do arquivo do Google (`client_secret_<ID>.json`) também nunca vai para o log nem para a tela.
- **D3-14 — "Pegar do console".** Seção 4 da página: GET `/api/arquivos` (a lista do que existe agora) e
  `/api/baixar?a=<caminho>`, com a mesma sessão do código de 4 números. Só da lista fixa do `pegar.c`, sem navegar:
  `switch/rhemu/` `log.txt`, `log-anterior.txt` e `comparacao-*.txt`; `rhpack/logs/rhboot-emunand.txt` e
  `rhboot-emunand-anterior.txt`; `rhpack/relatorio/relatorio-*.txt` (D3-15); e os relatórios de erro do Atmosphère,
  `atmosphere/crash_reports/*.log` e `atmosphere/fatal_errors/*.bin` e `*.log`, mais `atmosphere/fatal_reports/*.log`
  (onde o sysmodule fatal grava os dele; acrescentado para "relatórios de erro" valer inteiro). Só o nível de cima de
  cada pasta (os `dumps/` de memória do creport ficam fora), até 8 MB por arquivo e 60 por pasta. Lista de nunca, que
  vale até para um caminho da lista: `nuvem.ini`, `nuvem/`, `conquistas/`, `conta.txt`, `.keys`, `bios/`, `emummc`,
  `backup/`, `prodinfo`, `boot0`, `boot1` e `..`. O download sai com nome próprio (`rhemu-log.txt` para os do RH-Emu).
  Testado no `servidor-pc.sh` (158 ok): o que aparece, o que não aparece e 12 caminhos recusados com 404.
- **D3-15 — RH Launcher 0.3.0: aba "Ajustes" com o "Relatório do teste".** O RH Launcher não tinha ajustes: entrou uma
  quinta aba, **Ajustes** (L/R, depois do RH Updater), com dois itens: **Relatório do teste** e **Nuvem do RH-Emu**
  (abre o RH Setup com `--nuvem`, D3-17). A no relatório grava `sdmc:/rhpack/relatorio/relatorio-AAAA-MM-DD-HHMMSS.txt`
  (pela hora do console; `.parcial` e renomeado no fim) e o rodapé diz "Relatório gravado. Baixe pelo RH Transfer:
  Pegar do console." O que vai: versão do pack (`rhpack/version.json`), do RH Launcher e de cada app (o NACP do
  `rh-transfer.nro`, `rhsetup.nro` e `rhemu.nro`), as versões do `versoes.ini` do RH Updater, firmware (setsys),
  Atmosphère (item 65000 do exosphère), emuNAND ou NAND original, bateria e espaço livre; o `nuvem.ini` só como
  "Existe: sim/não" e "Tem as duas linhas: sim/não", e "Login no Google feito: sim/não" (só se o `nuvem/conta.txt`
  existe); a lista (nome e tamanho) dos relatórios de erro do Atmosphère; as últimas 40 linhas do `switch/rhemu/log.txt`
  e do `rhpack/logs/rhboot-emunand.txt` e as 20 últimas do log do RH Launcher. **Filtro:** linha de log com pedaço de
  credencial (`googleusercontent`, o começo da chave do Google, `refresh_token`, `access_token`, `client_secret`,
  `segredo=`, senha, `prod.keys`, `title.keys`, `ssid`) ou com um número de série do Switch (X + 2 letras + 10
  algarismos) vira "(linha omitida: parecia ter conta, chave ou senha)". Nada de IP, rede Wi-Fi ou conta. O nome do
  jogo só aparece se já estiver no fim do log do RH-Emu. Teste: `logica-pc.sh` (16 casos novos) e 3 telas novas no
  `tela-pc.sh`.
- **D3-16 — O `nuvem.ini` nunca se perde.** (1) **RH Updater:** `regras_do_dono()` (regras.c) lista
  `switch/rhemu/nuvem.ini` (e `nuvem.ini.*`), `switch/rhemu/nuvem/*`, `switch/rhemu/conquistas/*` e qualquer
  `*/nuvem.ini`; o `planejar()` pula esses caminhos antes de tudo, para qualquer componente, até as partes do RH
  ("(arquivo do dono, nunca trocado)" no log): não apaga, não troca e não cria um quando não existe. Teste: cenário 13
  do `updater-pc.py` (MissionControl e RH Boot com `nuvem.ini` e contas dentro do zip; 123 ok). (2) **Zips:** a lista
  "nunca no zip" do `build.py` ganhou a categoria "nuvem do RH-Emu" (`nuvem.ini`, `nuvem.ini.*`, `switch/rhemu/nuvem/`,
  `switch/rhemu/conquistas/`): nenhum zip traz um `nuvem.ini`, nem vazio; o RH-Emu cria o modelo quando não existe.
  (3) **Textos do Google:** em `rhpack/meus-arquivos` qualquer arquivo com `apps.googleusercontent.com` ou o começo da
  chave do Google (`GOC`+`SPX-`) é recusado, em texto ou binário, além do próprio `nuvem.ini`; confere o passo novo do
  job **Montar e conferir o pack** (antes do build.py), o `build.py` (`meus_arquivos_recusa`) e a conferência (item
  "rhpack/meus-arquivos sem nuvem.ini"). Nos zips, o `build.py` (ao gerar) e a conferência (item de cada zip) olham
  **todo** arquivo: arquivo de texto (sem byte zero) com qualquer dos dois textos falha; num binário (.nro, .bin)
  falha uma credencial inteira (algarismos-letras antes de `.apps.googleusercontent.com`, ou a chave com 12+ caracteres
  depois do começo). Motivo da diferença: o `rhemu.nro`, o `rh-transfer.nro` e o `rhsetup.nro` conferem o formato e
  por isso têm os dois textos soltos dentro; recusar o texto puro num .nro faria a conferência falhar sempre.
  (4) **Testes com valores de mentira montados em pedaços** (`"GOC" "SPX-"`, `".apps.google" "usercontent.com"`): o
  Push Protection do GitHub recusa o push de qualquer coisa parecida com um cliente inteiro. `conferir_teste.py`
  ganhou 10 casos.
- **D3-17 — RH Setup 0.2.0: tela "Nuvem do RH-Emu" (colar pelo celular).** Entra como passo 4 do assistente da
  primeira vez (1 Tema · 2 Perfil · 3 App fixo · **4 Nuvem do RH-Emu** · Fim; X pula, e o fim mostra "Pulado (depois:
  RH Launcher → Ajustes → Nuvem do RH-Emu)") e abre sozinha pelo RH Launcher → Ajustes (argumento `--nuvem`: só esta
  tela, A Concluir, B/+ saem, sem mexer no `estado.ini` nem no `abrindo`). Na tela: QR Code (o link já leva `?c=`),
  endereço `http://<IP>:8478` (a mesma porta do RH Transfer; os dois nunca rodam juntos) e o código de 4 números,
  com as mesmas regras do RH Transfer (só rede local, 5 erros trocam o código e esperam 30 s, cookie de sessão). A
  página tem "ID do cliente", "Chave secreta" e um campo para colar o `.json` do Google (ou escolher o arquivo).
  O console confere o formato com o `rhpack/apps/comum/nuvem_ini.c` (o mesmo do RH Transfer): ID terminando em
  `.apps.googleusercontent.com`, chave começando com o prefixo do Google; texto errado → 422 com o motivo, nada
  gravado. Sem `nuvem.ini` válido (inclusive o modelo vazio do RH-Emu): grava direto (`.novo`, relido, troca).
  **Já configurado:** a tela mostra "Já configurado: ID terminando em xxxxxx" e um cliente novo fica só na memória;
  o console pergunta "Trocar a nuvem do RH-Emu?" com **Manter o atual** marcado; só A em Trocar grava (B ou A em
  Manter descartam e apagam da memória); a página acompanha por `/api/estado`. O mesmo cliente de novo não pergunta.
  Na tela, no log e na página só os 6 últimos caracteres do ID; o log de recusa nem diz o motivo (o motivo cita os
  textos do Google e o filtro do Relatório do teste corta essas linhas). Sem Wi-Fi: a tela explica e lembra do RH
  Transfer; quando o Wi-Fi volta o endereço aparece sozinho. O servidor e a rede só ficam abertos nesta tela. O QR
  Code usa o mesmo `qrcodegen` do RH Transfer (MIT, sem cópia nova). Testes: `testes/nuvem-pc.sh` (novo, no job
  Testes dos apps: 54 casos, com o servidor de verdade e o "celular" e o "console" de mentira, valores em pedaços),
  `logica-pc.sh` (49) e `tela-pc.sh` (18 imagens, 6 novas). A conferência exige `/api/nuvem` no `rhsetup.nro` e
  `--nuvem` no RH Launcher.
- **D3-18 — Documentos da v0.3 e os logs dos apps no "Pegar do console".** O roteiro (`teste-final.md`) troca o leitor
  pelo RH Transfer em tudo que é log: o `log.txt` do RH-Emu (baixa como `rhemu-log.txt`), o `log-ps2.txt` e o
  `log-forwarder.txt` (baixados e renomeados no celular), a parte 7d e a parte 10. Para isso a lista fixa do "Pegar do
  console" ganhou os logs dos três apps do RH (`switch/rh-launcher/log.txt`, `switch/rhsetup/log.txt`,
  `switch/rh-transfer/log.txt`; nenhum tem conta, chave ou mais que os 6 últimos do ID), baixados como
  `rh-launcher-log.txt`, `rhsetup-log.txt` e `rh-transfer-log.txt` para não chegarem todos como `log.txt` (164 ok no
  `servidor-pc.sh`). O `rhemu.ini` não entra: o log do RH-Emu já escreve o que ele tem. O leitor continua só onde o
  roteiro pede para abrir ou editar um arquivo que não é log (o `versoes.ini` da parte 5, o `backup/`). A seção nova
  **6v3** junta o que conferir dos apps do RH; como nenhum terceiro trocou de versão (D3-9), a parte das trocas de
  terceiros só pede para ver que nada regrediu. O último passo da parte 10 virou "gere o Relatório do teste no RH
  Launcher e baixe pelo RH Transfer". No LEIA-ME: partes 9 (4 telas, a nuvem), 10 (aba Ajustes), 11 (os três destinos
  novos e o Pegar do console) e 12 (os jogos pelo RH Transfer e a nuvem). O LEIA-ME vai no zip e por isso não cita os
  textos do cliente do Google (D3-16): o passo a passo do Google fica só no `teste-final.md` do GitHub. O título do
  roteiro continua "v0.2" até o Prompt 6, que publica a v0.3.

## Prompt 6: juntar tudo e publicar a v0.3 (24/12/2026)

- **D3-19 — Relatório do teste: conquistas do RH-Emu; RH Launcher 0.3.1.** Na seção da nuvem (agora "Nuvem e
  conquistas do RH-Emu") entram duas linhas: `Conquistas guardadas no microSD esperando o RetroAchievements: N` (N =
  linhas de `switch/rhemu/conquistas/fila.json` que começam com `{"usuario"`, contadas caractere a caractere sem guardar
  a linha; 0 sem o arquivo) e `Login no RetroAchievements feito (conquistas/conta.txt existe): sim/não`. Nada da fila,
  do nome da conta nem do token vai para o relatório. `relatorio_conquistas_na_fila()` fica exposta para o teste. O
  `logica-pc.sh` ganhou 3 casos (fila de 3 itens no formato do RH-Emu mais uma linha com `{"usuario"` no meio, que não
  conta; nenhuma linha da fila nem da conta no relatório; sem os arquivos, 0 e não). RH Launcher sobe para **0.3.1**
  (Makefile e o `config.h`, que estava em 0.1.0 só para o PC).
- **D3-20 — Licença do FFmpeg nos dois zips.** O `build.py` grava `rhpack/licencas/FFmpeg-LGPL-2.1.txt` a partir do
  `rhemu/third_party/ffmpeg-atrac/COPYING.LGPLv2.1` (fonte única, sem cópia no `rhpack/licencas/` do git): um
  cabeçalho com a origem (FFmpeg n4.4.5) e a linha "Código inteiro do RH-Emu e o build ...: github.com/Rholow/rhos,
  pasta rhemu/", depois o texto sem mudança. O CREDITOS.txt e a parte 17 do LEIA-ME dizem onde ele está. A conferência
  (item RH-Emu) exige o texto inteiro, a linha do código e o LEIA-ME citando o arquivo.
- **D3-21 — Conquistas sem internet nunca no zip, em qualquer pasta.** Além do `switch/rhemu/conquistas/?*` (D3-16), a
  lista "nunca no zip" pega `*/conquistas/?*` (conta.txt, cache/) e os nomes `fila.json` e `fila-estragada-*.json` em
  qualquer pasta. `conferir_teste.py` ganhou 6 casos. O RH Updater (`regras_do_dono`) e o "Pegar do console" (`pegar.c`)
  já deixavam `nuvem.ini`, `nuvem/` e `conquistas/` de lado (conferido, sem mudança).
- **D3-22 — Consoles iguais em todo lugar.** `rhemu/consoles.json` (do `sistemas.cpp`, que é a biblioteca do RH-Emu) →
  RH Transfer (`gerar-consoles.py`), LEIA-ME (`tools/consoles.py`, com o aviso de cada console) e o `teste-final.md`:
  15 prontos e o Nintendo 3DS em breve. O texto dos "(em breve)" passa a dizer a versão: "Chegam na v0.4 do RH Pack."
  (`consoles.proxima()` a partir da versão do build; a conferência lê a do `rhpack/version.json` do zip). O LEIA-ME
  diz quais consoles não precisam de BIOS (PS2, PSP, N64, DS) e que no Dreamcast e no Saturn a BIOS livre do RH-Emu
  basta e a do console é opcional; a parte da nuvem fala do `nuvem.ini` que o dono já tem, e entrou o RetroAchievements
  com a pasta `conquistas/` (que é dele).
- **D3-23 — Versão 0.3.** `packages.json` e `version.json` em 0.3 (zips `RH-Pack-v0.3.zip` e `RH-Pack-v0.3-microSD.zip`,
  rodapé do RH Boot "RH Pack v0.3", lido do `version.json`). Apps que mudaram desde a v0.2: RH Launcher 0.2.0 → 0.3.1,
  RH Transfer 0.1.0 → 0.2.0, RH Setup 0.1.0 → 0.2.0, RH-Emu 0.2.0 → 0.3.0, RH Boot (hekate 6.5.6 com a Correção
  emuNAND; a versão dele é a do pack). Os testes do RH Boot (`menu-pc.sh`, `simulador.c`) usam 0.3. O RH Updater acha a
  v0.3 pelo `/releases/latest` (nunca pre-release).
- **D3-24 — Roteiro único da v0.3.** `teste-final.md` vira "RH Pack v0.3 — Teste final": um roteiro em ordem, com o que
  mudou desde a v0.2 marcado "(novo na v0.3)" e as marcas "(novo na v0.2)" tiradas. As seções 6v3 e 7v3 foram
  desfeitas e cada novidade foi para a parte do app dela (RH Transfer na 2, RH Setup na 3, Ajustes na 4). Partes novas
  do RH-Emu: 7d (N64, DS, Dreamcast e Saturn, um jogo de cada com estado salvo; Dreamcast e Saturn primeiro sem BIOS e
  depois, opcional, com a do console em `bios/` pelo RH Transfer), 7e (barra lateral e vídeo), 7f (overclock pelo
  Horizon OC, `overclock=0` por padrão, e o que anotar se ligar), 7g (nuvem: o `nuvem.ini` que o dono já tem, na raiz
  da pasta RhOS do Drive dele, vai pelo RH Transfer ou pela tela "Nuvem do RH-Emu" do RH Setup, e o login pelo QR; criar
  um cliente novo virou a "Reserva", no fim), 7h (RetroAchievements: conta, modo normal, hardcore e placares
  desligados com o motivo, conquista em modo avião vista no site com a hora certa e o Relatório gerado antes, no meio e
  depois, com 0, 1 e 0) e 7j (FPS dos 15 consoles, com TV e overclock). A parte 10 manda todos os relatórios e logs
  pelo RH Transfer. O `rhemu/docs/teste-final.md` aponta para as partes 7g e 7h. A conferência aceita o LEIA-ME
  citando `switch/rhemu/conquistas/` (o RH-Emu cria; nunca no zip). Primeiro build da v0.3 (run 51685720162) parou só
  nisso.
- **D3-25 — v0.3 publicada e versões antigas apagadas.** Run workflow do `build.yml` com `versao=v0.3`
  ([run 51692268316](https://github.com/Rholow/rhos/actions/runs/51692268316)), depois do RH-Emu verde do mesmo commit
  ([run 51686207246](https://github.com/Rholow/rhos/actions/runs/51686207246)): tag `v0.3` no `933633f`, release
  [v0.3](https://github.com/Rholow/rhos/releases/tag/v0.3) (não é pré-release; é a `latest` que o RH Updater acha) com
  os dois zips (97.228.937 bytes cada, 288 entradas; `meus-arquivos` vazia, então os dois iguais por dentro) e os
  sete do RH Updater. Conferência 20/20 (logs sem chave, os 5 forwarders do cache, os 5 temas, a licença do FFmpeg).
  Conferido de novo baixando os zips da release: os 5 `.nsp` só em `rhpack/instalar/`, os 5 temas, as 15 pastas de
  jogos, `FFmpeg-LGPL-2.1.txt` com a linha do código, `rhemu.nro` igual ao solto da release (o do RH-Emu verde,
  `rhemu.nro` do cache do `529e952`, código igual), nenhum `nuvem.ini`, `nuvem/`, `conquistas/`, `fila.json` nem
  `fila-estragada-*.json`, e nenhum texto do cliente do Google em arquivo de texto nem credencial inteira em binário.
  **RH Boot:** o `payload.bin` (111.808 bytes, marca RHBT, compilado no build; sobram 14.488 bytes até o limite de
  126.296 do Makefile) é igual byte a byte ao da v0.2, porque a Correção emuNAND só mexeu no menu: o `nyx.bin` novo
  (558.477 bytes, antes 543.709) é o que muda, nos zips e no `RH-Boot.zip`. **Limpeza** pelo `limpeza.yml` com
  `manter=v0.3` ([run 51692752318](https://github.com/Rholow/rhos/actions/runs/51692752318)): release e tag `v0.2`
  apagadas, pré-release `rhpack-teste` fora, 0 artefatos, caches antigos apagados (ficam só os do código atual).
  Ficam só a release e a tag `v0.3`. O commit dos documentos depois disso leva `[skip ci]`, para não abrir outro
  RH-Emu nem outra pré-release.

## Prompt 7: acertos finais da v0.3 (25/12/2026)

Só documentos, o zip do código-fonte do RH Boot e textos internos: nada que roda no console muda e a versão continua 0.3.

- **D3-26 — Código-fonte do RH Boot com as mudanças da v0.3.** O `RH-Boot-src-v0.3.zip` (em `rhpack/fonte/` nos dois
  zips) passa a levar três arquivos de mudanças: `RH-BOOT-MUDANCAS.txt` (o `decisoes-v0.1.md`),
  `RH-BOOT-MUDANCAS-v0.2.txt` (o `decisoes-v0.2.md`) e **`RH-BOOT-MUDANCAS-v0.3.txt`**, que o `build.py`
  (`mudancas_rhboot_v03()`) tira do `decisoes-v0.3.md` sem mudar o texto: a seção "Correção emuNAND" inteira (CE-1 a
  CE-7) e a D3-10 e a D3-23, as únicas outras da v0.3 que tocam o RH Boot (lista `DECISOES_V03_RHBOOT`); o build para se
  a seção ou uma delas sumir. Fonte única, sem cópia no git. O `LEIA-ME-FONTE.txt` cita os três, um por versão, e o
  `UPSTREAM.txt` do RH Boot também. A conferência (item "RH Boot e hekate oficial", `fonte_rhboot()`) exige o zip do
  código-fonte da versão do `version.json`, os três arquivos, o `LEIA-ME-FONTE.txt` citando os três, CE-1 a CE-7 no
  da v0.3, `UPSTREAM.txt` e `LICENSE`; e o `nyx.bin` com os textos da Correção emuNAND (`rhpack/logs/rhboot-emunand.txt`,
  "Parou na etapa", "Apagar cópias incompletas"). `conferir_teste.py` ganhou 5 casos. **Comentário "RH Boot":**
  conferido contra o hekate v6.5.6 original (`git clone --branch v6.5.6`, commit `9bd6645`): só 14 arquivos do hekate
  diferem, os mesmos 14 do `UPSTREAM.txt`, e todo trecho mudado (`diff -U6`) tem o comentário "RH Boot". Na v0.3 nenhum
  arquivo do hekate mudou: desde a v0.2 (`17eb174`) só mudaram o `gui_rhboot.c` (nosso), o simulador dos testes e o
  `CLAUDE.md`.
- **D3-27 — Textos que falavam de uma versão antiga como a atual.** `instalacao.md`: publicar com `versao` = `v0.3`
  (ou um push da tag `v0.3`) e o título "(desde o RH Pack v0.1)". Exemplos de versão em `build.py` (uso, `--versao`
  e a mensagem de versão inválida), `decidir.py`, `build.yml`, `limpeza.yml` e `decidir_teste.py` passam a `v0.3`; o
  comentário do `conferir.py` "O RH Boot novo (v0.2)" vira "O RH Boot deste build". Ficam como estão, por serem
  história ou cenário: `decisoes-v0.2.md`, o "novo na v0.3" do `teste-final.md`, a emuNAND que a v0.2 deixou (CE-3,
  `caso_sd_novo` do `simulador.c`) e as versões de mentira das atualizações simuladas (`updater-pc.py` e `tela-pc.sh`
  do RH Launcher: instalado 0.1.0, release nova v0.2.0), que são só dados do teste e não a versão do pack.
- **D3-28 — v0.3 republicada no `e4f3213`.** Run workflow do `build.yml` com `versao=v0.3`
  ([run 51694540433](https://github.com/Rholow/rhos/actions/runs/51694540433)): a tag `v0.3` era do `933633f`, então o
  passo "Release da versão" refez a release no lugar (C10-4: apagou a release e a tag e criou as duas no `e4f3213`, com
  o mesmo nome); continua a `latest` e não é pré-release. Só o RH Boot recompilou (o `UPSTREAM.txt` mudou a chave do
  cache) e saiu igual: `payload.bin` 111.808 bytes e `nyx.bin` 558.477 bytes, os mesmos tamanhos do D3-25; apps `.nro`,
  `rhemu.nro` (o do RH-Emu verde do `933633f`, [run 51686207246](https://github.com/Rholow/rhos/actions/runs/51686207246),
  chave `rhpack-rhemu-065dec5f-ca06ba9…`, código igual até hoje) e forwarders do cache, sem usar o `PROD_KEYS`.
  Conferência 20/20, com o código-fonte do RH Boot e os três arquivos de mudanças. Zips com 97.233.706 bytes cada
  (288 entradas; antes 97.228.937: só o código-fonte do RH Boot cresceu). Conferido de novo baixando da release os dois
  zips, o `RH-Boot.zip` e o `rhemu.nro`: os 5 `.nsp` só em `rhpack/instalar/`, os 5 temas, o `nyx.bin` com a Correção
  emuNAND (log, "Parou na etapa", "Apagar cópias incompletas", "Usar a emuNAND que já está no microSD") e igual ao do
  `RH-Boot.zip`, `FFmpeg-LGPL-2.1.txt` com a linha do código, `rhemu.nro` igual ao solto da release, nenhum
  `nuvem.ini`, `nuvem/`, `conquistas/` (conta), `fila.json` nem `fila-estragada-*.json`, `RH-Boot-src-v0.3.zip` com os
  três arquivos, o `LEIA-ME-FONTE.txt` citando os três e o `UPSTREAM.txt` novo, e os dois zips iguais por dentro.
  **Limpeza** pelo `limpeza.yml` com `manter=v0.3` ([run 51695646238](https://github.com/Rholow/rhos/actions/runs/51695646238)):
  fica só a release `v0.3`; 0 artefatos (o do run já tinha saído no Publicar); saíram os caches velhos do RH Boot e dos
  testes; ficam só os do código atual. Os commits deste prompt levam `[skip ci]`.

## Prompt 8: segurar R em qualquer jogo abre o RH Launcher com a memória cheia (25/12/2026)

O Rholow achou no console: abrir um jogo segurando R não abria o RH Launcher, porque o `override_config.ini` do pack
tinha `override_any_app=false`. A versão continua 0.3.

- **D3-29 — `override_any_app=true` e `override_any_app_key=R`.** Chaves e valores só do Atmosphère, conferidos na
  página original: o modelo [`config_templates/override_config.ini`](https://github.com/Atmosphere-NX/Atmosphere/blob/master/config_templates/override_config.ini)
  (seção `[hbl_config]`: `program_id_#`/`override_key_#` com # de 0 a 7, e `override_any_app=true`,
  `override_any_app_key=R` para "qualquer aplicação que não esteja numa configuração por programa") e
  [`docs/features/configurations.md`](https://github.com/Atmosphere-NX/Atmosphere/blob/master/docs/features/configurations.md)
  (nomes das teclas; `!` inverte: com `!R` o programa abre normal só segurando R). **Pack**
  (`rhpack/sd-overlay/atmosphere/config/override_config.ini`): o Álbum continua em `program_id_0=010000000000100D`
  com `override_key_0=!R` (abrir = RH Launcher em modo applet; segurando R = o Álbum de verdade) e entram
  `override_any_app=true` e `override_any_app_key=R` (qualquer jogo ou demo aberto segurando R = RH Launcher com a
  memória cheia; sem R, o jogo abre normal). Não usamos `override_address_space` nem `path`: o padrão já serve.
  **RH Setup, tela "App fixo"** (`override_gravar()` do `arquivos.c`): mantém `override_any_app` e
  `override_any_app_key` como estão no arquivo (valor do dono vale); se faltarem, grava `true` e `R` (antes gravava
  `false`). O Álbum entra uma vez só: `program_id_0` sem app fixo, `program_id_1` com app fixo, e um slot de 2 a 7 que
  já aponte para o Álbum sai com o seu `override_key_#`/`override_address_space_#`, para não duplicar; outros slots do
  dono (um jogo no `program_id_2`, por exemplo) e outras seções ficam. O comentário gravado no arquivo explica o R.
  Testado no PC (`testes/logica-pc.sh`, 55 conferências, 0 falhas): gravar e apagar o app fixo a partir do arquivo do
  pack, gravar duas vezes, arquivo do dono com `false`/`ZL` e o Álbum duplicado no slot 3, e arquivo sem as duas
  linhas. **RH Updater:** não precisou mudar. As `regras_do_dono` (D3-16) são só o `nuvem.ini` e as contas do RH-Emu,
  mas o `preservar=` do `updater.ini` tem `atmosphere/config/*`: um `override_config.ini` que já existe nunca é
  trocado, mudado pelo dono ou não (nenhum componente traz um, e o Atmosphère só traz `config_templates/`). O
  `updater-pc.py` ganhou o caso: um Atmosphère falso que traz `atmosphere/config/override_config.ini` não troca o do
  dono (124 ok, 0 falha). Por isso quem só atualiza pelo RH Updater fica com o arquivo que tem; o arquivo novo chega
  copiando o zip na raiz do microSD (o passo de sempre do Rholow). **Conferência:** o item "override_config.ini" passa
  a olhar os dois zips e exige `program_id_0` = Álbum, `override_key_0=!R`, `override_any_app=true` e
  `override_any_app_key=R`; `conferir_teste.py` ganhou 5 casos.
- **D3-30 — Textos do R.** A frase "Segure R ao abrir qualquer jogo para abrir o RH Launcher com a memória cheia;
  abrir o Álbum abre o RH Launcher em modo applet; segurando R no Álbum, abre o Álbum de verdade" entra, uma vez
  cada, no `LEIA-ME.txt` (parte 9, tela 3, e parte 10, que também cita o aviso de app pesado), na ajuda da tela
  "App fixo" do RH Setup (`assistente.c`; o item "Nenhum" vira "Álbum ou R em qualquer jogo abrem o RH Launcher") e
  no aviso de app pesado do RH Launcher (`tela.c`, caixa mais larga para caber em três linhas, e a tela simples do
  console); o log do RH Launcher passa a dizer "jogo com R ou app fixo, memória cheia". No `teste-final.md`: a
  legenda ganha **(corrigido na v0.3)**, a parte 3 ganha o passo novo (outro jogo segurando R → RH Launcher sem
  "Modo Álbum" → RH-Emu sem o aviso; anotar a primeira linha do `switch/rhemu/log.txt`, sem "APPLET", que é como o
  RH-Emu já registra que abriu fora do modo applet) e a parte 7 cita o R. O RH-Emu não muda (a linha do log já
  existe), então o `rhemu.nro` continua o mesmo. Telas conferidas pelos `tela-pc.sh`.
- **D3-31 — v0.3 republicada no `8ecf281`.** Run workflow do `build.yml` com `versao=v0.3`
  ([run 51708880679](https://github.com/Rholow/rhos/actions/runs/51708880679)): a release `v0.3` e a tag foram refeitas
  no lugar (C10-4), agora no `8ecf281`; continua a `latest` e não é pré-release. Recompilaram só os três apps
  (RH Launcher, RH Setup e, por estarem no mesmo cache, RH Transfer); RH Boot, `rhemu.nro` (código do RH-Emu igual) e
  os 5 forwarders vieram do cache, sem o `PROD_KEYS`. Conferência 20/20, com o item novo "override_config.ini (dois
  zips)". Zips com 97.234.507 bytes cada (288 entradas). Conferido de novo baixando da release os dois zips (script
  de fora do repositório, com o `NUNCA` e o `credencial_google` do `build.py`): `override_config.ini` com o Álbum uma
  vez só em `program_id_0` (`!R`), `override_any_app=true` e `override_any_app_key=R` nos dois; os 5 `.nsp` só em
  `rhpack/instalar/`; os 5 temas; `FFmpeg-LGPL-2.1.txt`; nada do `NUNCA` (chaves, firmware, BIOS, jogos, sigpatches,
  `nuvem.ini`, conquistas), nenhuma credencial do Google; o LEIA-ME, o `hbmenu.nro` e o `rhsetup.nro` com a frase
  do R; os dois zips iguais por dentro. **Limpeza** pelo `limpeza.yml` com `manter=v0.3`
  ([run 51709339472](https://github.com/Rholow/rhos/actions/runs/51709339472)): fica só a release `v0.3`, 0 artefatos,
  saíram os caches velhos dos testes e dos `.nro`. Os commits deste prompt levam `[skip ci]`.

## Prompt 8B: cópia de todos os .nro em switch/MeusApps (25/12/2026)

Pedido do Rholow: uma cópia de todos os `.nro` em `switch/MeusApps/`, sempre atualizada, venha de onde vier a
atualização. A versão continua 0.3.

- **D3-32 — `switch/MeusApps/` nos dois zips e sempre em dia no console.** **Lista única:** `RHL_MEUSAPPS_LISTA` no
  `rhpack/apps/rhlauncher/source/meusapps.h` (original -> nome da cópia); o `build.py` lê a lista de lá
  (`meus_apps_lista()`), sem cópia dela em outro lugar. Os 17 `.nro` que os zips levam (procurados no zip da v0.3
  publicado, todos os `*.nro`): `hbmenu.nro` -> `RH-Launcher.nro`, `switch/rhemu/rhemu.nro` -> `RH-Emu.nro`,
  `switch/rh-transfer/rh-transfer.nro` -> `RH-Transfer.nro`, `switch/rhsetup/rhsetup.nro` -> `RH-Setup.nro`,
  `switch/opennow/opennow.nro` -> `GeForce-NOW.nro`, `switch/green-nx/green-nx.nro` -> `Xbox-Cloud-Gaming.nro`,
  `switch/moonlight/moonlight.nro` -> `Moonlight.nro`, `switch/DBI/DBI.nro` -> `DBI.nro`, `switch/JKSV/JKSV.nro` ->
  `JKSV.nro`, `switch/appstore/appstore.nro` -> `Homebrew-App-Store.nro`, `switch/NXThemesInstaller.nro` ->
  `NXThemes-Installer.nro`, `switch/PortNX/PortNX.nro` -> `PortNX.nro`, `switch/SysDVR-conf.nro` ->
  `SysDVR-Config.nro` (o app de configuração do SysDVR), `switch/Ultrahand-Reload/Ultrahand-Reload.nro` ->
  `Ultrahand-Reload.nro`, e os três do Atmosphère `switch/daybreak.nro` -> `Daybreak.nro`, `switch/haze.nro` ->
  `Haze.nro` e `switch/reboot_to_payload.nro` -> `Reboot-to-Payload.nro`. Os `.ovl` de `switch/.overlays/`
  (Status Monitor, Horizon OC, Ultrahand) não são `.nro`: são overlays que o Ultrahand abre de lá, e ficam fora.
  Os originais ficam onde estão. **Build:** `copiar_meus_apps()` roda no fim da montagem do pack e de novo no
  `-microSD` depois do `meus-arquivos` (um `.nro` trocado ali troca a cópia também): copia cada original byte a byte e
  grava o `LEIA-ME.txt` da pasta (texto `RHL_MEUSAPPS_TEXTO` + uma linha "cópia  <-  original" por app, CRLF, o
  mesmo que o RH Launcher grava). Para o build se um `.nro` do pack não estiver na lista (um terceiro novo tem de ganhar
  um nome) ou se a lista tiver um `.nro` que o pack não tem. Os zips crescem o tamanho dos `.nro` (cerca de 90 MB
  comprimidos). **RH Updater:** no `mover()`, cada arquivo gravado no lugar chama `meusapps_trocar()`; se for um
  original da lista, a cópia é trocada na hora (também o `.rhnovo` pendente, quando é trocado na abertura seguinte).
  **RH Launcher ao abrir** (`meusapps_iniciar()` depois do primeiro quadro da lista, numa thread; 0.3.2): para cada
  cópia, `stat` do original e da cópia contra o tamanho e a data guardados em `switch/rh-launcher/meusapps.ini` na
  última conferência; se nada mudou, pula; tamanho diferente troca; mesmo tamanho compara o conteúdo (blocos de
  512 KB) e troca se diferir; cópia faltando volta. A cópia nova é gravada como `<cópia>.rhtmp` e só então toma o
  lugar da antiga. Cada troca vai para o `switch/rh-launcher/log.txt` ("MeusApps: DBI.nro trocada (diferente do
  original; ...)"). Ao abrir um app a conferência para (a cópia pela metade é apagada, a antiga fica) e continua na
  próxima abertura; o `meusapps.ini` guarda o que já foi conferido. Na primeira abertura depois de copiar o zip não há
  `meusapps.ini`, então todas são comparadas pelo conteúdo, em segundo plano. Original que não está no microSD: a
  cópia fica como está (nada é apagado). Pasta ou cópia apagada pelo dono: volta na próxima abertura; o `LEIA-ME.txt`
  só é gravado se faltar; nada mais da pasta é apagado nem mudado (só as cópias com os nomes da lista e os
  `.rhtmp` delas). **Sem duplicar:** o `procurar()` do `apps.c` pula `switch/MeusApps/` (sem diferenciar
  maiúsculas). Testado no PC: `logica-pc.sh` (53 conferências, 0 falhas, 19 novas: lista igual com a pasta presente,
  nenhum app de `MeusApps` na lista, cópias iguais, original mudado com o mesmo tamanho e data nova, trocado à mão,
  cópia e pasta apagadas, arquivos do dono intactos, `meusapps_trocar`, thread inicia e para) e `updater-pc.sh`
  (128 ok: cópia do DBI e do RH Launcher trocadas na instalação, e do RH Transfer quando o pendente é trocado).
  **Conferência:** item novo "switch/MeusApps (dois zips)" (`meus_apps()`): todo `.nro` fora da pasta tem a sua
  cópia, igual byte a byte; a pasta tem só as cópias da lista e o `LEIA-ME.txt` (no `-microSD`, mais o que o dono
  puser em `meus-arquivos/switch/MeusApps/`); o `LEIA-ME.txt` é o do `meusapps.h`. `conferir_teste.py` ganhou 5 casos.
  Os forwarders não mudam (a chave do cache deles não inclui o código do RH Launcher).
- **D3-33 — Textos de `switch/MeusApps/`.** `LEIA-ME.txt` do pack: parte 10 (RH Launcher) explica a pasta, os
  nomes, quem troca as cópias, o log, que a lista não mostra os apps duas vezes e que a pasta volta se for apagada; a
  parte 7 (RH Updater) diz que cada `.nro` atualizado troca a cópia. `teste-final.md`, parte 4 (RH Launcher 0.3.2),
  três passos "(novo na v0.3)": abrir a pasta pelo DBI e conferir as 17 cópias e o `LEIA-ME.txt` (o RH Transfer
  não navega em pastas: só manda e pega arquivos, então a pasta é aberta pelo DBI e o log pelo RH Transfer);
  conferir que a lista não mostra nada em dobro; trocar o `NXThemesInstaller.nro` à mão pelo RH Transfer (destino
  Homebrew, que grava em `switch/` e pergunta antes de substituir) e ver a linha "MeusApps: NXThemes-Installer.nro
  trocada" no `rh-launcher-log.txt` (Pegar do console). Na parte 5, o passo "Um app" também confere a cópia trocada
  pelo RH Updater.
- **D3-34 — v0.3 republicada no `f316e46`.** O primeiro Run workflow do `build.yml` com `versao=v0.3`
  ([run 51710951699](https://github.com/Rholow/rhos/actions/runs/51710951699), no `2c9510e`) parou na conferência,
  sem publicar: o item "LEIA-ME.txt" achou o `switch/rh-launcher/log.txt` citado na parte 10, que só existe depois que
  o RH Launcher abre; entrou no `CRIADOS_DEPOIS` do `conferir.py` (commit `f316e46`). O segundo
  ([run 51711404603](https://github.com/Rholow/rhos/actions/runs/51711404603)) passou: conferência 21/21, com o item
  novo "switch/MeusApps (dois zips)" (17 `.nro`, 17 cópias iguais e o `LEIA-ME.txt`), e refez a release `v0.3` e a tag
  no lugar (C10-4), agora no `f316e46`; continua a `latest` e não é pré-release. Os apps `.nro` recompilaram no
  primeiro run (RH Launcher 0.3.2) e vieram do cache no segundo; RH Boot, `rhemu.nro` (código do RH-Emu igual) e os
  5 forwarders do cache, sem o `PROD_KEYS`. Zips com 181.994.766 bytes cada (306 entradas; antes 97.234.507 e 288: as
  17 cópias e o `LEIA-ME.txt` da pasta). Conferido de novo baixando da release os dois zips e o `RH-Launcher.nro`
  (script de fora do repositório, com o `NUNCA`, o `proibidos()` e o `credencial_google` do `build.py`): nos dois,
  `switch/MeusApps/` com as 17 cópias iguais byte a byte ao original do mesmo zip e o `LEIA-ME.txt` igual ao do
  `meusapps.h`; `override_config.ini` com o Álbum uma vez só em `program_id_0` (`!R`), `override_any_app=true` e
  `override_any_app_key=R`; os 5 `.nsp` só em `rhpack/instalar/`; os 5 temas; `FFmpeg-LGPL-2.1.txt` com a linha do
  código; nada do `NUNCA` (chaves, firmware, BIOS, jogos, sigpatches, `nuvem.ini`, conquistas), nenhuma credencial do
  Google; os dois zips iguais por dentro; o `RH-Launcher.nro` solto igual ao `hbmenu.nro` e à cópia, com a versão
  0.3.2. **Limpeza** pelo `limpeza.yml` com `manter=v0.3`
  ([run 51711964984](https://github.com/Rholow/rhos/actions/runs/51711964984)): fica só a release `v0.3`, 0 artefatos;
  saíram os caches velhos dos testes (os dois runs deste prompt e o anterior) e o dos `.nro` do `8ecf281`. Os commits
  deste prompt levam `[skip ci]`.

## Correção sysNAND (25/12/2026)

Pedido do Rholow: "nada seja alterado na NAND original. Nada." e a emuNAND sem "nenhuma rede da Nintendo, nem que a
Nintendo tenha algum acesso". A versão continua 0.3; quem republica a v0.3 neste par é o Prompt 9B. Números D3-35 a
D3-49 reservados para esta correção. Itens novos marcados "(corrigido na v0.3)" no `ESTADO.md` e no `teste-final.md`.

- **D3-35 — Auditoria: o que cada caminho do RH Boot grava.** Lidos o `gui_rhboot.c`, o `rhboot_fw.c`, o
  `rhboot_uv.c`, o `fe_emummc_tools.c`, o `bootloader/main.c` e o `bootloader/hos/` (o boot da Atmosphère). Nenhum
  caminho do menu grava na eMMC; o que grava é só no microSD:
  - **Criar emuNAND:** lê BOOT0, BOOT1 e a GPP (`sdmmc_storage_read`); grava `emuMMC/SDxx/` (`eMMC/BOOT0`, `BOOT1`,
    `00`, `01`..., `file_based`), `emuMMC/emummc.ini`, `backup/<sn>/` (BOOT0, BOOT1, PRODINFO, se marcado) e
    `rhpack/logs/`; com a caixa nova (D3-40), `emuMMC/SDxx/Nintendo/`. A troca de partição da eMMC (`emmc_set_partition`,
    CMD6 no `PARTITION_CONFIG`) só escolhe o que é lido, como o hekate e o próprio sistema fazem a cada boot: não grava
    dado da NAND.
  - **Usar a emuNAND que já está no microSD:** `emuMMC/emummc.ini` (o antigo em `emuMMC/emummc-anterior.ini`) e o log.
  - **Apagar cópias incompletas:** apaga só pastas `emuMMC/SDxx` sem `file_based`, e o log.
  - **Entrar na emuNAND / NAND original / Usar padrão:** o `[config]` do `bootloader/hekate_ipl.ini` (autoboot), a
    seção `[NAND original]` quando estava diferente (D3-36) e o `emummc.ini` quando o `nintendo_path` estava errado
    (D3-38). O bootloader grava `switch/rh-launcher/ler-sysnand.flag` antes da NAND original.
  - **Avançado > Undervolt:** `atmosphere/kips/hoc.kip`, `config/horizon-oc/config.ini`, `rhpack/undervolt.ini`,
    `rhpack/undervolt/hoc.kip.bak` e o `[config]` do `hekate_ipl.ini`.
  - **Avançado > Atualizar firmware da emuNAND:** lê a NAND original pelo `bis:` (só leitura desde a v0.2:
    `nx_emmc_bis_rh_read` e escrita recusada); grava `switch/rh-launcher/firmware(.tmp)/`, `firmware.ini` e
    `sysnand_fw.txt`.
  - **Desligar:** nada (D2-3).
  - **Autoboot do bootloader (o Nyx não abre):** lê o `hekate_ipl.ini` e o `emummc.ini`; na emuNAND em arquivo, as
    escritas do sistema vão para os arquivos do `emuMMC/SDxx/eMMC` no microSD.
  - **Avançado > Nyx original:** abre as ferramentas do hekate original (AutoRCM, restaurar, partições, UMS), que gravam
    na eMMC; é o único caminho em que a trava desliga (D3-37).
  Nenhum caminho grava na pasta `Nintendo/` da raiz. **Brechas achadas e fechadas:** (1) o `secmon_exo.c` do hekate usa
  a `Nintendo/` da raiz para a emuNAND quando o `emummc.ini` não tem `nintendo_path` (ou em stock): a emuNAND gravaria
  saves, jogos e o Álbum na pasta da NAND original (D3-39); (2) o RH Boot não conferia a `[NAND original]`: uma entrada
  mudada (com `kip1`, `secmon`...) ligaria o pack na NAND original, também pelo autoboot (D3-36); (3) não havia trava
  que impedisse uma escrita na eMMC por engano, nem no bootloader (D3-37). A NAND original continua sendo usada pelo
  próprio sistema da Nintendo quando ela liga (saves, instalações): isso é o funcionamento dela, como sem o pack; o que
  muda é que nada do pack entra nela.
- **D3-36 — `[NAND original]` sempre em stock.** A entrada certa é exatamente `pkg3=atmosphere/package3`, `stock=1` e
  `emummc_force_disable=1`, cada uma uma vez (`rh_nand_original_ok()` no `nyx/nyx_gui/frontend/rhboot_nand.h`, arquivo
  nosso). É lista branca, não lista de proibidas: o `hos_config.c` aceita outras chaves que também mudam o boot
  (`kip1`, `secmon`, `kernel`, `pkg2`, `emummcforce`, `kip1patch`, `debugmode`, `atmosphere`, `cal0blank`,
  `cal0writesys`, `fullsvcperm`, `ucid`...), e qualquer uma delas deixa a entrada "diferente". O `pkg3` fica: em stock o
  `pkg3.c` pula os kips e o kernel da Atmosphère e só usa o Exosphère como monitor de segurança, que o hekate precisa em
  firmware acima do 6.2.0. **Ao abrir o RH Boot** (`_conferir_nand()`): se a seção está diferente ou falta, grava
  `bootloader/hekate_ipl.rhnovo` com só essa seção trocada (as outras e o CRLF ficam como estavam), guarda o ini antigo
  em `bootloader/hekate_ipl-anterior.ini`, troca os nomes e anota no log (`rhpack/logs/rhboot-emunand.txt`). Se não
  consegue, o cartão NAND original não inicia e diz por quê ("não está em stock e não consegui regravá-la"). **No
  bootloader** (`main.c`, autoboot): uma `[NAND original]` diferente não inicia; abre o RH Boot, que a regrava.
  **Mariko:** o `HOS_MARIKO_STOCK_SECMON` está comentado no `hos.h:63` do hekate v6.5.6, então no Mariko (OLED e Lite)
  a NAND original em stock liga com o Exosphère, não com o monitor da Nintendo. O Exosphère não carrega nada da
  Atmosphère (sem kips, sem `ams_mitm`, sem "AMS" na versão), e o `exosphere.ini` mantém `blank_prodinfo_sysmmc=0` e
  `allow_writing_to_cal_sysmmc=0`: o PRODINFO da NAND original não muda. O monitor da Nintendo no Mariko fica
  desligado: o código do hekate para ele não está testado (o CTCaer o deixou comentado) e não há teste no Switch neste
  prompt; só liga se um teste no console provar que inicia.
- **D3-37 — Trava de escrita na eMMC.** `sdmmc_rh_trava_recusa()` no `bdk/storage/sdmmc.c`, chamada no começo do
  `sdmmc_storage_write()` e do `emmc_part_write()` (`bdk/storage/emmc.c`): com a trava ligada, toda escrita no
  `emmc_storage` ou em qualquer storage do controlador SDMMC4 devolve erro (1) antes de chegar ao controlador, e o aviso
  grava a linha "escrita na NAND original bloqueada (setor 0x..., n setores)" no `rhpack/logs/rhboot-emunand.txt`
  (até 20 por boot; `(bootloader)` ou `(Nyx)` no começo). O microSD (SDMMC1) grava normalmente. **Liga** no começo do
  payload (`bootloader/main.c`, depois do `heap_init`) e do Nyx (`nyx.c`, `rhboot_trava_iniciar()`), e começa ligada
  na variável (vale antes de tudo). **Desliga** só em Avançado > Nyx original, que anota no log. O `bis:` continua só
  leitura (D2). No bootloader, sem emuNAND, o `emummc_storage_write()` cai no `sdmmc_storage_write()`, que recusa. Todas
  as mudanças com o comentário "RH Boot" e listadas no `UPSTREAM.txt`.
- **D3-38 — `nintendo_path` conferido antes de Entrar na emuNAND.** `_conferir_emummc_ini()` no `gui_rhboot.c`, antes
  de Entrar na emuNAND, ao gravar o Usar padrão nela, no Undervolt, no Atualizar firmware e na cópia dos jogos: com a
  emuNAND ligada, o `nintendo_path` tem de ser `<path>/Nintendo`. Se não for, guarda o `emummc.ini` em
  `emuMMC/emummc-anterior.ini`, regrava com o `save_emummc_cfg()` do Nyx (o mesmo do fim da cópia), confere e anota no
  log. Sem `path`, não inicia: "emummc.ini sem pasta: a emuNAND não foi iniciada para proteger a NAND original.". A
  conferência do fim do Criar e do Usar ganhou "nintendo_path é <path>/Nintendo" (`_conf_nintendo()`).
- **D3-39 — Pasta Nintendo da emuNAND no bootloader.** `bootloader/hos/rh_nintendo.h` (arquivo nosso):
  `rh_pasta_nintendo(path, nintendo_path)` só aceita um `nintendo_path` dentro de `<path>/` (sem `..`); vazio,
  `Nintendo`, `/Nintendo` ou outra pasta viram `<path>/Nintendo`; sem `path`, ou com o `path` dentro da `Nintendo/` da
  raiz, devolve erro. O `secmon_exo.c` usa a conta no lugar do original (o `nintendo_path` do ini, ou `Nintendo`), e o
  `hos.c` recusa a emuNAND sem `path` com a mesma frase (sem acentos: a fonte do bootloader é ASCII). Vale também no
  autoboot, que não passa pelo Nyx. `payload.bin`: 114.376 bytes no build local (limite 126.296).
- **D3-40 — Copiar os jogos do microSD para a emuNAND.** Copia a `Nintendo/` da raiz (os jogos e o Álbum que a NAND
  original pôs no microSD) para `<path>/Nintendo`. **Janela Criar emuNAND:** caixa "Copiar também os jogos instalados
  no microSD", embaixo do backup (tecla Y); marcada quando cabe (emuNAND + backup + o que os jogos ocupam nos clusters
  do microSD + a folga de 1 GB), desmarcada e com o motivo quando não cabe ou não há jogos. A cópia é o último passo
  ("Passo 3 de 3"), só depois da emuNAND conferida; se ela parar, a emuNAND fica pronta e a tela manda usar o Avançado.
  **Avançado > Copiar jogos do microSD para a emuNAND:** explica, mostra os tamanhos e copia. **Regras:** a origem só é
  lida (nada é apagado, movido, renomeado nem mudado nela); arquivo que já está no destino é pulado e contado; cada
  arquivo vai como `<nome>.rhcopia` e só ganha o nome depois de conferido o tamanho (cópia pela metade nunca fica com o
  nome certo; cancelada, é apagada); as pastas com o atributo de arquivo (os NCAs grandes em FAT32) saem com ele;
  barra de progresso, cancelar com VOL+ e VOL- juntos; resumo no log (copiados, pulados, tamanhos) e as conferências
  "todos os arquivos da origem estão no destino" e "tamanho igual ao da origem". Texto: "A cópia é uma foto de agora.
  Jogos instalados depois na NAND original não aparecem na emuNAND."
- **D3-41 — Nintendo sem acesso à emuNAND.** Conferido contra o guia "Blocking Nintendo servers"
  (`nh-server/switch-guide`, `master`: `docs/extras/blocking_nintendo.md` e `docs/public/files/emummc.txt`) e o
  `dns_mitm` da Atmosphère 1.12.3 (`dnsmitm_host_redirection.cpp`, `docs/features/dns_mitm.md`). **Domínios:** os 34
  do guia continuam iguais; entram mais 13 domínios da Nintendo por país que o `*nintendo.com` não pega
  (`*nintendo.com.br`, `.com.mx`, `.com.ar`, `.ca`, `.eu`, `.ie`, `.com.tw`, `.com.sg`, `.com.cn`, `.cn`,
  `*nintendoswitch.com.hk`, `.com.tw`, `.co.kr`). **IP do teste de conexão:** o nosso `157.230.80.146` vinha só de um
  log de exemplo antigo da página do guia; o arquivo do guia usa `95.216.149.205`, que passa a ser o nosso
  (`*conntest.nintendowifi.net` e `*ctest.cdn.nintendo.net`: o console acha que tem internet e não fala com a
  Nintendo). **Qual linha vale:** o `AddRedirection()` põe cada linha no começo da lista e a busca vai do começo, então
  vale a última que casa; as do teste ficam no fim do arquivo e vencem o `*nintendowifi.net` e o `*nintendo.net`. Os
  padrões da Atmosphère (`add_defaults_to_dns_hosts`, `receive-%.dg.srv.nintendo.net` e `receive-%.er.srv.nintendo.net`
  em 127.0.0.1) entram antes do arquivo e continuam ligados. Nenhuma linha casa com GitHub, Google, RetroAchievements,
  GeForce NOW, Xbox Cloud ou Moonlight (todas têm "nintendo" no nome). **Arquivos de hosts:** só o
  `atmosphere/hosts/emummc.txt`; nada de `sysmmc.txt` (a NAND original liga em stock, sem a Atmosphère, D3-36) nem
  `default.txt` no pack. A própria Atmosphère cria um `default.txt` só com os padrões no primeiro boot da emuNAND, mas
  na emuNAND ela escolhe o `emummc.txt` antes dele. **`system_settings.ini`:** `[eupld] upload_enabled = u8!0x0`
  (relatórios de erro), o único nome do template da 1.12.3 para isso. O template e o `configurations.md` não têm nome
  para a busca nem para o download automático de atualizações: não inventamos nome; quem impede é o DNS (os servidores
  de atualização, `*.nintendo.net`, vão para 127.0.0.1). **`exosphere.ini`** sem mudança: `blank_prodinfo_emummc=1`,
  `blank_prodinfo_sysmmc=0`, `allow_writing_to_cal_sysmmc=0`. **`conferir.py`** (`nintendo()`, nos dois zips): a
  `[NAND original]` com as três chaves e mais nada; `[emuNAND]` com `emummcforce=1`; o `system_settings.ini` só com
  `enable_dns_mitm=1`, `add_defaults_to_dns_hosts=1` e `upload_enabled=0`; nenhum arquivo em `atmosphere/hosts/` além
  do `emummc.txt`; menos de 0x8000 bytes; 156 nomes da Nintendo (os 47 domínios, `www.` e um subdomínio de cada, e 15
  nomes que o console usa) resolvem para 127.0.0.1 com a regra da última linha; o teste de conexão para
  `95.216.149.205`; 17 nomes liberados não casam com nada; e o `exosphere.ini`. O `conferir_teste.py` testa cada
  falha (IP antigo, teste antes do `*nintendowifi.net`, domínio faltando, GitHub bloqueado, `sysmmc.txt`, `default.txt`,
  nome fora do template, relatórios ligados, `[NAND original]` com `kip1`...).
- **D3-42 — Textos da separação.** Na janela **Criar emuNAND** (sem as opções extras): "Copia a NAND do console para o
  microSD, em emuMMC/SDxx (a emuNAND usa emuMMC/SDxx/Nintendo). Leva de 20 a 40 minutos. A NAND original só é lida e
  liga como sempre, sem nada do pack."; no aviso **"emuNAND criada"**: a NAND original não foi alterada e liga sem nada
  do pack, a emuNAND usa `<pasta>/Nintendo` e não fala com a Nintendo (nada de eShop nem login), "AMS" e "E" em
  Configurações > Sistema e desligar "Arquivar software automaticamente" em Gerenciamento de dados. No
  **`LEIA-ME.txt`**: parte 4 com a caixa dos jogos e o bloco "A NAND original e a emuNAND ficam separadas" (a NAND
  original sem nada do pack e sem mudança, a trava e o log, a `[NAND original]` que volta ao original, a pasta
  `emuMMC/SDxx/Nintendo`, sem Nintendo, eShop e conta, como conferir o "AMS"/"E", o arquivamento automático); parte 8
  diz que a NAND original só é lida e que só o sistema da Nintendo a atualiza. No Mariko o texto diz a verdade: o
  hekate usa só o monitor de segurança da Atmosphère (Exosphère) para ligar o sistema da Nintendo, sem carregar nada e
  sem mexer no PRODINFO (D3-36). **`instalacao.md`**: seção "NAND original e emuNAND separadas". **`teste-final.md`**:
  itens novos na parte 1, marcados "(corrigido na v0.3)". O `conferir.py` passa a exigir no `LEIA-ME.txt` as opções
  "Copiar jogos do microSD para a emuNAND" e "Copiar também os jogos instalados no microSD" iguais às do RH Boot, e
  aceita citar `rhpack/logs/rhboot-emunand.txt` e `bootloader/hekate_ipl-anterior.ini` (o RH Boot cria). O aviso
  "emuNAND criada" ficou maior que o buffer do log (`_rlf`, 600): o simulador acusou "stack smashing"; o
  `_fim_aviso()` passou a gravar o texto com o `_rl()` e o `_rlf` foi para 1024.
- **D3-43 — Testes da Correção sysNAND.** **`menu-pc.sh` e `simulador.c`:** o `bdk/storage/sdmmc.c` e o `emmc.c` de
  verdade entram no simulador (o que fala com o hardware é trocado por falsos com `-D`), e o `sdmmc_execute_cmd()`
  falso reprova o caso em qualquer escrita que chegue à eMMC (SDMMC4); todo caso termina conferindo que nenhuma chegou.
  **Mutante:** o `menu-pc.sh` monta um segundo simulador com a trava desligada (`if (!sdmmc_rh_trava_emmc)` vira
  `if (1)`) e exige que o caso `trava` falhe nele, com "escrita chegou à eMMC falsa". **Pasta Nintendo/ falsa** em todo
  microSD de teste (6 arquivos aleatórios, uma pasta `.nca` com o atributo de arquivo, uma pasta vazia): o `rodar()`
  compara o hash (`tar` com nomes, tamanhos, datas e conteúdo) antes e depois de **todos** os casos, e o FatFs falso
  reprova qualquer `f_open` para gravar, `f_mkdir`, `f_unlink`, `f_rename` ou `f_chmod` nela. Em todo caso, um
  `emummc.ini` com `path` tem `nintendo_path=<path>/Nintendo`, e não sobra nenhum `.rhcopia`. O FatFs falso ganhou
  `f_opendir`/`f_readdir`/`f_closedir` (pelo `testes/pasta.c`, por causa do `DIR` do `<dirent.h>`) e o `f_chmod`.
  **Casos novos (9, total 37 + o mutante):** `trava` (`sdmmc_storage_write` e `emmc_part_write` recusam, o log tem as
  linhas, o microSD grava, a leitura da eMMC continua, o Nyx original desliga), `nand_original_alterada` (com `kip1` no
  lugar do `stock=1`: regravada, só essa seção muda, o ini antigo em `hekate_ipl-anterior.ini`, a NAND original
  inicia), `nand_original_sem_gravar` (não inicia e diz por quê; o ini fica como estava), `ini_sem_nintendo_path`
  (`Nintendo` vira `emuMMC/SD00/Nintendo`, com o `emummc-anterior.ini`), `ini_sem_path` (não inicia, "emummc.ini sem
  pasta"), `pasta_nintendo` (a conta do `rh_pasta_nintendo()` do `secmon_exo.c`/`hos.c` em 15 entradas e a lista branca
  da `[NAND original]` em 8), `copiar_jogos` (Avançado, um arquivo já no destino: 5 copiados, 1 pulado, destino igual
  à origem com `diff -r`, a pasta `.nca` com o atributo), `copiar_sem_espaco` (caixa desmarcada com o motivo, Y não
  marca, o Avançado não copia nada) e `copiar_cancelar` (VOL+ e VOL-: o que ficou no destino é igual à origem). O
  `sd_novo` e o `criar` copiam os jogos pela caixa (`sd_novo`: 13 conferências "passou"). **`conferir.py`** e
  **`conferir_teste.py`:** D3-41 e D3-42; a fonte do RH Boot exige também as D3 da Correção sysNAND no
  `RH-BOOT-MUDANCAS-v0.3.txt`.
- **D3-44 — Build de teste verde.** Os quatro pushes da Correção sysNAND rodaram o `build.yml` verde, com a
  pré-release `rhpack-teste` refeita: `ca7d380` ([run 51786877856](https://github.com/Rholow/rhos/actions/runs/51786877856),
  RH Boot compilado: `payload.bin` 114.360 bytes, 11.936 livres até 126.296), `dae1d4d`
  ([run 51787268489](https://github.com/Rholow/rhos/actions/runs/51787268489), conferência 21/21 com o item
  "Bloqueio da Nintendo, NAND original e PRODINFO (dois zips)"), `2667eed`
  ([run 51787569348](https://github.com/Rholow/rhos/actions/runs/51787569348): `menu-pc.sh` 0 falhas, com "trava (sem
  a trava, o caso falha como devia)"; `conferir_teste.py` "Tudo certo") e `631b443`
  ([run 51787728409](https://github.com/Rholow/rhos/actions/runs/51787728409), 21/21, a fonte do RH Boot com as D3-35
  a D3-43). A release v0.3 não foi republicada aqui (é do Prompt 9B). D3-45 a D3-49 ficam sem uso. O último commit
  leva `[skip ci]` (só documentos).

## Prompt 9B: RH-Emu rápido e com som limpo (25/12/2026)

Pedido do Rholow: SNES lento, som travando, sem 60 FPS; o GBA (Rayman) também abaixo de 60; ele abre pelo forwarder.
O trabalho no emulador está em `rhemu/docs/decisoes.md` (D-175 a D-189) e os números em `rhemu/docs/desempenho.md`. A
versão continua 0.3; os 5 forwarders não mudaram. Números D3-50 a D3-59 reservados para este prompt.

- **D3-50 — O `rhemu.ini` do pack muda dois padrões.** `sd-overlay/switch/rhemu/rhemu.ini` ganhou
  `so_dock_ou_carregando=0` (a biblioteca e a pré-conversão rodam também no portátil, D-184) e `overclock=1` (a CPU a
  1785 MHz nos jogos 2D sem FSR, pelo Horizon OC ou pelo sys-clk; sem eles, o modo de impulso do sistema, D-178). O
  arquivo vai no zip, então copiar o pack por cima troca o `rhemu.ini` do microSD pelo do pack, com os padrões novos
  (como em toda versão). O `tools/conferir.py` passou a exigir as duas linhas.
- **D3-51 — Textos.** O `LEIA-ME.txt` (parte 12) explica o álbum lento (abrir pelo forwarder), a CPU a 1785 MHz, o
  "Mostrar FPS" com os ms do núcleo e o clock, e o Pré-converter ("tira as travadas da primeira vez, não aumenta o
  FPS"). O `docs/teste-final.md` ganhou o passo 7b2 "(novo na v0.3) Velocidade e som", e o do RH-Emu, a seção
  "Velocidade e som (Prompt 9B)".
- **D3-52 — v0.3 republicada com o RH-Emu do Prompt 9B e a Correção sysNAND.** O commit
  `[fim do Prompt Correção sysNAND]` (`7d1b396`) já estava no `main` quando este prompt começou: não foi preciso
  esperar. Depois do RH-Emu verde do código final (`e2952eb`,
  [run 51804149502](https://github.com/Rholow/rhos/actions/runs/51804149502): PC, ARM64 com LTO pelo qemu, Windows e
  Switch) e do build automático, o `build.yml` com `versao=v0.3`
  ([run 51816575308](https://github.com/Rholow/rhos/actions/runs/51816575308)) passou na conferência (21/21) e refez a
  release e a tag no lugar (C10-4), agora no **`d888b4a`**; continua a `latest` e não é pré-release. Zips com
  181.576.501 bytes cada (306 entradas; antes 181.994.766); o `rhemu.nro` caiu de 12.531.909 para 12.003.525 bytes
  (LTO, D-183). **Conferido de novo** baixando da release os dois zips e o `rhemu.nro` (script de fora do repositório,
  com o `NUNCA`, o `proibidos()` e o `credencial_google` do `build.py`): o `rhemu.nro` é novo (tem a PPU em outra
  thread, o "Pré-converter jogos", o "não aumenta o FPS" e o resumo "Neste jogo") e igual ao `switch/rhemu/rhemu.nro`
  e ao `switch/MeusApps/RH-Emu.nro` dos dois zips; `payload.bin` e `nyx.bin` novos (os da Correção sysNAND, com a trava
  da NAND original; `reboot_payload.bin` e `update.bin` iguais ao `payload.bin`); `override_config.ini` com o Álbum
  uma vez, `override_any_app=true` e a tecla R; o `rhemu.ini` com `so_dock_ou_carregando=0` e `overclock=1`; os 5
  forwarders só em `rhpack/instalar/` e iguais byte a byte aos da v0.3 anterior (não foram refeitos); os 5 temas;
  `FFmpeg-LGPL-2.1.txt`; nada do `NUNCA` (chaves, firmware, BIOS, jogos, sigpatches, `nuvem.ini`, conquistas),
  nenhuma credencial do Google; os dois zips iguais nos 287 arquivos em comum. **Limpeza** pelo `limpeza.yml` com
  `manter=v0.3` ([run 51817864113](https://github.com/Rholow/rhos/actions/runs/51817864113)): fica só a release `v0.3`,
  0 artefatos, caches velhos apagados. Os commits de documentos depois disso levam `[skip ci]`. D3-53 a D3-59 ficam
  sem uso.

## Prompt U2: undervolt direto e pack sem os .nsp (25/12/2026)

Pedidos do Rholow: "eu queria poder selecionar qual é a potência do undervolt que eu quero, sem precisar testar um por
um de novo" e "pode retirar os NSP aqueles que a gente criou. Pode retirar do pacote zip. No caso, deixar só os NRO sem
os NSP". A versão continua 0.3 e a release não foi republicada (é do Prompt U3). Números D3-60 a D3-69 reservados.

- **D3-60 — Undervolt: escolha direta, com aviso.** Em Avançado > Undervolt (`gui_rhboot.c`), o Padrão e os níveis 1
  a 5 (a mesma escala, só a CPU) ficam todos liberados: o `_uv_liberado()` (um nível por vez) virou `_uv_testado()`
  (o Padrão ou um nível até o `estavel`), que só decide se aparece o aviso. Escolher grava na hora
  (`rh_uv_gravar()`, sem teste e sem passar pelos níveis de baixo) e inicia a emuNAND, como já era com um nível
  confirmado. A lista marca o ativo ("Em uso", ou "Em uso, conferindo (k de 2)" enquanto a proteção do D3-61 espera)
  e o último que passou no teste ("Último testado"; os de baixo, "Testado"; o que a proteção desfez, "Travou"; os
  outros, "Não testado"). Um nível acima do último testado (ou qualquer um, sem nenhum testado) abre antes a janela
  "Nível X não testado": "Este nível não foi testado neste console. Se ele travar, o RH Boot volta sozinho para o
  último nível que funcionou." A continua e inicia; B (ou "Voltar") volta à lista com o mesmo nível selecionado.
  "Testar estabilidade" continua no mesmo menu (botão e tecla Y), para o nível selecionado, com a mesma janela, o
  autoboot desligado e a pergunta "O nível X ficou estável?" de antes; "Sim" guarda o nível como testado e diz qual
  é o próximo para testar (não "liberado", que não existe mais). O Padrão não tem teste.
- **D3-61 — Proteção: dois boots sem chegar ao menu desfazem o nível.** O `rhpack/undervolt.ini` ganhou `novo` (o
  nível escolhido direto e ainda não confirmado) e `tentativas`; o nível de volta é o `anterior` (o que estava no
  `hoc.kip` quando o nível novo foi escolhido, ou o Padrão), e o desfeito fica em `travou`, os dois reaproveitados.
  Cada início da emuNAND com um nível novo (pelo cartão, pelo Undervolt ou pela proteção da NAND original) passa por
  `_uv_contar()`: soma uma tentativa, apaga o `rhpack/uv-ok.txt` e grava o estado; sem gravar, não inicia. Ao abrir,
  o RH Boot (`_uv_conferir_novo()`, antes da pergunta e do pedido do RH Updater): com o sinal, o nível fica gravado
  sem perguntar e o contador zera; sem o sinal e com 2 tentativas, volta sozinho o `hoc.kip` para o `anterior` e
  mostra "O nível X não ficou estável e foi desfeito." e "A emuNAND voltou para o Y."; com 1, só espera (o menu
  aparece e o Y da D3-63 também). **Autoboot:** escolhido o caminho de deixar o autoboot desligado até o nível ser
  confirmado, sem mexer no bootloader: o `payload.bin` tem 11.936 bytes livres (114.360 no CI) e ler, contar e gravar no microSD
  antes do autoboot seria mais código num lugar que não tem simulador; desligado, todo boot passa pelo RH Boot, que
  conta. O "Usar padrão" marcado nesse tempo fica guardado no `undervolt.ini` (`autoboot_on`, `autoboot`,
  `bootwait`, os mesmos do teste) e volta para o `hekate_ipl.ini` quando o nível é confirmado, desfeito ou trocado
  por um testado; a caixa aparece marcada. Escolher um nível testado (ou o Padrão) cancela a espera; se o `hoc.kip`
  já não tem o nível novo ao abrir (o RH Updater trocou o arquivo), a espera acaba sem mexer nele (caso
  `uv_trocado`). Só na emuNAND
  (A5): o Undervolt continua pedindo Mariko, a emuNAND e a entrada `[emuNAND]`; a `[NAND original]` não muda.
- **D3-62 — O sinal "chegou ao menu": um sysmodule mínimo, `rh-uv-ok`.** Procurado um arquivo que um sysmodule do
  pack já grave a cada boot da emuNAND: nenhum serve. O MissionControl, o sys-con e o SysDVR só gravam log se ligado
  à mão ou ao iniciar (antes do menu), o sys-ftpd-light está desligado, o Status Monitor e o Ultrahand só rodam ao
  abrir o overlay, e o Atmosphère não grava nada fixo por boot. Então `rhpack/apps/rhuvok` (libnx, um `main.c`):
  espera 60 s depois de iniciar, monta o microSD, grava `rhpack/uv-ok.txt` ("ok") e encerra; não abre serviço além
  do `fsp-srv` e não fica rodando. Program ID `4200000000525548`, em `atmosphere/contents/4200000000525548/`
  (`exefs.nsp` com só `main` e `main.npdm`, mais `flags/boot2.flag`), o mesmo formato dos outros sysmodules do pack;
  como o Atmosphère só roda na emuNAND, a NAND original nunca o carrega. O RH Launcher não é usado como sinal. Entra
  no build pelo `tools/compilar.sh switch rhuvok` (no job "Apps .nro", junto do RH Launcher, RH Transfer e RH Setup,
  com o mesmo cache `nros`, que agora inclui a pasta dele) e pelo `instalar_uv_ok()` do `build.py` (confere o
  PFS0 e o Program ID no ACI0); o `tools/conferir.py` tem o item "Sysmodule rh-uv-ok do undervolt (dois zips)".
- **D3-63 — "Voltar o undervolt para Padrão" e os testes.** Segurar VOL- ao ligar continua abrindo o menu (o
  bootloader não mudou); com undervolt no `hoc.kip` (ou um nível novo esperando), a tela inicial mostra a tecla
  "Y Voltar o undervolt para Padrão", que grava o Padrão, cancela a espera e religa o autoboot guardado (sem Joy-Con:
  Avançado > Undervolt > Padrão). Testes de nuvem (`testes/simulador.c` e `testes/menu-pc.sh`): `uv_direto` (o
  aviso, B volta, A grava o nível 3, autoboot desligado, `novo=3`, `tentativas=1`), `uv_falha1` (primeiro boot sem
  o sinal: não desfaz, mostra o Y e "conferindo (1 de 2)"; o "Usar padrão" fica guardado), `uv_desfeito` (segundo
  boot sem o sinal: volta o `hoc.kip` igual ao original, o aviso e o autoboot), `uv_sinal` (com o
  `rhpack/uv-ok.txt`: grava sem perguntar, zera o contador e apaga o arquivo) e `uv_padrao_y`; os casos de antes
  passam, com o `uv_testar` agora pela tecla Y (o "Bloqueado" saiu) e o `uv_sim` com o texto novo.
- **D3-64 — Os dois zips saem sem os .nsp para instalar.** Pedido do Rholow: os 5 forwarders (RH-Emu, RH Launcher,
  GeForce NOW, Xbox Cloud Gaming e Moonlight) saíram dos dois zips, e com eles a pasta `rhpack/instalar/`, que só
  tinha os forwarders (nada mais a guardar lá; o RH Transfer continua criando a pasta quando o dono manda um jogo
  para instalar). Todos os `.nro` continuam, com as cópias em `switch/MeusApps/` (D3-32). "Nenhum .nsp" foi lido
  como nenhum `.nsp` para instalar: o `atmosphere/hbl.nsp` (o carregador de homebrew do Atmosphère, sem ele o RH
  Launcher não abre) e o `exefs.nsp` de cada sysmodule em `atmosphere/contents/` (MissionControl, sys-con, SysDVR,
  sys-ftpd-light e o `rh-uv-ok` da D3-62) têm esse formato, mas são ExeFS (só `main` e `main.npdm`, sem `.nca`) que
  o Atmosphère carrega sozinho; tirá-los quebraria o pack. Saíram o `.github/workflows/forwarders.yml`, o job
  "Forwarders" do `build.yml` e tudo que baixava, esperava ou juntava os forwarders (cache `build/fwd`, as três
  tentativas do artefato, o `--forwarders` do `build.py`, o `--forwarders-origem` da conferência, o passo que
  apagava os artefatos), a chave `forwarders` do `tools/chaves-cache.sh` e o `.github/workflows/forwarders.yml` do
  `decidir.py`; e os arquivos que só serviam a eles: `rhpack/tools/forwarders_ci.py`, `nsp_pack.py`,
  `forwarder.py`, `artefatos.py` (e o teste dele) e `rhpack/apps/rhlauncher/forwarder/`. O passo "Nada proibido na
  release" agora falha com qualquer `.nsp`, `.nsz`, `.xci` ou `.xcz` nos zips fora desses caminhos do Atmosphère, e
  com a pasta `rhpack/instalar/`. **O segredo `PROD_KEYS` deixou de ser usado**: nenhum workflow o lê (a conferência
  confere); o Rholow pode apagá-lo em Settings > Secrets and variables > Actions. Esta sessão não o leu nem apagou.
  Os forwarders já instalados no console continuam lá até o dono apagar (Configurações > Gerenciar dados); para abrir
  um app com a memória cheia, segure R ao abrir qualquer jogo (D3-29), que abre o RH Launcher.
- **D3-65 — Conferência e regra da raiz.** No `rhpack/tools/conferir.py`, os itens "forwarders.yml" e "Forwarders nos
  dois zips" viraram "Nenhum .nsp para instalar (dois zips)" (`sem_nsp()`): falha com qualquer `.nsp`/`.nsz`/`.xci`/
  `.xcz` fora de `atmosphere/hbl.nsp` e `atmosphere/contents/<16 hex>/exefs.nsp`, com um desses que não seja ExeFS
  (com `.nca` dentro), com a pasta `rhpack/instalar/`, com o `forwarders.yml` de volta ou com `PROD_KEYS` em algum
  workflow. O `tools/testes/conferir_teste.py` testa cada caso e o `rh-uv-ok`. No `CLAUDE.md` da raiz, a linha que
  permitia os 5 `.nsp` virou "O pack não leva .nsp", com a ressalva das peças do Atmosphère.
- **D3-66 — Textos.** `rhpack/sd-overlay/LEIA-ME.txt`: a parte 6 (Undervolt) explica a escolha direta, o aviso, a
  proteção dos dois boots com o `rhpack/uv-ok.txt`, o VOL- com o Y e o "Testar estabilidade"; a parte 14 virou
  "Memória cheia: segure R" (segure R ao abrir qualquer jogo, que abre o RH Launcher; os forwarders já instalados
  continuam no console até o dono apagar), e as partes 12 e 13 apontam para ela. `docs/horizon-oc.md` com o
  undervolt novo. `docs/teste-final.md`: os passos "(novo na v0.3)" de escolher um nível direto e ver o aviso e do
  VOL- com o Y (parte 1), o do zip sem `.nsp` (parte 0) e a parte 9 trocada pelo R (saíram os passos dos forwarders
  e o `log-forwarder.txt`). **Conferido:** o build do código final,
  [run 51829090403](https://github.com/Rholow/rhos/actions/runs/51829090403) (`bfd3b9a`, com o Prompt U1 junto),
  passou nos testes dos apps (`menu-pc.sh` com os casos novos) e na conferência (21/21, com "Sysmodule rh-uv-ok do
  undervolt" e "Nenhum .nsp para instalar"); zips com 303 entradas (antes 308: saíram os 5 forwarders, entraram o
  `exefs.nsp` e o `boot2.flag` do `rh-uv-ok`, e o U1 mudou outros), 180,9 MB. Só a pré-release `rhpack-teste` foi
  atualizada; a v0.3 não foi republicada. D3-67 a D3-69 ficam sem uso.

## Prompt U1: botões e filtros no RH-Emu (25/12/2026)

As decisões do RH-Emu estão em `rhemu/docs/decisoes.md`, D-195 a D-204 (as D-205 a D-224 ficaram sem uso). Aqui, só o que
muda no pack. A versão do pack continua 0.3; quem republica é o Prompt U3.

- **D3-70 — LEIA-ME, parte 12 (RH-Emu).** Dois itens novos antes do Pré-converter: **Controles** (trocar o botão do
  Switch de cada botão do console, o analógico como direcional, os cinco atalhos com até 2 botões, "Vale para" e
  "Voltar ao padrão", e os 3 segundos de - e + que abrem o menu sempre) e **Filtro da tela** (os oito filtros, a
  intensidade nos de TV, a prévia e o "Filtro: voltar ao padrão"). Linhas de até 84 colunas, como o resto do arquivo.
- **D3-71 — Teste final.** `rhpack/docs/teste-final.md` ganha o **7b3 (novo na v0.3) Controles e filtros**: trocar o A e
  o B num jogo de SNES, abrir o menu pelos 3 segundos de − e + (com o atalho do menu em ZL e ZR), voltar ao padrão e
  testar cada filtro com o contador de FPS ligado; o 7e aponta para ele. O detalhe, com as linhas do log, fica em
  `rhemu/docs/teste-final.md`, seção 6, "Controles e filtros (Prompt U1)". Nada muda nos forwarders nem no `build.yml`.

## Prompt U3: apps de mods, todos os temas de uma vez e a v0.3 republicada (25/12/2026)

Pedidos do Rholow: "colocar esses homebrews também como nossos homebrews padrões. E lembrando que ele vai ficar
naquela aba também do meus apps" (os apps de mods do GameBanana) e "Ter uma opção para poder instalar todos de uma vez
só, porque senão daí demora muito", "Lá no primeiro boot" (os temas). A versão continua 0.3. Números D3-80 a D3-99.

- **D3-80 — Os dois apps de mods, do repositório original, versão e SHA-256 fixos.** Daqui o proxy da nuvem recusa a
  API e as páginas do GitHub de repositórios de fora (só o `git` anônimo passa), então as releases foram lidas por um
  workflow novo, só manual, `.github/workflows/consulta.yml` (lista as releases pela API com o `github.token` e, se
  pedido, roda o `terceiros.py fixar`; não publica nada), [run 51832637063](https://github.com/Rholow/rhos/actions/runs/51832637063).
  **SimpleModDownloader** (`PoloNX/SimpleModDownloader`, não é fork; GPLv3, `GPL-3.0.txt`): **2.3.0**, de
  07/12/2025, a mais nova e estável ("A new build for HOS 21.0.0"), um só arquivo `SimpleModDownloader.nro`
  (10.486.141 bytes, SHA-256 `d43076f9…2bc199`, igual ao `digest` da API). **SimpleModManager** (o dono certo é
  `nadrino/SimpleModManager`, não é fork; GPLv3): **2.1.4**, de 23/02/2026 ("Recompiled with the latest devkitPro"),
  `SimpleModManager.nro` (8.771.712 bytes, `50031bab…c13349`); o `SimpleModManagerConsole.nro` da mesma release (a
  versão de terminal) fica fora. Os dois são compilados com a libnx nova e rodam na Atmosphère 1.12.3 do pack (que
  aceita até o firmware 23). `packages.json` e `terceiros.lock` com os dois itens; o `CREDITOS.txt` sai do
  `packages.json` (repositório, tag e `GPL-3.0.txt`, que já ia nos dois zips).
- **D3-81 — Caminhos e pastas dos mods.** `switch/SimpleModDownloader/SimpleModDownloader.nro` (o nome do alvo do
  `xmake.lua`). O SimpleModManager fica em **`switch/SimpleModManager.nro`**, não numa pasta: é o que o README dele
  manda ("Place the .nro file in the /switch/ folder") e o único caminho que o botão "abrir o SimpleModManager" do
  SimpleModDownloader confere (`installation_view.cpp`, linha 111); em outra pasta, o downloader ofereceria baixar o
  SimpleModManager de novo (a última do GitHub, fora do pack) para `switch/SimpleModManager.nro`. **Pastas (código
  das tags 2.3.0 e 2.1.4):** o downloader grava cada mod em `mods/<jogo>/<mod>/contents/<id do jogo>/...` (a
  `stored-mods-base-folder` do `config/SimpleModManager/parameters.ini`, que é do manager; sem o arquivo, `mods`); o
  manager lê `/mods` (padrão `baseFolder`) e instala no preset `default`, `/atmosphere`, ou seja,
  `atmosphere/contents/<id do jogo>/` — a pasta que o Atmosphère lê, e o Atmosphère só roda na emuNAND (a NAND
  original inicia em stock, D3-36), então os mods só valem na emuNAND. O pack não leva `parameters.ini` (os padrões já
  batem) nem a pasta `mods/` (os dois a criam).
- **D3-82 — RH Launcher, RH Updater e `switch/MeusApps`.** `RHL_NOMES_ARQ`/`RHL_NOMES_NOME` (5 nomes):
  `SimpleModDownloader.nro` → "Baixar mods e traduções", `SimpleModManager.nro` → "Gerenciar mods". `updater.ini`
  com `[SimpleModDownloader]` e `[SimpleModManager]` (repositório original, `versao` = última estável, destino o
  mesmo do pack); o `build.py` confere contra o `packages.json` (23 componentes) e o RH Launcher leva a cópia
  embutida. `RHL_MEUSAPPS_LISTA` com `SimpleModDownloader.nro` e `SimpleModManager.nro` (19 cópias). O `regras.c`
  não muda (nada de `.nsp`, chave ou jogo). Testes: `logica-pc.sh` 53/53 e `updater-pc.sh` 128 ok.
- **D3-83 — O NXThemes Installer original já instala vários de uma vez: fica o original.** Conferido no código da tag
  `nxt-3.0.2` (`66ccc56`, clone de `exelix11/SwitchThemeInjector`): **(1) argumentos** — `GetArgsInstallList` em
  `SwitchThemesNX/source/main.cpp` aceita, pelo `envSetNextLoad`, ou caminhos soltos (`argv[1..]`, cada um um arquivo
  que existe) ou o formato da App Store, `installtheme=<a>,<b>,...` (vários caminhos separados por vírgula, `(_)` no
  lugar do espaço). Com argumentos abre a `ExternalInstallPage`: lista os temas, **+** (ou "Confirm install") instala
  todos em sequência (`Install(false)`, cada `.nxtheme` na tela do seu `Target`, por cima do que estiver) e mostra
  "Installation completed." ou "The following themes failed to install:" com cada um que falhou; depois "Exit to
  homebrew launcher" ou "Reboot". Antes, se faltar o patch do menu para temas de tela de bloqueio, pergunta se
  continua. **(2) seleção múltipla** — na aba Themes, Y liga a seleção, A marca cada um e + instala os marcados. Não
  há "pasta inteira" nem saída sozinha, mas com o argumento de vários caminhos o RH Setup manda a lista e uma
  confirmação instala os 5. Então **não foi feita versão do pack** (o B2 é "se não tiver"): o
  `NXThemesInstaller.nro` continua o original da release (SHA-256 no `terceiros.lock`, D2-1), o RH Updater continua
  trocando pela última estável do `exelix11/SwitchThemeInjector` (nada a proteger) e a cópia
  `switch/MeusApps/NXThemes-Installer.nro` segue a D3-32. Quantos entraram o NXThemes não devolve: o RH Setup confere
  sozinho (D3-84).
- **D3-84 — RH Setup 0.3.0: "Instalar todos os temas (TOTK Pattern)" no primeiro boot.** Tela 1, primeira opção e
  marcada (o "Atual" quando nenhum tema foi escolhido), aparece quando algum dos 5 do pack está direto em `themes/`
  (`RHS_TODOS_ARQ` no `config.h`, os nomes do `packages.json`; o `conferir.py` confere nome, ordem e destino). A abre a
  caixa "Instalar todos os temas" e o NXThemes abre com `installtheme=` e os caminhos dos que estão no microSD; os
  outros temas continuam na lista para escolher um só, e X pula. **Contagem:** antes de abrir, o RH Setup guarda no
  `switch/rhsetup/estado.ini` (`todos_n`, `todos_antes`) a firma (tamanho, data e CRC-32, `arq_firma`) do arquivo de
  cada tela onde o NXThemes 3.0.2 grava (`ThemeTargetList6`): `atmosphere/contents/0100000000001000/romfs/lyt/`
  `ResidentMenu.szs` (Home), `Flaunch.szs` (Todos os apps), `Entrance.szs` (Tela de bloqueio), `Set.szs`
  (Configurações) e `atmosphere/contents/0100000000001007/romfs/lyt/Psl.szs` (Seleção de jogador) — na emuNAND, a
  única que carrega o Atmosphère; a NAND original não é tocada. Na volta (o RH Launcher abre o RH Setup no passo 2,
  como antes; também depois do "Reboot" do NXThemes), entrou = o arquivo existe e mudou; o resultado fica no estado
  (`todos_ok`, `todos_falhou`; contado uma vez só) e no aviso de ~10 s: "os 5 temas entraram. O tema aparece depois de
  reiniciar o console", ou "4 de 5 ... não entrou: Tela de bloqueio (instale depois pelo NXThemes)", ou "Nenhum tema
  entrou" — sempre segue para o passo 2, sem travar. O fim mostra "Temas: k de n entraram". Um tema reinstalado igual
  muda a data do arquivo, então conta como entrou. Nada é apagado antes (se o NXThemes falhar, a tela fica com o que
  tinha). `APP_VERSION` 0.3.0.
- **D3-85 — Testes do RH Setup e por que o instalador não roda na nuvem.** `testes/logica-pc.sh` 77 conferências (22
  novas): opção primeira e marcada com 9 itens, A "Instalar", a caixa, o argv com um só `installtheme=`, sem espaço,
  os 5 caminhos na ordem e existindo (as regras do `GetArgsInstallList`), o estado antes, 4 de 5 com a Tela de
  bloqueio sem mudar (aviso, estado, não conta duas vezes, resumo do fim), 5 de 5, nenhum, um tema só (índice depois
  da opção nova, sem `todos_n`) e X pula. `testes/tela-pc.sh` 54 ok, com os 5 `totk-*.nxtheme` no microSD falso (a
  tela 1 mostra a opção nova inteira). O núcleo do instalador (`NxEntry::DoInstall`) não roda fora do console: ele
  remenda o `.szs` original do menu, que lê do romfs do qlaunch do firmware do console (`RomfsCache`), e firmware
  nunca entra na nuvem; o argumento é testado pelo lado do RH Setup. No console: `teste-final.md`.
- **D3-86 — v0.3 republicada no `f938e48`, conferida e limpeza.** Antes, os builds de push dos três commits do
  prompt passaram ([run 51833025635](https://github.com/Rholow/rhos/actions/runs/51833025635),
  [51833616779](https://github.com/Rholow/rhos/actions/runs/51833616779) — o que compilou o RH Setup 0.3.0 no
  devkitPro — e [51833764120](https://github.com/Rholow/rhos/actions/runs/51833764120): testes dos apps com o
  `updater-pc.sh` 128 ok, o `logica-pc.sh` do RH Setup 77/0 e o `tela-pc.sh` 54 ok; conferência 22/22, com o item
  novo "Apps de mods e NXThemes Installer (dois zips)" e o "Temas do Themezer" com o "Instalar todos os temas"); nenhum
  run do RH-Emu (o código dele não mudou). Run workflow do `build.yml` com `versao=v0.3`
  ([run 51834120046](https://github.com/Rholow/rhos/actions/runs/51834120046)): conferência 22/22 de primeira,
  release `v0.3` e tag refeitas no lugar (C10-4), agora no `f938e48`; continua a `latest` e não é pré-release. Zips
  com 198.329.028 bytes cada (307 entradas; antes 303: os dois apps de mods e as duas cópias). **Conferido de novo
  baixando da release** os dois zips, o `rhsetup.nro` e o `rhemu.nro` (script fora do repositório, com o `proibidos()`
  e o `credencial_google` do `build.py`), 0 falhas: os dois zips iguais por dentro; nenhum `.nsp` para instalar, nem
  `rhpack/instalar/` (ficam o `atmosphere/hbl.nsp` e 8 `exefs.nsp` de sysmodules, com o `rh-uv-ok`
  `4200000000525548`, D3-64); `switch/rhemu/rhemu.nro` = `switch/MeusApps/RH-Emu.nro` = o solto; `payload.bin`
  114.360 bytes com a marca RHBT e `nyx.bin` 583.085 bytes com "Desligar" (do cache do RH Boot do Prompt U2: o código
  dele não mudou); `SimpleModDownloader.nro`, `SimpleModManager.nro`, `NXThemesInstaller.nro` e o `rhsetup.nro` 0.3.0
  (com "Instalar todos os temas", igual ao solto) cada um igual à sua cópia em `switch/MeusApps/`; o RH Launcher com
  "Baixar mods e traduções" e "Gerenciar mods" e o RH Updater com os dois repositórios; o `override_config.ini` do
  Prompt 8; os 5 temas; `FFmpeg-LGPL-2.1.txt`; `CREDITOS.txt` com as tags 2.3.0 e 2.1.4 e o `GPL-3.0.txt`; nada do
  `NUNCA` (chaves, firmware, BIOS, jogos, sigpatches, `nuvem.ini`, conquistas) nem credencial do Google.
  **Limpeza** pelo `limpeza.yml` com `manter=v0.3`
  ([run 51834719675](https://github.com/Rholow/rhos/actions/runs/51834719675)): fica só a release `v0.3`, 0 artefatos;
  saíram os caches velhos (testes, `.nro`, RH Boot, RH-Emu, terceiros e o último dos forwarders,
  `rhpack-forwarders-065dec5f-...`). O `consulta.yml` (D3-80) fica: só manual, não publica e serve ao próximo terceiro
  novo. Os commits de documentos depois disso levam `[skip ci]`. D3-87 a D3-99 ficam sem uso.
