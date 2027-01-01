# RH Pack v0.4.2 — decisões

Continuação de `decisoes-v0.4.1.md`. Numeração D42-1, D42-2...; cada prompt da v0.4.2 acrescenta a sua parte, na sua seção. O
que é só do RH-Emu fica em `rhemu/docs/decisoes.md`. A versão do pack ficou 0.4.1 até o Prompt F2, que publica a v0.4.2.

## Prompt V: visual novo do RH-Emu, letra lisa e capas dos jogos (31/12/2026)

- **D42-1 — A pasta `switch/rhemu/capas/` vai nos dois zips só com um `LEIA-ME.txt`.** O texto
  (`rhpack/sd-overlay/switch/rhemu/capas/LEIA-ME.txt`) diz como pôr a sua imagem (PNG ou JPG com o nome do arquivo do
  jogo, na pasta do console), que a sua vale mais que a baixada, onde escolher outra (Y no jogo) e como desligar
  (`capas=0`). Nenhuma capa de jogo entra em zip nenhum: a lista "nunca no zip" do `build.py` ganhou a categoria
  "capas de jogos" (`switch/rhemu/capas/*/*` e qualquer `.png`/`.jpg` numa pasta `capas/`), e o `meus-arquivos` recusa
  qualquer arquivo em `switch/rhemu/capas/` que não seja o LEIA-ME. O `conferir.py` ganhou o item "Capas do RH-Emu e a
  licença da fonte (dois zips)": `capas/` só com o LEIA-ME e nenhuma imagem de capa. Testes em
  `tools/testes/conferir_teste.py` (quatro caminhos de capa recusados, o LEIA-ME aceito, o mesmo no meus-arquivos).
- **D42-2 — A licença da letra (Inter 4.1, SIL OFL 1.1) nos dois zips e no CREDITOS.txt.** Como a do FFmpeg, o texto
  tem uma fonte só, `rhemu/third_party/inter/OFL.txt`, e sai como `rhpack/licencas/Inter-OFL-1.1.txt` com um cabeçalho
  (o que é, de onde veio). O CREDITOS.txt cita a Inter (rsms/inter) e o stb (nothings/stb, domínio público ou MIT); o
  `RH-Emu-avisos.txt` ganhou a Inter e pôs o stb na linha dos que não pedem aviso. O `OFL-1.1-InterUI.txt` que já
  existia é o da Inter UI 2.5 dos acentos do RH Boot e continua. O `conferir.py` confere a licença nos dois zips, no
  CREDITOS.txt e nos avisos.
- **D42-3 — O RH Updater e o RH Transfer não apagam `capas/`.** No RH Updater, `switch/rhemu/capas/*` entrou nos
  arquivos do dono (`regras_do_dono`, como o `nuvem.ini` e as contas): nenhum componente apaga, troca nem cria nada
  lá (o teste `updater-pc.py`, passo 13, confere que a capa do dono fica igual e que uma capa de fora não entra; 130
  ok). O RH Transfer nunca mexeu fora das pastas de destino, e agora o `gravar_apagar` recusa qualquer caminho em
  `switch/rhemu/capas/` (no console e no teste do PC).
- D42-4 a D42-9 ficaram sem uso.

## Prompt N: nuvem do RH-Emu só com o QR Code, sem nuvem.ini (31/12/2026)

- **D42-55 — Os dois secrets do cliente do Google só nos passos que compilam o `rhemu.nro`.** `RHEMU_GOOGLE_ID` e
  `RHEMU_GOOGLE_SEGREDO` vão como variáveis de ambiente no passo "RH-Emu" do job Apps (`build.yml`) e no "Compilar" do job
  Switch (`rhemu.yml`), e nos passos que calculam a chave do cache (`tools/chaves-cache.sh`: o "O que fazer" do `build.yml`,
  o "O que já está compilado" do `rhemu.yml` e o "Caches" do `limpeza.yml`). Nenhum outro job os recebe (testes, montagem,
  conferência, publicação). O GitHub mascara os dois em todo log, e o `conferir.py --logs-run` continua procurando
  credenciais do Google nos logs. A chave `rhpack-rhemu-*` ganhou `-g<resumo>` (`-g0` sem os secrets), para que pôr ou trocar
  os secrets compile de novo (D-580). O comentário do topo do `build.yml` deixou de dizer "nenhum segredo é usado".
