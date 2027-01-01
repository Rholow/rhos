# RH Pack v0.4.3 — decisões

Continuação de `decisoes-v0.4.2.md`. Numeração D43-1, D43-2...; cada prompt da v0.4.3 acrescenta a sua parte, na sua seção, nos
números que recebeu. O que é só do RH-Emu fica em `rhemu/docs/decisoes.md`. A versão do pack ficou 0.4.2 até o Prompt F3,
que publicou a v0.4.3.

## Prompt U: nuvem unificada — o RH Setup e o RH Launcher com o mesmo login pelo QR do RH-Emu (01/01/2027)

Números D43-1 a D43-19. As do RH-Emu são a D-605 a D-608 (`rhemu/docs/decisoes.md`).

- **D43-1 — RH Setup 0.4.0: o passo 4 abre o RH-Emu.** O passo "Nuvem do RH-Emu" do assistente (título do cartão: "Nuvem dos
  saves") não tem mais login próprio: um item, "Entrar com a conta do Google" (ou "Ver a conta no RH-Emu", com a conta ligada),
  com a pílula "Não ligada" ou "Conta ligada". A abre o `sdmc:/switch/rhemu/rhemu.nro` com `--nuvem --voltar rhsetup`
  (`envSetNextLoad`, como o NXThemes; D-605), que mostra o QR do Google da D-584; X pula ("depois: RH-Emu, − → Nuvem, ou RH
  Launcher → Ajustes → Nuvem do RH-Emu"). Antes de sair, o `estado.ini` fica com `tela=4` e `concluido=0`: se o RH-Emu fechar
  por outro caminho, o RH Launcher abre o RH Setup de novo neste passo. Se o `envSetNextLoad` falhar, o `concluido` volta ao que
  era e o aviso diz onde entrar depois. **Sem o `rhemu.nro` no cartão**, o passo não tem item: o texto diz que o RH-Emu não está
  no cartão e que a nuvem é dele, A não faz nada e X pula.
- **D43-2 — A volta do RH-Emu: `--voltou-da-nuvem`.** O RH-Emu abre o RH Setup com esse argumento (D-606). O RH Setup lê o
  `estado.ini` e continua no passo 4 mesmo se o estado disser `concluido=1`. **Com a conta ligada**, vai para o passo seguinte (o
  fim), com o aviso "Voltou do RH-Emu: conta do Google ligada" e o item "Nuvem dos saves: Conta ligada" no resumo. **Sem a conta**
  (B no QR, ou o login não terminou), fica no passo 4 com "Não ligada" e o aviso "a conta não foi ligada. A tenta de novo; X
  pula". "Ligada" é só **se o `switch/rhemu/nuvem/conta.txt` existe**: o RH Setup nunca abre o arquivo (o RH-Emu apaga o arquivo
  ao sair da conta ou quando o Google encerra o acesso, então a existência basta). O fim mostra o mesmo estado, lido na hora.
- **D43-3 — Saiu do RH Setup tudo o que era da página antiga.** `data/nuvem.html`, `source/nuvem_srv.c/.h` (o servidor que
  gravava o `nuvem.ini`), a rede (socket e nifm: `sistema_rede_iniciar`, `sistema_ip`, `sistema_aleatorio`), o QR Code
  (`qrcodegen` saiu do `Makefile` e do `TERCEIROS.md`), o código comum do `nuvem.ini` (`rhpack/apps/comum` saiu do `Makefile`
  do RH Setup; continua no RH Launcher, para o relatório), a caixa "Trocar a nuvem do RH-Emu?", os campos de ID, chave e .json
  e as mensagens do `nuvem.ini`. Saíram também o teste `testes/nuvem-pc.sh` (com o `teste-nuvem.c`) e o passo dele no
  `build.yml`. O `rhsetup.nro` não leva mais nenhum dos textos do cliente do Google (`apps.googleusercontent.com`, `GOCSPX-`)
  nem "nuvem.ini".
- **D43-4 — `--nuvem` no RH Setup, para um RH Launcher antigo.** O RH Launcher até a 0.3.3 abre o RH Setup com `--nuvem`.
  Se o RH Updater trocar só o RH Setup, esse atalho continua funcionando: com `--nuvem` o RH Setup vai direto ao RH-Emu com
  `--nuvem --voltar rhlauncher` e sai, sem desenhar nada; sem o `rhemu.nro`, abre o assistente no passo 4, que diz o que falta.
  Nos dois casos o arquivo `switch/rhsetup/abrindo` (da primeira vez) fica como está.
- **D43-5 — RH Launcher 0.3.4: Ajustes → Nuvem do RH-Emu abre o RH-Emu.** `abrir_rhemu_nuvem` (no lugar do
  `abrir_rhsetup_nuvem`) chama o `envSetNextLoad` com o `rhemu.nro` e `--nuvem --voltar rhlauncher` (`util_nuvem_rhemu`, em
  `util.c`, testado no PC). Sem o `rhemu.nro`, o rodapé diz "O RH-Emu não está no microSD: instale pelo RH Updater". Sem conta, o
  RH-Emu mostra o QR; com a conta, a página Nuvem (a conta, "Arquivos na nuvem", "Sair da conta"); ao entrar ou apertar B ele volta
  para o RH Launcher. Pelo Álbum (applet) também: com `--nuvem` o RH-Emu não mostra o aviso de memória (D-607). O texto do item
  nos Ajustes diz isso.
- **D43-6 — Build e conferência.** O `conferir.py` (item "Apps do RH") troca as exigências da página antiga pelas novas: o
  `rhsetup.nro` tem `--nuvem --voltar`, `--voltou-da-nuvem` e `nuvem/conta.txt`, e **não** tem `/api/nuvem`, `nuvem.ini`, "ID do
  cliente" nem os textos do cliente do Google; o `hbmenu.nro` tem `--nuvem --voltar rhlauncher`; o `rhemu.nro` tem
  `--voltou-da-nuvem`; **nenhum arquivo `nuvem.html`** em zip nenhum. A recusa do `nuvem.ini`, das contas do RH-Emu e do cliente do
  Google nos zips, no `meus-arquivos` e nos logs (`build.py`, `conferir.py`) fica igual; só mudaram a explicação e a mensagem (a
  nuvem entra pelo QR do RH-Emu, não mais pelo RH Transfer nem pelo RH Setup). Conferido no `rhsetup.nro` e no `hbmenu.nro`
  compilados aqui com o devkitPro: nenhum `/api/nuvem`, nenhum texto do Google no RH Setup.
- **D43-7 — Testes.** RH Setup (`testes/logica-pc.sh`, 94 conferências): o passo 4 com o item e "Não ligada", sem ID, chave nem
  `nuvem.ini` no texto; X pula para o fim, que mostra "Não ligada"; A abre o RH-Emu com `--nuvem --voltar rhsetup` e deixa
  `tela=4`, `concluido=0`; a volta sem conta (passo 4, aviso, A tenta de novo); a volta com conta (o fim com "Conta ligada"; B
  volta ao passo, com "Conta ligada" e "Ver no RH-Emu"); apagar o `conta.txt` (sair da conta no RH-Emu) mostra "Não ligada"; sem o
  `rhemu.nro` (aviso, A não abre, X pula); o `--nuvem` antigo com e sem o RH-Emu. `testes/tela-pc.sh`: as imagens do passo 4, da
  volta com e sem conta e sem o RH-Emu. RH Launcher (`testes/logica-pc.sh`): o argv do RH-Emu e o caso sem o `rhemu.nro`. RH-Emu:
  `teste_app_nuvem` (D-608).
- **D43-8 — Textos e versões: RH Setup 0.4.0 e RH Launcher 0.3.4.** `Makefile` e `config.h` dos dois (o RH Setup passa de 0.3.0 a
  0.4.0 porque o passo 4 mudou de funcionamento; o RH Launcher, de 0.3.3 a 0.3.4); o pack continua 0.4.2 (nenhuma release). O LEIA-ME
  diz que a nuvem tem **um login só, pelo QR, no RH-Emu, no RH Setup ou no RH Launcher** (partes 9, 10 e 12) e tirou o "cole pelo
  celular no RH Setup". O `rhpack/docs/teste-final.md` ganhou a parte **7.0k (novo na v0.4.3)**: entrar pelo RH Launcher → Ajustes →
  Nuvem do RH-Emu, ver que o RH-Emu já mostra a conta ligada, pelo Álbum, o RH Setup com "Conta ligada", sair da conta no RH-Emu e ver
  o RH Setup mostrar "Não ligada", entrar pelo RH Setup e o B no QR; as partes 3 e 4 (a tela 4 e os Ajustes) e a 10 (o que mandar)
  foram atualizadas, e a 7g e a reserva do cliente do Google não mandam mais o `nuvem.ini` pelo RH Setup nem pelo RH Transfer (só
  direto no cartão). O `rhemu/docs/teste-final.md` ganhou a seção "Novo na v0.4.3: a nuvem com um login só".
- D43-9 a D43-19 ficaram sem uso.

## Prompt T: RH Transfer mais rápido e sem as opções de BIOS e de nuvem (01/01/2027)

Números D43-20 a D43-39.

- **D43-20 — Medir antes de mudar: a linha "medição" no registro e o `testes/velocidade-pc.sh`.** Cada envio termina com uma linha
  `envio: medição "<nome>": X MB em Y s (Z MB/s); rede A s (B MB/s); cartão C s (D MB/s); rede parada esperando o cartão E s; N
  blocos de M MiB` no `switch/rh-transfer/log.txt`. "Rede" é o tempo em `poll()` + `recv()`; "cartão" é o tempo dentro do
  `gravar_escrever` (o `fsFileWrite`); "parada" é o tempo em que a rede não pôde ler porque todos os blocos esperavam o cartão. O
  teste novo manda 300 MB por localhost para o servidor compilado no PC, com o **cartão de mentira lento** (`RHT_CARTAO_MBS`, padrão
  25 MB/s: cada gravação espera o tempo de um microSD dessa velocidade) e uma **rede do tamanho de um Wi-Fi** (o cliente manda no
  máximo 20 MB/s, com buffer de envio de 64 KiB, e o servidor usa o buffer de recepção de 256 KiB do Switch, `RHT_RCVBUF`; sem isso o
  Linux guarda vários MB no buffer e esconde a rede parada). O arquivo gravado é conferido pelo SHA-256. A parte comum dos dois testes
  do servidor (compilar no PC) saiu para `testes/montar-servidor-pc.sh`. Antes da mudança, com o código da v0.4.2 (recebe e grava na
  mesma thread, blocos de 1 MiB): **13,7 MB/s** (300 MB em 21,9 s; cartão 12,2 s e rede 9,5 s, um depois do outro), quando a rede dá
  20 e o cartão 25. De passagem: o texto do último erro do `gravar.c` passou de 48 para 96 bytes (a mensagem "capas, trapaças e
  patches do RH-Emu: não apaga" era cortada, e o gcc avisava).
- **D43-21 — Receber e gravar ao mesmo tempo: uma thread de gravação e três blocos de 4 MiB.** O `rota_enviar` enche um bloco pela
  rede e entrega à thread de gravação (`laco_gravar`), que grava os blocos na ordem, cada um no seu deslocamento; a rede já enche o
  seguinte. A rede só para quando os três blocos esperam o cartão (o tempo parado sai na medição). Memória: 12 MiB fixos
  (`g_blocos`), nunca o arquivo inteiro; o primeiro bloco serve de buffer para o resto (descartar um corpo recusado, o "Pegar do
  console"). Três e não dois: um bloco a mais cobre uma gravação mais lenta que a média (o `fsFileWrite` do FAT32 às vezes demora
  ao alocar os clusters) sem parar a rede; mais que três só gasta memória. Continua igual: a conferência do tamanho (o envio só
  termina com todos os bytes do `Content-Length`), o `.rht-parcial` apagado se a conexão cair, o app fechar ou o cartão falhar (a
  thread de gravação para no primeiro erro, marca, e a rede para no bloco seguinte), a divisão em partes do FAT32 (um bloco de 4 MiB
  pode cair entre duas partes: o `gravar_escrever` já divide) e o "Pegar do console". A thread do servidor pede o núcleo 1 e a de
  gravação o núcleo 2 (`svcSetThreadCoreMask`): a pthread da libnx nasce no núcleo do programa, o mesmo da tela a 60 quadros por
  segundo; se o sistema recusar (no modo applet, por exemplo), ficam onde estão e o registro diz. No teste do PC, `RHT_BLOCOS=1`
  e `RHT_BLOCO_MIB=1` refazem o jeito antigo para comparar; `RHT_FALHA_GRAVAR` faz o cartão falhar no meio (teste novo no
  `servidor-pc.sh`: 500, "erro ao gravar no microSD", nada fica no cartão). **Resultado no PC (300 MB, rede de 20 MB/s, cartão de
  25 MB/s): antes 13,7 MB/s, depois 19,7 MB/s** (a rede sem parar: 15,0 s em recv, 0,0 s esperando o cartão). O `build.yml` ganhou o
  passo "RH Transfer (velocidade...)", que roda os dois modos e falha se o ganho ficar abaixo de 1,25 vez.
- **D43-22 — Rede: buffers de TCP maiores, do maior para o menor, e o Wi-Fi com prioridade.** O `rede.c` tenta, na ordem: "grande"
  (recepção de 1 MiB podendo crescer até 4 MiB, envio igual, `sb_efficiency` 12: ~97 MiB de memória de transferência), "média"
  (recepção 1→4 MiB, envio 512 KiB→2 MiB, sb 8: ~48 MiB), "pequena" (512 KiB→2 MiB e 256 KiB→1 MiB, sb 8: ~24 MiB) e a da v0.2.3
  (256 KiB→1 MiB e 32→256 KiB, sb 8); se o `socketInitialize` recusar todas, a padrão da libnx. O máximo que o Switch aceita não está
  escrito em lugar nenhum: por isso a escada, e o registro diz qual ficou ("rede: configuração ..."), para o teste no console. Cada
  uma só é tentada se sobrar memória para ela mais 128 MiB para o resto do app (a memória de transferência sai do heap do app: um
  `malloc` de teste do tamanho certo); no modo applet (aberto pelo Álbum, pouca memória) as acima de 32 MiB são puladas. A conta da
  memória é a mesma do `bsd.c` da libnx (soma dos máximos e do UDP, arredondada à página, vezes o `sb_efficiency`). O envio (Pegar
  do console) ganhou o mesmo aumento no tx. **Modo de desempenho do Wi-Fi:** a libnx tem o `appletSetWirelessPriorityMode`
  (`OptimizedForWlan`, 4.0.0+); o app pede ao abrir e volta ao `Default` ao sair. Se o sistema recusar (no modo applet pode), fica
  no registro e nada mais muda. Nada disso roda no PC (é só do console): o passo novo do `teste-final.md` confere no registro.
- **D43-23 — Processador rápido e console acordado durante a transferência.** O `main.c` liga
  `appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad)` (1785 MHz; 7.0.0+) quando um arquivo começa a chegar ou a sair e volta ao
  `Normal` 2 s depois do último (a folga cobre a conferência entre dois arquivos da fila, sem ficar ligando e desligando), no erro
  (o envio que falha também acaba) e ao sair do app. A recusa do sistema vai uma vez para o registro. O bloqueio do sono e da tela
  apagando que já existia (`appletSetMediaPlaybackState` + `appletSetAutoSleepDisabled`, etapa 3.6, 10 s de folga) passou a valer
  também no "Pegar do console" (`estado_baixando`). A libnx não tem outra chamada para isso além dessas duas.
- **D43-24 — MB/s ao vivo e o tempo que falta, no console e na página.** Antes os dois mostravam a média desde o começo do arquivo,
  que demora a mudar quando a rede melhora ou piora. Agora:
  - no console, o `estado.c` guarda uma amostra a cada 0,5 s e a velocidade é a das últimas ~3 s (`Estado.vel`); o "falta" usa a
    mesma. No primeiro segundo ainda vale a média. O número ficou em azul-claro, para achar na tela. O "Concluído" (no rodapé e na
    lista dos últimos) ganhou a média do arquivo: "em /rhpack/instalar/ (19,7 MB/s)";
  - na página, as amostras do `upload.onprogress` dos últimos ~3 s fazem a velocidade e o "falta"; o "✓ Concluído" continua com a
    média do arquivo inteiro.

  O `tela-pc.sh` desenha o "recebendo" com a velocidade ao vivo diferente da média (12,4 contra 8,3 MB/s) e o "Concluído" com os
  MB/s.
- **D43-25 — Saem os destinos "BIOS do RH-Emu" e "Nuvem do RH-Emu" (pedido do dono).** Saíram do `destinos.c/h` (as duas linhas e os
  tipos `DESTINO_BIOS` e `DESTINO_NUVEM`), da página (os dois botões e as extensões), do servidor (a `rota_nuvem`, o caso da nuvem no
  `preparar` e no `verificar`, o nome escondido do `.json` do Google) e dos testes (os passos de BIOS e de nuvem do `servidor-pc.sh`
  e a linha do nuvem.ini na imagem 11 do `tela-pc.sh`, que virou `11-rhemu-pegar`). Uma página antiga aberta no navegador que ainda
  mande `d=bios` ou `d=nuvem` recebe 400 "Destino desconhecido." e nada é gravado (testes novos, junto com "a página não tem mais BIOS
  nem Nuvem"). O RH Transfer não usa mais o `rhpack/apps/comum/nuvem_ini.c`: saiu do `Makefile` e do `montar-servidor-pc.sh` (o RH
  Setup continua usando). A BIOS continua indo direto no cartão, em `switch/rhemu/bios/` (o LEIA-ME diz). O nuvem.ini não é mais
  necessário: o RH-Emu traz o cliente do Google embutido desde a v0.4.2 (D-551, D-580). O "Pegar do console" não mudou: continua
  nunca mandando `bios/`, `nuvem/` nem o `nuvem.ini` (o teste agora põe um `nuvem.ini` e uma BIOS à mão no cartão para conferir). Ficou
  de fora, por ser de outros apps: o `rhpack/build.py` ainda diz "mande pelo RH Transfer" nas mensagens de recusa do nuvem.ini e do
  cliente do Google; a troca fica para quem mexer no build.
- **D43-26 — Textos e versão: RH Transfer 0.2.4.** `Makefile` e `config.h` em 0.2.4; o pack continua 0.4.2. O LEIA-ME (parte 11)
  perdeu as linhas de BIOS e Nuvem e ganhou: a BIOS vai direto no cartão em `switch/rhemu/bios/`, a nuvem do RH-Emu não precisa de
  arquivo, o que ficou mais rápido (recebe e grava ao mesmo tempo, processador no máximo, MB/s e "falta" na tela e na página) e a
  dica do Wi-Fi de 5 GHz perto do roteador. Na parte 12, o `nuvem.ini` opcional deixou de citar o destino do RH Transfer (fica
  "cole pelo celular no RH Setup, ou copie direto no cartão"). De passagem, o LEIA-ME e o `teste-final.md` diziam "B sai; Y gera um
  código novo", mas o app sai com **+** (o primeiro + num envio só avisa) e não tem Y: corrigido nos dois. O `teste-final.md`, parte
  2 (agora "RH Transfer 0.2.4"), trocou o passo da BIOS pelos dois "novo na v0.4.3" (os quatro destinos; mandar um jogo de 1 GB pelo
  navegador no Wi-Fi de 5 GHz, anotar os MB/s da tela no meio e no "Concluído", e guardar o `rh-transfer-log.txt` com as linhas da
  rede, do processador, dos núcleos e da medição), e a parte 10 pede esses números de volta. O `rhtransfer-notas.md` ganhou a
  seção 6 (velocidade) e a 4.4 aponta para ela.
- D43-27 a D43-39 ficaram sem uso.

## Prompt F3: v0.4.3, textos e publicação (01/01/2027)

Números D43-40 a D43-59. As do RH-Emu são a D-615 em diante (`rhemu/docs/decisoes.md`).

- **D43-40 — O que entra na v0.4.3: os três prompts.** O `main` tem o "[fim do Prompt ...]" dos três que a v0.4.3 junta: T
  (`115f307`, 01/01 17:48), U (`53177e2`, 01/01 18:01) e L (`dd1ff9c`, 01/01 18:34). Quando este prompt começou (18:38), o último
  commit do `main` era o próprio "[fim do Prompt L]"; os commits da última meia hora (`679a758`, `c07e989`, `98347ed`, `dd1ff9c`) são
  todos do Prompt L, que terminou. Não houve o que esperar nem código pela metade para desligar ou desfazer: nada fica de fora.
- **D43-41 — Versões.** Pack **0.4.3** (`rhpack/packages.json` e `rhpack/version.json`; zips `RH-Pack-v0.4.3.zip` e
  `RH-Pack-v0.4.3-microSD.zip`; o LEIA-ME pega do `@VERSAO@`; o `RH-Boot-src-v0.4.3.zip` com o LEIA-ME-FONTE dizendo que o RH Boot
  não mudou na v0.4, na v0.4.1, na v0.4.2 nem na v0.4.3) e **RH-Emu 0.4.3** (D-615). Os apps do pack já vieram com a versão nova dos
  seus prompts: RH Transfer **0.2.4** (T, D43-26), RH Setup **0.4.0** e RH Launcher **0.3.4** (U, D43-8). O RH Boot, o `rh-uv-ok` e
  o `rhpack/apps/comum` não mudaram de código (`git diff v0.4.2 HEAD` vazio nas pastas deles): o `payload.bin` e o `nyx.bin` têm de
  sair iguais aos da v0.4.2. **Três partes:** o `decidir.py`, o `build.py` e o `limpeza.yml` já aceitam `v0.4.3`, e o
  `util_versao_cmp` do RH Updater compara número a número; nada precisou de correção. O `logica-pc.sh` do RH Launcher, seção
  "Versões de três partes", ganhou 8 comparações com a v0.4.3 (acima da v0.4.2 e da v0.4.1, abaixo da v0.5 e da v0.4.10, igual à
  0.4.3 e à v0.4.3.0), a v0.4.3 no `limpeza.yml`, no `decidir.py` e no `build.py`, "depois da v0.4.3 vem a v0.5" e a versão 0.4.3
  nos dois JSON (rc 0, nenhuma falha nesta sessão).
- **D43-42 — As mensagens antigas do "mande pelo RH Transfer".** O Prompt T (D43-25) deixou para quem mexesse no build as duas
  mensagens que ainda mandavam o cliente do Google pelo RH Transfer, que não tem mais esse destino: a recusa do `meus-arquivos` no
  `build.py` ("o RH-Emu já traz o seu embutido; a conta entra pelo QR") e o erro do passo do `meus-arquivos` no `build.yml` ("nunca
  no zip: a nuvem entra pelo QR do RH-Emu"). A recusa em si não mudou.
- **D43-43 — Textos da v0.4.3.** LEIA-ME: o "Novo na v0.4.3" no topo passou a ter as três novidades, sem termos técnicos: o RH
  Transfer mais rápido (parte 11: recebe e grava ao mesmo tempo, a velocidade e o tempo que falta; a BIOS direto no cartão, a nuvem sem
  arquivo), um login só para a nuvem (partes 9, 10 e 12) e o jogo escolhido marcado com a cena de fundo (parte 12). `teste-final.md`
  do pack: título e cabeçalho na v0.4.3 ("Precisa de" sem o `nuvem.ini` e com o Wi-Fi de 5 GHz e um jogo de 1 GB), e a seção do topo
  virou **"Primeiro: o roteiro da v0.4.3"**, com 8 passos na ordem pedida: pôr a v0.4.3 por cima, **a velocidade do RH Transfer**
  (parte 2), **o PS2** (Budokai 3 pela placa e pelo processador, 7.0e e 7.0h), **o PSP** (God of War: Ghost of Sparta, 7.0h), **a lista
  nova** (o jogo marcado e a cena de fundo, 7.0l), **a nuvem** (um login só, 7.0k, com o envio de um save da 7.0g) e **o que guardar
  para o Claude ler**: o `rh-transfer-log.txt` e os MB/s anotados, os `rhemu-log.txt` com nome (`ps2-placa`, `ps2-processador`,
  `psp-placa`, `psp-processador`, `lista` e `nuvem`), o `rhsetup-log.txt`, o `rhemu-medidas.txt` e, se fechou, o `.log` de
  `atmosphere/crash_reports`. Do roteiro da v0.4.2 só ficaram o PS2 e o PSP, os que ainda não foram testados (pedido do dono); o resto
  continua nas partes 7.0b a 7.0j, com uma linha dizendo isso. A parte 0 (a release e o `RH-Boot-src-v0.4.3.zip`), a 1 (o rodapé
  "RH Pack v0.4.3"), a 7 (RH-Emu 0.4.3) e a 10 (o passo 8 do roteiro) seguiram a versão. O `rhemu/docs/teste-final.md` ganhou a mesma
  seção, com as linhas do log de cada passo (D-616).
- **D43-44 — Publicação da v0.4.3.** A bateria do RH-Emu da 0.4.3 ficou verde no
  [run 53182210600](https://github.com/Rholow/rhos/actions/runs/53182210600) (`512a548`: PC e Windows, ARM64 pelo qemu, ASan e
  UBSan nas duas metades e o `rhemu.nro` do Switch). O `ed173a7` (item 2) só mexeu em `.md`, que não contam para o `TESTADO` do
  `decidir.py`: o run dele foi cancelado e o build reaproveitou a bateria. Com a pré-release `rhpack-teste` do `ed173a7` pronta
  (build 53196731613, verde), o `build.yml` rodou com `versao=v0.4.3` ([build 53197312571](https://github.com/Rholow/rhos/actions/runs/53197312571)):
  o "O que fazer" deu `final=1`, `montar=1` e `rhemu_ok=1`; os apps, o RH Boot e os testes vieram do cache (mesmas chaves, mesmo
  código); o "Montar e conferir o pack" montou de verdade (312 entradas, 201,4 MB, a lista "nunca no zip" sem nada) e a conferência deu
  **24/24**. A release **v0.4.3** é a `latest`, sem pré-release nem rascunho, com a **tag no `ed173a7`**: `RH-Pack-v0.4.3-microSD.zip` e
  `RH-Pack-v0.4.3.zip` (201.380.540 bytes e 312 entradas cada) e os sete do RH Updater (`RH-Boot.zip`, `RH-Launcher.nro`,
  `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip`, `rh-aprovados.ini`). **O cliente do Google:** a chave do cache do
  `rhemu.nro` foi `rhpack-rhemu-065dec5f-…-g837e650b96ed` (não `-g0`: os secrets estavam lá) nos dois runs, e o `rhemu.nro` da release
  tem os dois pedaços embutidos (D43-45), conferidos sem ler nem imprimir os valores.
- **D43-45 — Conferência por fora.** Os nove arquivos da release foram baixados pela API para uma pasta vazia do rascunho e conferidos
  por um script à parte (`python3 -I`), contra o `RH-Boot.zip`, o `rhemu.nro`, o `rh-transfer.nro` e o `rhsetup.nro` da v0.4.2 baixados
  antes: **72 conferências certas, 0 falhas**, nos dois zips. Versões: `version.json` 0.4.3, LEIA-ME "RH Pack v0.4.3" com o "Novo na
  v0.4.3", `RH-Boot-src-v0.4.3.zip`, e nos NACP RH-Emu 0.4.3, RH Transfer 0.2.4, RH Setup 0.4.0 e RH Launcher 0.3.4, cada `.nro`
  igual à cópia de `switch/MeusApps/` e ao avulso da release. RH Transfer sem os destinos BIOS e Nuvem; RH Setup sem a página antiga
  (nem `data/nuvem.html`, nem `/api/nuvem`, `nuvem.ini` ou os textos do cliente do Google) e com a volta do RH-Emu (`--voltou-da-nuvem`);
  nenhum `nuvem.html`, `nuvem.ini`, conta nem fila; `capas/` só com o LEIA-ME, nenhuma cena nem imagem em `switch/rhemu/`; `cheats/` e
  `patches/` só com o LEIA-ME; o `payload.bin`, o `bootloader/update.bin` e o `atmosphere/reboot_payload.bin` byte a byte iguais aos
  da v0.4.2 e com o `RHBT`, o `nyx.bin` e o `RH-Boot.zip` avulso iguais; 9 `.nsp`, todos do Atmosphère (`hbl.nsp` e os `exefs.nsp`),
  nenhum para instalar; nenhum nome proibido, jogo nem BIOS; nenhum identificador nem segredo inteiro do Google em texto; o LEIA-ME sem
  oferecer o que é proibido; os dois zips iguais por dentro. A primeira passada acusou o LEIA-ME por causa do BOM do começo, que é de
  propósito (`build.py`, para abrir certo no Bloco de Notas): o erro era do script, que passou a ler com `utf-8-sig`.
- **D43-46 — Limpeza.** O `limpeza.yml` com `manter=v0.4.3` ([run 53197950063](https://github.com/Rholow/rhos/actions/runs/53197950063),
  verde) apagou a release e a tag `v0.4.2`. Ficaram só a release e a tag `v0.4.3`, com 0 artefatos; a `rhpack-teste` não existe. Os
  branches antigos (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) estão iguais. Os commits de texto depois disso levam `[skip ci]`.

As D43-47 a D43-59 (reservadas para o Prompt F3) ficaram sem uso.