- **D42-56 — A regra "cliente do Google nunca no zip" continua igual.** O `rhemu.nro` leva o cliente embaralhado (D-580), que
  não bate com a `GOOGLE_CREDENCIAL` do `build.py` (conferido com um cliente de formato real). Nenhuma exceção foi aberta: se
  um dia o embaralhamento falhar, a conferência para o build, que é o certo. O `nuvem.ini` continua fora de qualquer zip e
  do `meus-arquivos`.
- **D42-57 — O `nuvem.ini` virou opcional nos textos.** LEIA-ME, parte 12 ("é só escanear o QR Code", a página Arquivos na
  nuvem, a regra do Google sobre os arquivos de fora, "Sair da conta") e parte 9, tela 4 do RH Setup (opcional, para usar
  outro cliente). O RH Setup e o RH Transfer continuam gravando o `nuvem.ini` (destino "Nuvem do RH-Emu") sem mudança de
  código: o arquivo, quando existe, vale primeiro (D-581). `teste-final.md`: parte **7.0g** (novo na v0.4.2: entrar pelo
  QR, enviar um save, apagar do cartão, baixar de volta, sair da conta), a linha dela na parte 10 e a nota na 7g.
- **D42-58 — Os secrets ficaram para o dono.** Esta sessão não grava secrets (o proxy recusa os caminhos de secrets do
  Actions), então o `nuvem.ini` do Drive não foi lido. Os passos estão na P-21 de `rhemu/docs/pendencias.md`, com o outro
  passo único do dono: publicar o app do Google ("Em produção"). Até lá, o pack sai como hoje (a nuvem pede o `nuvem.ini`).
- D42-59 a D42-64 ficaram sem uso.

## Prompt 4: 2 jogadores, vibração, trapaças e patches de tradução no RH-Emu (01/01/2027)

- **D42-10 — `cheats/` e `patches/` vão nos dois zips só com o LEIA-ME.txt.** `rhpack/sd-overlay/switch/rhemu/cheats/LEIA-ME.txt`
  e `.../patches/LEIA-ME.txt` dizem o que pôr lá (o `.cht` com o nome do arquivo do jogo; os patches numa pasta com o nome
  do jogo), onde ligar (menu do jogo, "Trapaças" e "Patches") e que nada dali vai em zip nem na nuvem. Na lista "nunca no
  zip" do `build.py` entrou "trapaças e patches de fã" (`switch/rhemu/cheats/*/*`, `switch/rhemu/patches/*/*`,
  `*/cheats/*.cht`), e o `meus-arquivos` recusa as duas pastas (menos o LEIA-ME). O `conferir.py` ganhou o item
  "Trapaças e patches do RH-Emu (dois zips)": as duas pastas só com o LEIA-ME, nenhum `.cht`, `.bps`, `.ups`, `.xdelta`,
  `.vcdiff`, `.ppf` em lugar nenhum (nem `.ips` fora de `atmosphere/`, onde o Atmosphère usa o formato) e o `rhemu.ini` com
  `vibracao=`, `joycon_lado=`, `trapacas=` e `patches=`. Testes: `conferir_teste.py`.
- **D42-11 — O RH Updater e o RH Transfer não apagam `cheats/` nem `patches/`.** No RH Updater, `switch/rhemu/cheats/*` e
  `switch/rhemu/patches/*` entraram nos arquivos do dono (`regras_do_dono`, como as capas): nenhum componente apaga, troca
  nem cria nada lá (`updater-pc.py`, passo 13: a trapaça e o patch do dono ficam iguais e um patch de fora não entra). No
  RH Transfer, `gravar_apagar` recusa apagar nas duas pastas ("capas, trapaças e patches do RH-Emu: não apaga"); gravar
  continua valendo (é o jeito de mandar o `.cht` e o patch pelo navegador).
- **D42-12 — As chaves novas do `rhemu.ini`.** Na fonte única `rhemu/config/rhemu.ini` (de onde sai o
  `switch/rhemu/rhemu.ini` do pack, e o app leva o mesmo texto): `vibracao=normal` (desligada, fraca, normal, forte; a tela
  Controles muda por jogo, console ou todos), `joycon_lado=girar` (o Joy-Con sozinho de lado), `trapacas=1` e `patches=1`
  (0 esconde a página e não aplica nada). Nenhuma chave de 3 ou 4 jogadores: no máximo 2, pedido do dono.
- **D42-13 — DBI (PT-BR) trocado na origem de novo: aceito (como na D41-22).** O "Montar e conferir o pack" do `1290ee5`
  ([run 53124292014](https://github.com/Rholow/rhos/actions/runs/53124292014)) parou no `terceiros.py`: o `translation_ptbr.bin`
  da release `921` do `rashevskyv/DBIPatcher` mudou em 01/01/2027. O `consulta.yml`
  ([run 53124744272](https://github.com/Rholow/rhos/actions/runs/53124744272)) mostrou que quem trocou foi o autor da release, e a
  nota dela diz "Release updated on 2027-01-01 (v0.0.127). Please redownload both DBI.nro and translation_<lang>.bin". O `DBI.nro`
  continua o mesmo (c69e4fde…, 16.637.485 bytes); o `terceiros.py fixar "DBI (PT-BR)"` do mesmo run deu o `translation_ptbr.bin`
  novo (653923fa…, 883.100 bytes), copiado igual no `terceiros.lock`. A versão no `packages.json` continua `921`.

## Prompt F2: v0.4.2, textos e publicação (01/01/2027)

- **D42-20 — O que entra na v0.4.2: todos os oito prompts.** O `main` tem o "[fim do Prompt ...]" de todos os que a v0.4.2 junta:
  5 (`8f0e1bf`, 31/12 15:21), 6 (`54eef2c`, 31/12 16:48), PS2 (`42e286e`, 31/12 20:19), V (`ad4a18c`, 31/12 22:19), N (`17dc27a`,
  01/01 00:25), Correção PS2 e PSP (`aa2182a`, 01/01 03:21), O (`b7faf9f` e `59ddaf3`, 01/01 10:15) e 4 (`e8c745b`, 01/01 10:24). O
  último commit do `main` quando este prompt começou (10:27) era o próprio "[fim do Prompt 4]"; o único commit de meia hora para trás
  sem "[fim]" é o `0f57a36` (o DBI, D42-13, do Prompt 4, que terminou depois dele). Não houve o que esperar nem código pela metade para
  desligar. Nada fica de fora do roteiro por isso. As correções S e PS2 Correção já estavam na v0.4.1.
- **D42-21 — Versões.** Pack **0.4.2** (`rhpack/packages.json` e `rhpack/version.json`; zips `RH-Pack-v0.4.2.zip` e
  `RH-Pack-v0.4.2-microSD.zip`; o LEIA-ME pega do `@VERSAO@`; o código-fonte do RH Boot vai como `RH-Boot-src-v0.4.2.zip`, com o
  LEIA-ME-FONTE dizendo que ele não mudou na v0.4, na v0.4.1 nem na v0.4.2) e **RH-Emu 0.4.2** (D-550). Dos outros apps, mudaram de
  código desde a tag `v0.4.1`: o **RH Launcher** (`regras.c`: capas, trapaças e patches nos arquivos do dono do RH Updater, D42-3 e
  D42-11), **0.3.2 → 0.3.3**, e o **RH Transfer** (`gravar.c`: não apaga capas, trapaças e patches), **0.2.2 → 0.2.3**. O RH Setup
  0.3.0, o RH Boot e o `rh-uv-ok` não mudaram de código (`git diff v0.4.1 HEAD` vazio nas pastas deles) e ficam como estão; o
  `payload.bin` e o `nyx.bin` têm de sair iguais aos da v0.4.1. **Três partes:** o `decidir.py` (`v[0-9]+(\.[0-9]+)+`), o `build.py`
  e o `limpeza.yml` já aceitam `v0.4.2`; o `conferir.py` não tem regra de versão; o `util_versao_cmp` do RH Updater compara número a
  número, então `v0.4.1 < v0.4.2 < v0.5` e `v0.4.2 = v0.4.2.0`. Nada precisou de correção. O `logica-pc.sh`, seção "Versões de três
  partes", ganhou 8 comparações com a v0.4.2, a v0.4.2 no `limpeza.yml`, no `decidir.py` e no `build.py`, "depois da v0.4.2 vem a
  v0.5" e a versão 0.4.2 nos dois JSON (98 ok, 0 falhas nesta sessão).
- **D42-22 — (substituída pela D42-24) A v0.4.2 sairia sem o cliente do Google embutido, e os textos diriam isso.** A chave do cache do `rhemu.nro` no `main`
  ainda é `rhpack-rhemu-…-g0` (o "O que fazer" do build `0f57a36`, run 53124858719): os secrets `RHEMU_GOOGLE_ID` e
  `RHEMU_GOOGLE_SEGREDO` não foram gravados (P-21; esta sessão também não grava secrets, D42-58). Não dá para esperar por eles, e
  publicar a v0.4.2 sem o Prompt N seria pior: o resto dele (a página Arquivos na nuvem, a entrada direta pelo QR, "Sair da
  conta", as mensagens do "Em produção") funciona com o `nuvem.ini` do dono, que vale primeiro (D-581). Então nada foi desligado,
  e os textos deixaram de prometer "sem `nuvem.ini`": LEIA-ME (topo, parte 9 tela 4 e parte 12: "nesta v0.4.2 ainda com o
  nuvem.ini no cartão"), `teste-final.md` do pack (passo 11 do roteiro, 7.0g com o `nuvem.ini` no cartão e a linha do log "o do
  nuvem.ini do cartão", a nota da 7g) e o do RH-Emu (seção "a nuvem só com o QR"). Quando os secrets forem gravados, a versão
  seguinte sai com o cliente dentro (a chave do cache muda sozinha) e o `nuvem.ini` vira opcional.
- **D42-23 — Textos da v0.4.2.** LEIA-ME: "Novo na v0.4.2" no topo, antes do "Novo na v0.4.1", com seis linhas sem termos técnicos
  (a lista com capas, mais rápido por console, os três modos, dois jogadores e o resto do Prompt 4, a nuvem pelo QR, PS2 e PSP
  que fechavam). `teste-final.md` do pack: título e cabeçalho na v0.4.2, e a seção do topo virou **"Primeiro: o roteiro da
  v0.4.2"**, com 12 passos na ordem do teste: pôr a v0.4.2 por cima, **Teste de velocidade** (portátil e TV), **PS2** (Budokai 3
  pela placa e pelo processador, juntando as partes 7.0 da v0.4.1, 7.0e e 7.0h), PSP (God of War: Ghost of Sparta), **a lista
  nova com capas**, o som (o 7.0b da v0.4.1, que não foi testado), os outros consoles mais rápidos (7.0c e 7.0d), as otimizações
  (7.0j), o Prompt 4 (7.0i), a nuvem (7.0g) e **o que guardar para o Claude ler**: `rhemu-teste-velocidade.txt`,
  `rhemu-medidas.txt`, os `rhemu-log.txt` com nome (`ps2-placa`, `ps2-processador`, `psp-placa`, `psp-processador`...),
  `rhemu-teste-som.txt`, `rhemu-teste-som.wav` e, se fechou, o `.log` de `atmosphere/crash_reports`. As partes 7.0 a 7.0j ficam como
  o detalhe, com "pule se já fez o roteiro do topo"; a parte 10 ganhou a linha do roteiro. RH Transfer 0.2.3, RH Launcher 0.3.3,
  RH-Emu 0.4.2 e os nomes da release v0.4.2. O `rhemu/docs/teste-final.md` ganhou a mesma seção, com as linhas do log de cada
  passo. Nenhum prompt ficou de fora (D42-20), então nada saiu do roteiro.
- **D42-24 — Os secrets chegaram: a v0.4.2 sai com o cliente do Google embutido (substitui a D42-22).** Às 11:33 chegou, por outra
  sessão, o pedido do dono: os secrets `RHEMU_GOOGLE_ID` e `RHEMU_GOOGLE_SEGREDO` estão gravados no `Rholow/rhos`, o app do Google
  do projeto RhOS está "Em produção", e o cliente tem de entrar na v0.4.2. Conferido sem ler nem mostrar os valores: os três
  workflows usam exatamente esses dois nomes, e só nos passos certos (`rhemu.yml`: o "O que já está compilado", para a chave, e o
  "Compilar" do job Switch; `build.yml`: o "O que fazer", para a chave, e o passo "RH-Emu" do job Apps; `limpeza.yml`: a chave do
  cache). As duas runs do RH-Emu das 10:29 eram de antes dos secrets (chave `-g0`). A do push (53125787634) foi cancelada, porque
  o `rhemu.nro` dela sairia sem o cliente e a bateria dela é a mesma da run de medição (53125806525, mesmo código). No lugar, um
  Run workflow do `rhemu.yml` ([run 53132778848](https://github.com/Rholow/rhos/actions/runs/53132778848), no `7c46bcc`) calculou
  a chave `rhpack-rhemu-065dec5f-290cb657…-g837e…`: os secrets chegaram. O job Switch dela compila o `rhemu.nro` com o cliente, e
  o build da release pega esse do cache. Os textos voltaram ao que o Prompt N escreveu ("é só escanear o QR", `nuvem.ini`
  opcional): LEIA-ME, os dois `teste-final.md` (passo 11 e 7.0g sem `nuvem.ini`, linha do log "o embutido no RH-Emu") e a P-21, com
  os dois passos do dono marcados como feitos. O `nuvem.ini` continua fora dos zips (o `conferir.py` e a conferência por fora
  olham). **Como saber que o cliente entrou, sem os valores:** no `rhemu.nro` baixado da release, procura-se o embaralhamento da
  D-580 (que é fixo e público, no `cmake/cliente_google.cmake`) do começo conhecido do segredo (`GOCSPX-`, posição 0) e do fim
  conhecido do identificador (`.apps.googleusercontent.com`); sem os secrets, nenhum dos dois aparece.

- **D42-25 — v0.4.2 publicada.** Antes do build, a bateria do RH-Emu inteira ficou verde no
  [run 53132778848](https://github.com/Rholow/rhos/actions/runs/53132778848) (`7c46bcc`; o ARM64 terminou às 14:18). Esse run também compilou o
  `rhemu.nro` com os secrets. O run do push do `81b19a3` (só a tabela de desempenho, um `.md`) repetia a mesma bateria, com o mesmo
  código (o `decidir.py` ignora `*.md`), e foi cancelado.
  - **Build:** `build.yml` com `versao=v0.4.2` ([run 53151045499](https://github.com/Rholow/rhos/actions/runs/53151045499)).
    - "O que fazer": `final=1`, `montar=1`, `rhemu_ok=1`, "RH-Emu testado no run 53132778848", e a chave do `rhemu.nro` com
      `-g837e650b96ed` (não `-g0`).
    - "Montar e conferir o pack" rodou de verdade: **24/24 itens certos**.
    - "Publicar" pôs a **tag `v0.4.2` no `cb832db`**.
    - Os apps vieram do cache (o mesmo código já montado no `main`).
  - **Release:** [v0.4.2](https://github.com/Rholow/rhos/releases/tag/v0.4.2), a `latest`, sem pré-release.
    - Os dois zips têm 201.405.323 bytes e 312 entradas cada.
    - Vão também os sete do RH Updater.
  - **Conferida por fora**, baixando da release (0 falhas, com o script da sessão):
    - o `rhemu.nro` é a 0.4.2 e é igual ao `switch/MeusApps/RH-Emu.nro` e ao `rhemu.nro` avulso da release;
    - o cliente do Google está embutido (os dois embaralhamentos da D-580 achados) e não aparece em texto;
    - o `rhemu.ini` é igual ao `rhemu/config/rhemu.ini`, com as 19 chaves novas;
    - os apps estão nas versões certas: RH Transfer 0.2.3 (nos dois lugares), RH Launcher 0.3.3 e RH Setup 0.3.0;
    - o `version.json` diz 0.4.2, o `RH-Boot-src-v0.4.2.zip` está lá, e o LEIA-ME traz o novo na v0.4.2;
    - as 13 licenças estão lá (a GPL 3.0 e a OFL da Inter conferidas pelo texto);
    - `cheats/`, `patches/` e `capas/` têm só o LEIA-ME, e não há nenhuma imagem de capa;
    - `payload.bin`, `update.bin` e `reboot_payload.bin` são iguais aos da v0.4.1 e têm a marca RHBT; o `nyx.bin` também é igual ao da v0.4.1;
    - o `override_config.ini` está lá, com os 5 temas;
    - não há `.nsp` para instalar, nem `nuvem.ini`, nem nada proibido;
    - os dois zips são iguais por dentro.
- **D42-26 — Limpeza.** `limpeza.yml` com `manter=v0.4.2`
  ([run 53151611352](https://github.com/Rholow/rhos/actions/runs/53151611352)):
  - apagou a release e a tag v0.4.1;
  - ficam só a release e a tag `v0.4.2`, a `latest`, com 0 artefatos e sem `rhpack-teste`;
  - os 16 branches antigos (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) não foram tocados.

  Daqui em diante, os commits de texto levam `[skip ci]`. D42-27 a D42-39 ficaram sem uso.
