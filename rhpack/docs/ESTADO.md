# RH Pack — estado atual (resumo)

**Este arquivo é o resumo.** Os detalhes ficam nos arquivos de decisões (`decisoes-v0.1.md` até C11-11,
`decisoes-v0.2.md` até D2-11, `decisoes-v0.3.md` de D3-1 em diante, a seção "Correção emuNAND", CE-1 em diante, e a
seção "Correção sysNAND", D3-35 a D3-44, a "Prompt 9B", D3-50 a D3-52, a "Prompt U2", D3-60 a D3-66, e a "Prompt U3", D3-80 a D3-86; `decisoes-v0.4.md` de D4-1 em diante; `decisoes-v0.4.1.md`, seção "Prompt F1", D41-20 a D41-25); `decisoes-v0.4.2.md`, seção "Prompt V", D42-1 a D42-3, seção "Prompt 4", D42-10 a D42-13, seção "Prompt N", D42-55 a D42-58, e seção "Prompt F2", D42-20 a D42-26; `decisoes-v0.4.3.md`, seção "Prompt U", D43-1 a D43-8, seção "Prompt T", D43-20 a D43-26, e seção "Prompt F3", D43-40 a D43-46; `decisoes-v0.4.4.md`, seção "Prompt R", D44-1 a D44-5, e seção "Prompt F4", D44-40 a D44-47; e no `PLANO.md`. Decisões antigas: procure com
`grep` (ex.: `grep -n "C9-11" rhpack/docs/decisoes-v0.1.md`), sem ler os arquivos inteiros. O RH-Emu tem o seu em
`rhemu/docs/ESTADO.md`. Última atualização: 02/01/2027 (Prompt F4: a v0.4.4 publicada; `decisoes-v0.4.4.md`, seção "Prompt F4", D44-40 a D44-47; antes, o Prompt R: uma conta só das conquistas, D44-1 a D44-5).

## v0.4.4 publicada (Prompt F4, 02/01/2027): o login das conquistas e o PS2 saindo da tela preta (D44-40 a D44-47)

- **Release:** [v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4), a `latest`, sem pré-release. A **tag `v0.4.4` está no
  commit `18a5541`** ([build 53294719908](https://github.com/Rholow/rhos/actions/runs/53294719908)).
  - O build montou de verdade e a conferência deu 24/24 (D44-44).
  - A bateria do RH-Emu ficou verde no [run 53274498576](https://github.com/Rholow/rhos/actions/runs/53274498576), com o mesmo código:
    PC e Windows, ARM64 pelo qemu, ASan e UBSan e o `rhemu.nro` do Switch.
  - Arquivos: **`RH-Pack-v0.4.4-microSD.zip`**, que é o que o Rholow baixa, e `RH-Pack-v0.4.4.zip`, com 201.461.931 bytes e 312 entradas
    cada, mais os sete do RH Updater.
  - Conferida baixando da release, com 107 conferências certas e 0 falhas (D44-45): as versões; o RH Setup com o passo das conquistas;
    nenhum `nuvem.ini`, `conta.txt`, `fila.json`, capa nem cena; `payload.bin` com `RHBT` e `nyx.bin` iguais aos da v0.4.3; nenhum
    `.nsp` para instalar (só o `hbl.nsp` e os `exefs.nsp` do Atmosphère); nada da lista "nunca no zip".
  - Uma falha minha no caminho, corrigida: o LEIA-ME novo citava o `switch/rhemu/ps2-preso.txt`, que o `conferir.py` não conhecia
    (23/24 no build 53293914575); ele entrou na lista dos arquivos que o console cria depois (D44-43).
  - O `limpeza.yml` apagou a v0.4.3 e a `rhpack-teste` (D44-46): só a `v0.4.4` existe, com 0 artefatos.
- **Cliente do Google:** a chave do cache do `rhemu.nro` continua `-g837e650b96ed` (não `-g0`), e o `rhemu.nro` da release tem o cliente
  embutido, conferido sem ler os valores. O zip não leva `nuvem.ini`: a nuvem entra só pelo QR Code.
- **Versões (D44-41):**
  - mudaram: pack 0.4.4 e RH-Emu **0.4.4** (D-665); o RH Setup **0.4.1** e o RH Launcher **0.3.5** vieram do Prompt R;
  - ficaram iguais: o RH Transfer 0.2.4, o RH Boot e o `rh-uv-ok`, com `payload.bin` e `nyx.bin` byte a byte iguais aos da v0.4.3;
  - a v0.4.4 acima da v0.4.3 e abaixo da v0.5 testada no `logica-pc.sh`.
- **O que entrou, por prompt** (os dois com o "[fim]" no `main`, D44-40):
  - **P1:** o PS2 saindo da tela preta: o Budokai 3 procurava uma tabela do sistema que o RH-Emu não tinha; agora ela existe, e se um
    jogo ficar parado o RH-Emu grava o `ps2-preso.txt` dizendo onde. Provado num programa nosso; **só o jogo diz** se chega à imagem.
  - **R:** o login das conquistas mais claro (o teclado com "Passo 1 de 2"/"Passo 2 de 2", a página "Entrar no RetroAchievements", as
    mensagens em português que ficam, "Digitar pelo celular" com QR e código) e uma conta só: o RH Setup 0.4.1 (passo 5) e o RH
    Launcher 0.3.5 (Ajustes → Conquistas do RH-Emu) abrem a página do RH-Emu e ele volta sozinho.
- **Ficou de fora:** nenhum prompt pronto (D44-47). Ficam para a v0.5: o **Nintendo 3DS**, os **jogos só de DSi** e o resto de
  `rhemu/docs/pendencias.md`, além do RH Steam.
- **Teste no console:** a seção **"Primeiro: o roteiro da v0.4.4"**, no topo do `teste-final.md`, leva uns 40 minutos (D44-42):
  1. pôr a v0.4.4 por cima;
  2. a 6. **o login das conquistas**: sair da conta, entrar pelo teclado, errar a senha de propósito, entrar pelo celular e entrar pelo
     RH Launcher → Ajustes → Conquistas do RH-Emu (e o RH Setup, tela 5, se der tempo);
  7. **o PS2**: o Budokai 3 pela placa, 30 segundos, anotando o que aparece na tela;
  8. **o PSP**: o God of War: Ghost of Sparta pela placa e pelo processador (ainda não testado);
  9. mandar pelo RH Transfer → 4. Pegar do console: o `sdmc:/switch/rhemu/log.txt` (chega como `rhemu-log.txt`) de cada passo
     (`conquistas`, `ps2-placa`, `psp-placa`, `psp-processador`) e, se existir, o `sdmc:/switch/rhemu/ps2-preso.txt` (na lista,
     `comparacao-ps2-preso.txt`; chega como `rhemu-comparacao-ps2-preso.txt`), mais o `rhsetup-log.txt` e, se o RH-Emu fechou, o
     `.log` de `atmosphere/crash_reports`.

## Prompt R (02/01/2027): uma conta só do RetroAchievements no RH-Emu, no RH Setup e no RH Launcher (D44-1 a D44-5)

Na release v0.4.4. **Nada rodou num Switch.** As do RH-Emu: D-645 a D-654.

- **Causa:** o login das conquistas só existia dentro do RH-Emu, confuso (um teclado para tudo, mensagem em inglês, sem dizer que é o
  nome de usuário e não o e-mail), e o RH Setup e o RH Launcher não levavam a ele.
- **O que mudou:**
  - **RH Setup 0.4.1** (D44-1, D44-3): o passo 5, "Conquistas"; A abre o RH-Emu com `--conquistas --voltar rhsetup`, X pula; na volta
    (`--voltou-das-conquistas`) mostra "Conta ligada" ou "Não ligada" olhando só se `switch/rhemu/conquistas/conta.txt` existe;
  - **RH Launcher 0.3.5** (D44-2): Ajustes → "Conquistas do RH-Emu", com `--conquistas --voltar rhlauncher`;
  - no RH-Emu, a página de entrar, as mensagens em português, "Digitar pelo celular" e o `--conquistas` (`rhemu/docs/ESTADO.md`);
  - o `LEIA-ME.txt` do cartão (partes 9, 10 e 12) e a parte 7.0n do `teste-final.md`.
- **Testes:** `logica-pc.sh` e `tela-pc.sh` dos dois apps (D44-4); o ctest do RH-Emu; o `conferir.py` exige o passo das conquistas (D44-5).
- **Actions:** bateria do RH-Emu verde no [53250307798](https://github.com/Rholow/rhos/actions/runs/53250307798) (`fab8dcc`: PC e Windows, ARM64, ASan/UBSan; o `rhemu.nro` do mesmo código compilou no [53237963328](https://github.com/Rholow/rhos/actions/runs/53237963328)); o `build` do pack verde no [53267104580](https://github.com/Rholow/rhos/actions/runs/53267104580) (`bafbc11`, conferência 24/24, a pré-release `rhpack-teste` atualizada). Antes, duas falhas minhas, corrigidas: o `teste_app_conquistas.cpp` não compilava no Windows (D-654) e o `build` não achava "--nuvem --voltar" no `rhsetup.nro` e esperava 23 telas do RH Launcher (D44-5).
- **Falta:** o dono fazer o roteiro da v0.4.4 (passos 2 a 6; parte 7.0n do `teste-final.md`).

## v0.4.3 publicada (Prompt F3, 01/01/2027): o RH Transfer mais rápido, um login só e a lista nova (apagada no Prompt F4, D44-46; D43-40 a D43-46)

- **Release:** [v0.4.3](https://github.com/Rholow/rhos/releases/tag/v0.4.3), a `latest`, sem pré-release. A **tag `v0.4.3` está no
  commit `ed173a7`** ([build 53197312571](https://github.com/Rholow/rhos/actions/runs/53197312571)).
  - O build montou de verdade e a conferência deu 24/24 (D43-44).
  - A bateria do RH-Emu ficou verde no [run 53182210600](https://github.com/Rholow/rhos/actions/runs/53182210600), com o mesmo código.
  - Arquivos: **`RH-Pack-v0.4.3-microSD.zip`**, que é o que o Rholow baixa, e `RH-Pack-v0.4.3.zip`, com 201.380.540 bytes e 312 entradas
    cada, mais os sete do RH Updater.
  - Conferida baixando da release, com 72 conferências certas e 0 falhas (D43-45): as versões; o RH Transfer sem BIOS e sem nuvem; o
    RH Setup sem a página antiga; nenhum `nuvem.ini`, conta, capa nem cena; `payload.bin` com `RHBT` e `nyx.bin` iguais aos da v0.4.2;
    nenhum `.nsp` para instalar; nada proibido.
  - O `limpeza.yml` apagou a v0.4.2 (D43-46): só a `v0.4.3` existe, com 0 artefatos.
- **Cliente do Google:** a chave do cache do `rhemu.nro` continua `-g837e650b96ed` (não `-g0`), e o `rhemu.nro` da release tem o cliente
  embutido, conferido sem ler os valores. O zip não leva `nuvem.ini`: a nuvem entra só pelo QR Code.
- **Versões (D43-41):**
  - mudaram: pack 0.4.3, RH-Emu **0.4.3** (D-615), RH Transfer **0.2.4**, RH Setup **0.4.0** e RH Launcher **0.3.4**;
  - ficaram iguais: o RH Boot e o `rh-uv-ok`, com `payload.bin` e `nyx.bin` byte a byte iguais aos da v0.4.2;
  - a v0.4.3 acima da v0.4.2 e abaixo da v0.5 testada no `logica-pc.sh`.
- **O que entrou, por prompt** (todos com o "[fim]" no `main`, D43-40):
  - **T:** o RH Transfer **0.2.4** mais rápido (recebe e grava ao mesmo tempo, buffers maiores, processador em FastLoad, MB/s e tempo
    que falta na tela e na página) e sem os destinos BIOS e Nuvem. **No teste do PC: 13,7 MB/s antes, 19,7 MB/s depois.**
  - **U:** um login só para a nuvem, o QR do RH-Emu; o RH Setup **0.4.0** e o RH Launcher **0.3.4** abrem o RH-Emu com `--nuvem` e ele
    volta para quem chamou. Saiu a página antiga da nuvem do RH Setup.
  - **L:** na lista do RH-Emu, o jogo escolhido numa faixa clara de ponta a ponta e uma cena do jogo, desfocada e escura, de fundo.
- **Ficou de fora:** nenhum prompt pronto. Ficam para a v0.5: o **Nintendo 3DS**, os **jogos só de DSi** e o resto de
  `rhemu/docs/pendencias.md`, além do RH Steam.
- **Teste no console:** a seção **"Primeiro: o roteiro da v0.4.3"**, no topo do `teste-final.md`, leva umas 2 horas (D43-43):
  1. pôr a v0.4.3 por cima;
  2. a velocidade do RH Transfer: um jogo de 1 GB pelo navegador no Wi-Fi de 5 GHz, anotando os MB/s da tela e do "Concluído";
  3. o Budokai 3 pela placa;
  4. o Budokai 3 pelo processador;
  5. o God of War: Ghost of Sparta;
  6. a lista nova: o jogo marcado e a cena de fundo, no portátil e na TV;
  7. a nuvem com um login só: pelo RH Launcher e pelo RH Setup, e um save enviado;
  8. guardar os arquivos: o `rh-transfer-log.txt` e os MB/s anotados, os `rhemu-log.txt` de cada passo (`ps2-placa`,
     `ps2-processador`, `psp-placa`, `psp-processador`, `lista` e `nuvem`), o `rhsetup-log.txt`, o `rhemu-medidas.txt` e, se algum jogo
     fechou, o `.log` de `atmosphere/crash_reports`.

## Prompt U (01/01/2027): a nuvem com um login só, o QR do RH-Emu, também no RH Setup e no RH Launcher — na release v0.4.3 (D43-1 a D43-8; D43-9 a D43-19 sem uso)

Na release v0.4.3. **Nada rodou num Switch**: o passo novo é a parte **7.0k** do
`teste-final.md` ("novo na v0.4.3"). As decisões do RH-Emu são a D-605 a D-608.

- **O problema:** o Prompt N tirou o ID e a chave do Google só do RH-Emu. A tela "Nuvem do RH-Emu" do RH Setup (e o atalho RH Launcher →
  Ajustes) ainda mostrava um QR para o IP do console, "Cliente do Google: Ainda não configurado" e pedia o ID, a chave ou o `.json`.
- **Agora, um login só:** o do QR do Google do RH-Emu (D-584). O RH-Emu entende **`--nuvem --voltar rhsetup|rhlauncher`**: abre direto na
  tela do QR (ou na página Nuvem, com a conta já ligada), sem a lista, e ao entrar ou apertar B volta para quem chamou pelo
  `envSetNextLoad` (D-605, D-606); pelo Álbum, sem o aviso de memória (D-607).
- **RH Setup 0.4.0** (D43-1 a D43-4): o passo 4 ("Nuvem dos saves: entre com a sua conta do Google pelo QR") abre o RH-Emu com
  `--nuvem --voltar rhsetup`; X pula ("depois: RH-Emu, − → Nuvem, ou RH Launcher → Ajustes"). Na volta (`--voltou-da-nuvem`): com a
  conta, segue para o fim ("Conta ligada"); sem, fica no passo ("Não ligada", A tenta de novo). "Ligada" é só **se o
  `switch/rhemu/nuvem/conta.txt` existe**, nunca o conteúdo. Sem o `rhemu.nro` no cartão, o passo diz isso e deixa pular. **Saíram** a
  `data/nuvem.html`, o `nuvem_srv.c`, a rede, o QR próprio, o código comum do `nuvem.ini`, os campos de ID, chave e `.json`, o
  `testes/nuvem-pc.sh` e o passo dele no `build.yml`. Um `--nuvem` de um RH Launcher antigo vai direto ao RH-Emu.
- **RH Launcher 0.3.4** (D43-5): Ajustes → Nuvem do RH-Emu abre o RH-Emu com `--nuvem --voltar rhlauncher` (não mais o RH Setup).
- **Build e conferência** (D43-6): o `conferir.py` exige o `--nuvem`/`--voltou-da-nuvem` no RH Setup, no RH Launcher e no RH-Emu, e recusa
  no `rhsetup.nro` o `/api/nuvem`, o "nuvem.ini", o "ID do cliente" e os textos do Google, e qualquer `nuvem.html` nos zips. A recusa
  do `nuvem.ini`, das contas e do cliente do Google nos zips, no `meus-arquivos` e nos logs ficou igual.
- **Testes** (D43-7, D-608): RH Setup `logica-pc.sh` 94 conferências (pular, A abre o RH-Emu, voltar com e sem conta, sair da conta,
  sem o RH-Emu, `--nuvem` antigo) e `tela-pc.sh` com as telas novas; RH Launcher `logica-pc.sh` (o argv do RH-Emu); RH-Emu
  `app-nuvem` (os argumentos, a volta, o QR direto e o B, entrar e voltar sozinho, a página Nuvem com a conta e "Sair da conta").
  Os dois `.nro` do pack e o `main.cpp`/`app.cpp` do RH-Emu compilaram aqui com o devkitPro, sem aviso novo.
- **Textos** (D43-8): LEIA-ME partes 9, 10 e 12; `teste-final.md` parte 7.0k e as partes 3, 4, 7g, 10 e a reserva; o do RH-Emu, seção
  "Novo na v0.4.3: a nuvem com um login só".
- **Falta:** o roteiro da parte 7.0k no console (entrar pelo RH Launcher, ver a conta ligada no RH-Emu, sair da conta e ver o RH
  Setup mostrar "Não ligada", entrar pelo RH Setup).

## Prompt T (01/01/2027): RH Transfer 0.2.4 mais rápido e sem BIOS e nuvem — na release v0.4.3 (D43-20 a D43-26; D43-27 a D43-39 sem uso)

Na release v0.4.3. **Nada rodou num Switch**: o passo novo é o da parte 2 do
`teste-final.md` ("novo na v0.4.3").

- **O problema:** 0,9 MB/s no console (1,2 GB em uns 20 minutos). A causa mais provável estava no `servidor.c`: recebia e gravava na
  mesma thread, em blocos de 1 MiB, e a rede parava enquanto o cartão gravava.
- **Teste no PC (`testes/velocidade-pc.sh`):** 300 MB por localhost, cartão de mentira de 25 MB/s, rede limitada a 20 MB/s com o
  buffer de 256 KiB do Switch. **Antes: 13,7 MB/s. Depois: 19,7 MB/s** (a rede não para mais: 0,0 s esperando o cartão). O `build.yml`
  roda os dois modos e falha se o ganho for menor que 1,25 vez.
- **O que mudou:**
  - a linha `envio: medição` no `log.txt`: MB, segundos, MB/s da rede e do cartão e o tempo parado (D43-20);
  - uma thread de gravação com 3 blocos de 4 MiB que se revezam (12 MiB, nunca o arquivo inteiro); o servidor no núcleo 1 e a
    gravação no 2. Continuam: a conferência do tamanho, o parcial apagado, as partes do FAT32 e o "Pegar do console" (D43-21);
  - buffers de TCP numa escada (até 4 MiB na recepção e no envio, `sb_efficiency` 12), pulando o que não cabe na memória e recuando se
    o Switch recusar; o Wi-Fi com prioridade (`OptimizedForWlan`) (D43-22);
  - o processador em FastLoad durante a transferência, e o console sem dormir nem apagar a tela, também no "Pegar do console" (D43-23);
  - MB/s ao vivo (últimos ~3 s) e o "falta" na tela e na página, e a média no "Concluído" (D43-24);
  - saíram os destinos "BIOS do RH-Emu" e "Nuvem do RH-Emu": a BIOS vai direto no cartão em `switch/rhemu/bios/`, e o RH-Emu traz o
    cliente do Google embutido. O "Pegar do console" continua sem mandar `bios/` nem `nuvem/` (D43-25);
  - LEIA-ME, `teste-final.md` e `rhtransfer-notas.md` (seção 6); RH Transfer **0.2.4** (D43-26).
- **Falta:** o Rholow manda um jogo de 1 GB pelo navegador no Wi-Fi de 5 GHz e anota os MB/s da tela e do "Concluído", e guarda o
  `rh-transfer-log.txt` (as linhas `rede: configuração`, `processador`, `núcleo` e `medição`). Se a configuração "grande" for recusada
  ou a medição mostrar o cartão como limite, o próximo passo sai desses números.

## v0.4.2 publicada (Prompt F2, 01/01/2027): o RH-Emu, parte 12 (apagada no Prompt F3, D43-46; D42-20 a D42-26)

- **Release:** [v0.4.2](https://github.com/Rholow/rhos/releases/tag/v0.4.2), a `latest`, sem pré-release. A **tag `v0.4.2` está no
  commit `cb832db`** ([build 53151045499](https://github.com/Rholow/rhos/actions/runs/53151045499)).
  - O build montou de verdade e a conferência deu 24/24.
  - A bateria do RH-Emu ficou verde no [run 53132778848](https://github.com/Rholow/rhos/actions/runs/53132778848), com o mesmo código.
  - Arquivos: **`RH-Pack-v0.4.2-microSD.zip`**, que é o que o Rholow baixa, e `RH-Pack-v0.4.2.zip`, com 201.405.323 bytes e 312 entradas
    cada, mais os sete do RH Updater.
  - Conferida baixando da release, com 0 falhas (D42-25).
  - O `limpeza.yml` apagou a v0.4.1 (D42-26): só a `v0.4.2` existe, com 0 artefatos.
- **Cliente do Google: os secrets chegaram.** O dono gravou `RHEMU_GOOGLE_ID` e `RHEMU_GOOGLE_SEGREDO` e pôs o app em "Em produção"
  (P-21, os dois passos feitos).
  - A chave do cache do `rhemu.nro` deixou de ser `-g0` e passou a `-g837e650b96ed`.
  - O `rhemu.nro` da release é o desse build, com o cliente embutido, conferido sem ler os valores (D42-24).
  - O zip não leva `nuvem.ini`. A nuvem entra só pelo QR Code.
- **Versões (D42-21):**
  - mudaram: pack 0.4.2, RH-Emu **0.4.2**, RH Launcher **0.3.3** (não apaga capas, trapaças e patches) e RH Transfer **0.2.3** (recusa
    apagar capa);
  - ficaram iguais: RH Setup 0.3.0; o RH Boot e o `rh-uv-ok`, com `payload.bin` e `nyx.bin` byte a byte iguais aos da v0.4.1;
  - versões de três partes (0.4.1 < 0.4.2 < 0.5) testadas no `logica-pc.sh`.
- **O que entrou, por prompt** (todos com o "[fim]" no `main`, D42-20):
  - **5:** o vídeo do Saturn, do Dreamcast, do DS e do PSP noutra thread.
  - **6:** o N64 (RSP traduzido, RDP noutra thread), o Game Boy e o Game Boy Color mais rápidos, e o SA-1 e o SuperFX traduzidos.
  - **PS2:** o PS2 mais rápido, com o GS refeito e noutra thread e as esperas puladas.
  - **V:** a lista nova com capas e a letra Inter; `capas/` só com o LEIA-ME e a licença OFL.
  - **Correção PS2 e PSP:** a leitura da placa no PS2, a partida do Budokai 3, as esperas do PSP e o log gravado na hora.
  - **N:** a nuvem só com o QR Code, a página Arquivos na nuvem e "Sair da conta".
  - **O:** os modos Exato, Equilibrado e Rápido, a página Otimizações e a lista por jogo.
  - **4:** dois jogadores, vibração, trapaças e patches de fã; `cheats/` e `patches/` só com o LEIA-ME.
- **Ficou de fora:** nenhum prompt pronto. Ficam para a v0.5: o **Nintendo 3DS**, os **jogos só de DSi** e o resto de
  `rhemu/docs/pendencias.md` (Transfer Pak, Wi-Fi e microfone do DS, o Prompt 3, a medida do pulo no PS1, no N64 e no Dreamcast e a lista
  do que o Rápido quebra), além do RH Steam.
- **Velocidade estimada no Switch** (ms por quadro a 1785 MHz, pelo processador, Exato / Equilibrado; `rhemu/docs/desempenho.md`, "v0.4.1
  → v0.4.2"). Um quadro a 60 FPS tem 16,7 ms.

  | Console | Exato | Equilibrado | Na v0.4.1 |
  |---|---|---|---|
  | NES | 3,4 | 2,4 | 3,4 |
  | Game Boy | 1,7 | 1,4 | 5,5 |
  | Game Boy Color | 2,6 | 2,2 | 12,4 |
  | GBA | 2,4 | 0,8 | 2,4 |
  | Master System | 1,6 | 0,7 | 1,6 |
  | Mega Drive | 3,2 | 2,7 | 3,2 |
  | SNES | 8,4 | 8,0 | 8,4 |
  | SNES com SuperFX | 9,3 | 9,2 | 16,1 |
  | PlayStation | 9,0 | 9,0 (6,0 no Rápido) | 8,9 |
  | PS2 (Teste de velocidade) | 6,0 | 6,0 | 30,6 |
  | PS2 (carga de jogo) | 39,0 | 10,4 | 277,8 |
  | PSP | 11,4 | 3,0 | 20,5 |
  | Nintendo 64 | 22,0 | 22,0 (pela placa no Switch) | 29,5 |
  | Nintendo DS | 7,8 | 7,6 (5,4 no Rápido) | 11,9 |
  | Dreamcast | 3,3 | 3,3 | 3,5 |
  | Saturn | 45,7 | 11,7 | 49,8 |
- **Teste no console:** a seção **"Primeiro: o roteiro da v0.4.2"**, no topo do `teste-final.md`, leva umas 3 horas:
  1. pôr a v0.4.2 por cima;
  2. o Teste de velocidade, no portátil e na TV;
  3. o Budokai 3 pela placa;
  4. o Budokai 3 pelo processador;
  5. o God of War: Ghost of Sparta;
  6. a lista nova com capas;
  7. o som;
  8. os outros consoles mais rápidos;
  9. as Otimizações;
  10. dois jogadores, vibração, trapaças e patches;
  11. a nuvem só com o QR;
  12. guardar os arquivos: `rhemu-teste-velocidade.txt`, `rhemu-medidas.txt`, o `rhemu-log.txt` de cada passo, `rhemu-teste-som.txt` e
      `.wav`, e os `.log` do `crash_reports`.

## Prompt 4 (01/01/2027): 2 jogadores, vibração, trapaças e patches no RH-Emu — na release v0.4.2 (D42-10 a D42-13)

- **`switch/rhemu/cheats/` e `switch/rhemu/patches/`** vão nos dois zips só com um `LEIA-ME.txt` (o que pôr lá e onde ligar); nenhum
  `.cht` nem patch de fã entra: o "nunca no zip" ganhou "trapaças e patches de fã", e o `meus-arquivos` recusa as duas pastas (D42-10).
- **O RH Updater e o RH Transfer não apagam `cheats/` nem `patches/`** (D42-11), como as capas.
- **`rhemu.ini`:** `vibracao=normal`, `joycon_lado=girar`, `trapacas=1`, `patches=1`, da fonte única `rhemu/config/rhemu.ini` (D42-12).
- O `conferir.py` confere tudo isso nos dois zips (item "Trapaças e patches do RH-Emu"). LEIA-ME parte 12 e `teste-final.md` parte
  **7.0i** (dois controles, vibração num jogo de PS1 ou N64, uma trapaça, uma tradução de fã).
- **DBI (PT-BR) trocado na origem pelo autor** (v0.0.127): aceito pelo `consulta.yml`, só o `translation_ptbr.bin` mudou (D42-13).
- **Pack:** o "Montar e conferir o pack" do `0f57a36` rodou de verdade e passou, 24/24 itens, com o item novo "Trapaças e patches
  do RH-Emu (dois zips)" ([run 53124858719](https://github.com/Rholow/rhos/actions/runs/53124858719)); o push só atualizou a
  pré-release `rhpack-teste`.
- A versão continua **0.4.1**; nenhuma release foi publicada. D42-14 a D42-19 ficaram sem uso.

## Prompt N (31/12/2026): a nuvem do RH-Emu só com o QR Code — na release v0.4.2 (D42-55 a D42-58)

- **Os dois secrets do cliente do Google** (`RHEMU_GOOGLE_ID`, `RHEMU_GOOGLE_SEGREDO`) vão só ao passo que compila o `rhemu.nro`
  e aos que calculam a chave do cache (`build.yml`, `rhemu.yml`, `limpeza.yml`); o GitHub os mascara (D42-55). O `rhemu.nro` leva o
  cliente embaralhado, e a regra "cliente do Google nunca no zip" do `build.py` e do `conferir.py` continua igual (D42-56).
- **Gravados pelo dono em 01/01/2027 (D42-24):** a sessão não tem permissão de secrets, e os passos do dono (os dois secrets e "Publicar
  app" no Google Cloud) estão na P-21 de `rhemu/docs/pendencias.md` (D42-58), agora marcados como feitos. A v0.4.2 é a primeira com o
  cliente embutido.
- **Textos (D42-57):** LEIA-ME partes 9 e 12 (é só escanear o QR; o `nuvem.ini` virou opcional), `teste-final.md` parte **7.0g**
  (entrar pelo QR, enviar um save, apagar do cartão, baixar de volta, sair da conta). O RH Setup e o RH Transfer não mudaram.
- A versão continua **0.4.1**; nenhuma release foi publicada.

## Prompt V (31/12/2026): o visual novo do RH-Emu no pack — na release v0.4.2 (D42-1 a D42-3)

- **`switch/rhemu/capas/`** vai nos dois zips só com um `LEIA-ME.txt` (como pôr a sua imagem). Nenhuma capa entra em zip
  nenhum: o "nunca no zip" ganhou "capas de jogos", e o `meus-arquivos` as recusa (D42-1).
- **A licença da letra do RH-Emu** (Inter 4.1, SIL OFL 1.1) vai como `rhpack/licencas/Inter-OFL-1.1.txt`, tirada do
  `rhemu/third_party/inter`, e está citada no CREDITOS.txt e no `RH-Emu-avisos.txt`, junto com o stb (D42-2).
- **O RH Updater e o RH Transfer não apagam `capas/`** (D42-3): `regras_do_dono` no RH Updater, recusa no `gravar_apagar`
  do RH Transfer.
- O `conferir.py` confere tudo isso nos dois zips (o item "Capas do RH-Emu e a licença da fonte"). A parte 12 do LEIA-ME e a 7.0f
  do `teste-final.md` explicam o visual novo e as capas.
- Montado e conferido de verdade no [run 53042358551](https://github.com/Rholow/rhos/actions/runs/53042358551) (`253e7c7`): 23 de 23,
  310 entradas em cada zip. O primeiro (run 53041603330) parou porque o item "RH-Emu" ainda não aceitava o `capas/LEIA-ME.txt`.
- A versão continua **0.4.1**; nenhuma release foi publicada (só a pré-release `rhpack-teste`, que todo push no main atualiza).

## v0.4.1 publicada (Prompt F1, 30/12/2026): só as correções (apagada no Prompt F2, D42-26)

- **Release:** [v0.4.1](https://github.com/Rholow/rhos/releases/tag/v0.4.1), a `latest`, sem pré-release. A **tag `v0.4.1` está no
  commit `b82cc3b`** ([build 52854323223](https://github.com/Rholow/rhos/actions/runs/52854323223)): montagem de verdade,
  conferência 22/22 e a bateria do RH-Emu verde no
  [run 52831716414](https://github.com/Rholow/rhos/actions/runs/52831716414), com o mesmo código.
  - Arquivos: **`RH-Pack-v0.4.1-microSD.zip`**, que é o que o Rholow baixa, e `RH-Pack-v0.4.1.zip`, com 199.538.014 bytes e 308
    entradas cada, mais os sete do RH Updater.
  - Conferida baixando da release, com 0 falhas (D41-24).
  - O `limpeza.yml` apagou a v0.4 (D41-25): só a `v0.4.1` existe, com 0 artefatos.
- **Versões (D41-21):**
  - mudaram: pack 0.4.1, RH-Emu **0.4.1** e RH Transfer **0.2.2** (o "Pegar do console" leva o `teste-som.txt` e o `teste-som.wav`);
  - ficaram iguais: RH Launcher 0.3.2 e RH Setup 0.3.0; o RH Boot e o `rh-uv-ok`, com `payload.bin` e `nyx.bin` byte a byte iguais
    aos da v0.4.
  - Três partes na versão funcionam em todo lugar, com 0.4 < 0.4.1 < 0.5, testado no `logica-pc.sh`.
- **O que entrou:**
  - o **Prompt S**: som sem ruído em todos os consoles, Teste de som, jogo pesado que estica o som em vez de picotar, e jogos
    europeus a 50 quadros (D-535 a D-542);
  - o **Prompt PS2 Correção**: PS2 com imagem, a tela preta do Budokai 3 e o log que diz onde parou (D-435 a D-440);
  - o DBI (PT-BR) 921 que o autor trocou na origem (D41-22).
- **Fica para a v0.5:** os Prompts **5, 6, PS2 de velocidade, V, O e 4**, e o que já estava previsto: o Prompt 3, layout novo,
  capas, 3DS e DSi (D41-20).
- **Teste no console:** a seção **"Primeiro: o roteiro curto da v0.4.1"**, no topo do `teste-final.md`, leva uns 40 minutos:
  1. pôr a v0.4.1 por cima;
  2. abrir o Budokai 3 pela placa e guardar o `rhemu-log.txt`;
  3. abrir o Budokai 3 pelo processador e guardar o log;
  4. rodar o Teste de som;
  5. jogar um jogo de NES, um de SNES e um de GBA, no portátil e na TV;
  6. guardar os dois logs do Budokai 3, o `rhemu-log.txt`, o `rhemu-teste-som.txt` e o `rhemu-teste-som.wav` (D41-23).
  Depois, o resto do `teste-final.md`.

## Prompt S do RH-Emu (30/12/2026): som sem ruído — na release v0.4.1

- A causa do ruído em todos os consoles foi achada e corrigida (`rhemu/docs/ESTADO.md`, D-535 a D-542). **A release v0.4 ainda tem o ruído.**
- No pack: o "Pegar do console" do RH Transfer leva também o `teste-som.txt` e o `teste-som.wav`; o `conferir.py` aceita os dois; LEIA-ME
  partes 11 e 12; `teste-final.md`, parte **7.0b** (novo na v0.4.1). Publicado na v0.4.1 (D41-24).

## v0.4 publicada (Prompt 7, 26/12/2026): a Parte 1 (apagada no Prompt F1, D41-25)

- **Release:** [v0.4](https://github.com/Rholow/rhos/releases/tag/v0.4), a `latest`, sem pré-release; **tag `v0.4` no commit
  `3139ba5`** ([build 51955216329](https://github.com/Rholow/rhos/actions/runs/51955216329): montagem de verdade, conferência
  22/22, testes do RH-Emu verdes no próprio build). Arquivos: **`RH-Pack-v0.4-microSD.zip`** (o que o Rholow baixa) e
  `RH-Pack-v0.4.zip`, 199.447.867 bytes cada, e os sete do RH Updater (`RH-Boot.zip`, `RH-Launcher.nro`, `rh-transfer.nro`,
  `rhsetup.nro`, `rhemu.nro`, `hoc.kip`, `rh-aprovados.ini`). Conferida baixando da release, 0 falhas (D4-44). A v0.3 foi
  apagada pelo `limpeza.yml` (D4-45): só a `v0.4` existe, 0 artefatos.
- **Versões:** pack 0.4, RH-Emu **0.4.0**, RH Transfer **0.2.1** (o único app do pack que mudou de código); RH Launcher 0.3.2, RH
  Setup 0.3.0, RH Boot e `rh-uv-ok` iguais aos da v0.3 (`payload.bin` e `nyx.bin` byte a byte) (D4-41).
- **O que entrou, por prompt:** **Prompt 1** — fechar pelo HOME salva, clock sempre devolvido, foco e sono, gravação segura,
  `medidas.txt` e Teste de velocidade; o RH Transfer pega os dois arquivos (D-230 a D-241, D4-1 a D4-3). **Prompt 2** — laços de
  espera pulados e gerador ARM64 mais enxuto: Dreamcast −78%, N64 −46%, DS −10% (D-245 a D-258). **Correção RH-Emu** — nenhum
  núcleo recusa jogo, o erro da placa no PS2 não fecha o app (Budokai 3), PSP comercial criptografado e saves como no PSP, PS1 sem
  BIOS (OpenBIOS), formatos novos (`.zip`, `.7z`, `.m3u`, `.pbp`, `.zso`, `.cdi`), voltar no tempo e troca de disco em todos,
  chips do SNES, mappers do NES, o PS2 pelo processador 76% mais leve; GPL 3.0 nos zips (D-370 a D-395, D4-75 a D4-78).
  **Prompt 7** — versões, medição v0.3 → v0.4 (`rhemu/docs/desempenho.md`), LEIA-ME e roteiro único (D4-40 a D4-45, D-330 a D-332).
- **Fica para a v0.5:** os Prompts **O** (otimizações, com os modos Exato, Equilibrado e Rápido) e **4** (até 4 jogadores, vibração,
  trapaças e patches), e os Prompts **3, 5 e 6**; layout novo, capas; Nintendo 3DS e os jogos só de DSi (D4-40).
- **Teste no console:** `teste-final.md`, de cima para baixo; o novo da v0.4 é a **parte 7.0**, logo ao abrir o RH-Emu: Teste de
  velocidade (portátil e TV), Budokai 3 (placa e processador, com os dois logs baixados na hora), um `.cso` de PSP, PS1 sem BIOS e
  fechar pelo HOME, discos, o que antes era recusado, os mais leves, voltar no tempo e Álbum. Guardar para o Claude ler:
  `rhemu-teste-velocidade.txt`, `rhemu-medidas.txt`, `rhemu-log.txt` (e os do Budokai 3), mais o que a parte 10 pede.

## Prompt Correção RH-Emu (26/12/2026; na release v0.4)

- RH-Emu: nenhum núcleo recusa mais um jogo por escolha nossa, o erro da placa no PS2 não fecha o app, PSP comercial, PS1 sem BIOS,
  formatos novos, troca de disco, chips do SNES e o resto (`rhemu/docs/ESTADO.md`, D-370 a D-395).
- Pack: a **GPL 3.0** do RH-Emu nos dois zips, conferida (D4-75); o `rhemu.ini` do pack vem de `rhemu/config/rhemu.ini`, conferido igual
  ao de dentro do `.nro` (D4-76); formatos novos no LEIA-ME e no RH Transfer e o 3DS para a v0.5 (D4-77); a conferência aceita os dois
  arquivos de medida que o RH-Emu cria (D4-78). LEIA-ME parte 12 e `teste-final.md` parte 9c (novo na v0.4).
- CI verde no `main`: [`rhemu.yml`](https://github.com/Rholow/rhos/actions/runs/51921775491) (PC, ARM64, Windows, Switch e ASan) e
  [`build.yml`](https://github.com/Rholow/rhos/actions/runs/51930576147), que montou e conferiu o pack. Um run verde do `build.yml` pode
  ter **pulado** a montagem: olhe o job "Montar e conferir o pack".

## v0.4, Prompt 1 (25/12/2026; na release v0.4)

- RH-Emu: fechar pelo HOME salva, clock sempre devolvido, foco e sono, gravação segura no Switch, applet com limite
  por console, `medidas.txt` e **Teste de velocidade** (`rhemu/docs/ESTADO.md`, D-230 a D-241).
- Pack (D4-1 a D4-3): o "Pegar do console" do RH Transfer leva o `medidas.txt` e o `teste-velocidade.txt`; LEIA-ME
  partes 11 e 12; `teste-final.md` parte 9b (novo na v0.4).

## Versão publicada

- **v0.4.4**, publicada no Prompt F4 (D44-44), tag no `18a5541`: resumo na seção do topo.
- **v0.4.3** (apagada no Prompt F4, D44-46), publicada no Prompt F3 (D43-44), tag no `ed173a7`.
- **v0.4.2** (apagada no Prompt F3, D43-46), publicada no Prompt F2 (D42-25), tag no `cb832db`.
- **v0.4.1** (apagada no Prompt F2, D42-26), publicada no Prompt F1 (D41-24), tag no `b82cc3b`.
- **v0.4** (apagada no Prompt F1, D41-25), publicada no Prompt 7 (D4-44), tag no `3139ba5`. Abaixo, o que veio até a v0.3.
- **v0.3** (apagada no Prompt 7, D4-45), publicada em 25/12/2026 e republicada no Prompt U3 (D3-86): [release](https://github.com/Rholow/rhos/releases/tag/v0.3),
  tag `v0.3` no commit `f938e48` ([run 51834120046](https://github.com/Rholow/rhos/actions/runs/51834120046), conferência 22/22).
  Arquivos: `RH-Pack-v0.3-microSD.zip` (o que o Rholow baixa) e `RH-Pack-v0.3.zip`, 198.329.028 bytes cada (307
  entradas, com o código-fonte do RH Boot em `rhpack/fonte/`, D3-26), e os sete do RH Updater (`RH-Boot.zip`,
  `RH-Launcher.nro`, `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip`, `rh-aprovados.ini`). Tem o Prompt U1
  (RH-Emu: botões e filtros), o U2 (undervolt direto, sem `.nsp`) e o U3. Limpeza feita (só a `v0.3`, 0 artefatos).
- **Prompt U3 (D3-80 a D3-86), na release.** **Apps de mods** (GameBanana, feitos por fãs, só na emuNAND):
  **SimpleModDownloader 2.3.0** (`PoloNX/SimpleModDownloader`, GPLv3) em `switch/SimpleModDownloader/SimpleModDownloader.nro`,
  "Baixar mods e traduções" no RH Launcher; **SimpleModManager 2.1.4** (`nadrino/SimpleModManager`, GPLv3) em
  `switch/SimpleModManager.nro` (o caminho do README e o que o downloader procura), "Gerenciar mods". O downloader
  grava em `mods/<jogo>/<mod>/`, o manager lê de lá e instala em `atmosphere/contents/<id do jogo>/`. Os dois no RH
  Updater (repositório original) e com as cópias em `switch/MeusApps/` (19 cópias). **Temas:** o NXThemes Installer
  original (`nxt-3.0.2`) já instala vários de uma vez (argumento `installtheme=a,b,...` e seleção múltipla com Y),
  então **não virou versão do pack** (D3-83); o **RH Setup 0.3.0** tem na tela 1 a primeira opção, marcada,
  **"Instalar todos os temas (TOTK Pattern)"**: manda os 5 de `themes/` ao NXThemes de uma vez e, na volta, conta
  quantos entraram pela firma dos arquivos de cada tela (D3-84), avisa qual falhou e segue. Workflow novo, só manual,
  `consulta.yml` (releases de terceiros pela API, D3-80). Passos para o console: `teste-final.md`, partes 3, 3b e 6,
  "(novo na v0.3)".
- **Prompt U2 (D3-60 a D3-66), na release desde o Prompt U3.** Undervolt (RH Boot,
  Avançado > Undervolt): Padrão e Níveis 1 a 5 todos liberados, escolha direta grava na hora; aviso "Este nível não
  foi testado neste console..." num nível acima do último testado; proteção: com um nível novo o autoboot fica
  desligado e o RH Boot conta os boots no `rhpack/undervolt.ini` (`novo`, `tentativas`); sem o sinal
  `rhpack/uv-ok.txt` em dois boots seguidos, volta sozinho para o último nível que funcionou e avisa "O nível X não
  ficou estável e foi desfeito."; o sinal vem do sysmodule novo **`rh-uv-ok`** (`rhpack/apps/rhuvok`,
  `atmosphere/contents/4200000000525548`, só na emuNAND, grava 60 s depois de iniciar e encerra); VOL- ao ligar e
  **Y Voltar o undervolt para Padrão** na tela inicial; "Testar estabilidade" (Y na lista) continua. **Zips sem
  `.nsp` para instalar:** os 5 forwarders e a pasta `rhpack/instalar/` saíram; ficam só o `atmosphere/hbl.nsp` e os
  `exefs.nsp` dos sysmodules (ExeFS do Atmosphère, sem `.nca`). Saíram o `forwarders.yml`, o job Forwarders e os
  scripts deles; **o segredo `PROD_KEYS` não é mais usado e o Rholow pode apagá-lo** (Settings > Secrets and
  variables > Actions). `conferir.py`: "Nenhum .nsp para instalar (dois zips)" e "Sysmodule rh-uv-ok do undervolt
  (dois zips)". `payload.bin` 114.360 bytes no CI (11.936 livres; o bootloader não mudou). Passos para o console:
  `teste-final.md`, partes 0, 1 e 9, "(novo na v0.3)".
- **Prompt 9B (D3-50 a D3-52):** o RH-Emu rápido e com som limpo (`rhemu/docs/desempenho.md`: SNES 36,5 → 8,4 ms, GB
  25,6 → 5,5, GBC 58,2 → 12,4, GBA 3,6 → 2,4, estimados no Switch a 1785 MHz); `rhemu.ini` do pack com
  `so_dock_ou_carregando=0` e `overclock=1`; LEIA-ME parte 12 e `teste-final.md` passo 7b2.
- **Correção sysNAND (D3-35 a D3-44), na release v0.3 desde o Prompt 9B.**
  Último build verde: [run 51787728409](https://github.com/Rholow/rhos/actions/runs/51787728409) (`631b443`, 21/21).
  (corrigido na v0.3) **NAND original:** a `[NAND original]` do `hekate_ipl.ini` é conferida (lista branca: só
  `pkg3`, `stock=1`, `emummc_force_disable=1`) e regravada só nessa seção ao abrir o RH Boot (o antigo em
  `bootloader/hekate_ipl-anterior.ini`); o autoboot não inicia uma diferente; trava de escrita na eMMC no
  `bdk/storage/sdmmc.c`/`emmc.c`, ligada no payload e no Nyx (só o Nyx original desliga), com a linha "escrita na NAND
  original bloqueada" no log. No Mariko o stock usa o Exosphère como monitor (`HOS_MARIKO_STOCK_SECMON` desligado no
  hekate; fica assim até um teste no console). **emuNAND:** `nintendo_path` sempre `<path>/Nintendo` (o RH Boot
  confere e regrava; o `secmon_exo.c` e o `hos.c` nunca usam a `Nintendo/` da raiz; sem `path`, não inicia); hosts com
  o IP do teste de conexão do guia (`95.216.149.205`) e mais 13 domínios; relatórios de erro desligados
  (`[eupld] upload_enabled`). **Jogos:** caixa "Copiar também os jogos instalados no microSD" no Criar e Avançado >
  Copiar jogos do microSD para a emuNAND (a origem só é lida). Testes: `menu-pc.sh` com 37 casos + o mutante sem a
  trava, a eMMC falsa que reprova qualquer escrita e o hash da `Nintendo/` da raiz em todos; `conferir.py` com a
  `[NAND original]`, os hosts e o `system_settings.ini` nos dois zips. Passos para o console: `teste-final.md`,
  parte 1, "(corrigido na v0.3)".
- **Prompt 8B (D3-32 a D3-34):** `switch/MeusApps/` nos dois zips com uma cópia, igual byte a byte, de cada um dos 17
  `.nro` do pack: `RH-Launcher.nro`, `RH-Emu.nro`, `RH-Transfer.nro`, `RH-Setup.nro`, `GeForce-NOW.nro`,
  `Xbox-Cloud-Gaming.nro`, `Moonlight.nro`, `DBI.nro`, `JKSV.nro`, `Homebrew-App-Store.nro`, `NXThemes-Installer.nro`,
  `PortNX.nro`, `SysDVR-Config.nro`, `Ultrahand-Reload.nro`, `Daybreak.nro`, `Haze.nro`, `Reboot-to-Payload.nro`, e um
  `LEIA-ME.txt` com o original de cada um. Lista única no `rhpack/apps/rhlauncher/source/meusapps.h` (o `build.py` lê
  de lá e para se um `.nro` do pack ficar sem cópia). O RH Updater troca a cópia ao instalar; o RH Launcher 0.3.2
  confere todas ao abrir (tamanho e data, depois o conteúdo; numa thread, depois que a lista aparece), troca a
  diferente ou faltando e anota no `log.txt`; não lista a pasta; nunca apaga o que o dono puser lá. Passo para o
  console: `teste-final.md`, parte 4, três passos "(novo na v0.3)".
- **Prompt 8 (D3-29 a D3-31):** `override_config.ini` com `override_any_app=true` e `override_any_app_key=R`: segure R
  ao abrir qualquer jogo para abrir o RH Launcher com a memória cheia; abrir o Álbum abre o RH Launcher em modo applet;
  segurando R no Álbum, abre o Álbum de verdade. O RH Setup ("App fixo") mantém as duas linhas e não duplica o Álbum;
  o RH Updater nunca troca um `override_config.ini` que já existe (`preservar=atmosphere/config/*`); a conferência
  exige as duas linhas nos dois zips. Passo para o console: `teste-final.md`, parte 3, "(corrigido na v0.3)".
- Não existe mais v0.3, v0.2 nem v0.1, nem a pré-release `rhpack-teste` (apagadas pelo `limpeza.yml`, D3-25, D3-28, D3-31, D3-34 e D4-45); 0 artefatos.
- Versões: RH Boot do pack v0.3 (hekate 6.5.6 + Correção emuNAND + Correção sysNAND; `payload.bin` 114.360 bytes no
  CI da Correção sysNAND, **11.936 bytes livres** até o limite de 126.296; na release v0.3 ainda 111.808), RH Launcher 0.3.2, RH Transfer 0.2.1, RH Setup 0.3.0, RH-Emu 0.4.0 (v0.4; o RH Boot não mudou);
  terceiros novos do U3: SimpleModDownloader 2.3.0 e SimpleModManager 2.1.4.
- `rhpack/packages.json` e `version.json` em `"versao": "0.4"`. Um push no `main` que mude o pack recria a pré-release
  `rhpack-teste` (zips `RH-Pack-v0.4*.zip`); a v0.5 sobe a versão só no prompt que publica.

## O que existe e onde fica

| O quê | Onde |
|---|---|
| RH Boot (hekate 6.5.6 com menu próprio, emuNAND, Desligar, trava de escrita na NAND original, cópia dos jogos, undervolt direto com proteção) | `rhpack/apps/rhboot` (sai `payload.bin` e `nyx.bin`) |
| Sysmodule `rh-uv-ok` (sinal "chegou ao menu" do undervolt, só na emuNAND, D3-62) | `rhpack/apps/rhuvok` (sai `atmosphere/contents/4200000000525548/exefs.nsp`) |
| RH Launcher 0.3.5 (menu de apps, RH Updater, aba Ajustes com o Relatório do teste, a Nuvem do RH-Emu e as Conquistas do RH-Emu pelo RH-Emu, cópias em `switch/MeusApps/`, D3-15, D3-19, D3-32, D43-5 e D44-2) | `rhpack/apps/rhlauncher` (sai `hbmenu.nro`) |
| RH Transfer 0.2.4 (enviar pelo navegador; Jogos e o resto do cartão, com a BIOS direto em `switch/rhemu/bios/`; MB/s ao vivo; Pegar do console, D3-12 a D3-14, D3-18 e D43-20 a D43-26) | `rhpack/apps/rhtransfer` |
| RH Setup 0.4.1 (primeira configuração: tema com "Instalar todos os temas", perfil, app fixo, a nuvem dos saves pelo QR do RH-Emu e a conta das conquistas pelo RH-Emu, D3-84, D43-1 e D44-1) | `rhpack/apps/rhsetup` |
| Código comum dos apps (o `nuvem.ini`: ler e conferir; hoje só o relatório do RH Launcher usa) | `rhpack/apps/comum` |
| RH-Emu 0.4.3 | `rhemu/` (ver `rhemu/docs/ESTADO.md`) |
| Montagem do zip | `rhpack/build.py`; lista de componentes em `rhpack/packages.json` |
| Arquivos fixos por cima do pack | `rhpack/sd-overlay/`; os do dono em `rhpack/meus-arquivos/` (só no `-microSD.zip`) |
| Terceiros fixados por SHA-256 | `rhpack/terceiros.lock`: `itens` (21 releases do GitHub: Hekate, Atmosphère, Horizon OC, Ultrahand, nx-ovlloader, DBI PT-BR e config, MissionControl, NXThemes Installer, SimpleModDownloader, SimpleModManager, sys-ftpd-light, Homebrew App Store, PortNX, JKSV, sys-con, SysDVR, Status Monitor, OpenNOW, green-nx, Moonlight-Switch), `ferramentas` (nx-hbloader, hactool), `imagens` (devkita64, devkitarm), `temas` (5 do Themezer) |
| Créditos e licenças | `rhpack/licencas/` (a do FFmpeg do RH-Emu sai do `rhemu/third_party/ffmpeg-atrac`, D3-20) |
| Ferramentas do build | `rhpack/tools/`: `terceiros.py`, `conferir.py` (conferência do pack), `decidir.py` (o que o build faz), `consoles.py`, `patch_hoc_kip.py`; testes em `rhpack/tools/testes/*_teste.py` |
| Scripts da raiz | `tools/compilar.sh`, `tools/chaves-cache.sh` (chaves do cache), `tools/preparar-nuvem.sh`, `tools/preparar-testes.sh`, `tools/testar-rhemu.sh` |
| Teste no console (único, v0.4.2) | `rhpack/docs/teste-final.md` (detalhe em `testes.md` e `rhemu/docs/teste-final.md`) |
| Caminho tudo no GitHub | `rhpack/docs/tudo-no-github.md` |

### Workflows (`.github/workflows`)

- **build.yml** — compila o que mudou (o resto vem do cache), monta, confere (`conferir.py`, 21 itens, logs sem chave, nuvem.ini e cliente do Google fora dos zips)
  e publica: push no `main` que mude o pack → pré-release `rhpack-teste`; tag `v*` ou Run workflow com `versao` →
  release. Também roda quando o RH-Emu termina verde. **Um build por commit** (D3-6): no push e no fim do RH-Emu, não
  monta se o RH-Emu do código ainda roda (ele chama o build quando terminar) ou se um build mais velho do mesmo commit já
  montou; o Run workflow sempre monta. Sem concurrency por job; só o Publicar tem grupo (`rhpack-publicar`).
- **consulta.yml** — só manual (D3-80): lista as releases de repositórios de terceiros pela API e, se pedido, roda o
  `terceiros.py fixar` e mostra o `terceiros.lock` novo no log (a nuvem do Claude não alcança a API do GitHub de fora).
- **forwarders.yml** — apagado no Prompt U2 (D3-64): o pack não leva `.nsp` para instalar e nenhum workflow usa o
  segredo `PROD_KEYS`.
- **rhemu.yml** — compila e testa o RH-Emu (PC, ARM64 pelo qemu, Windows e Switch).
- **limpeza.yml** — só manual: apaga versões antigas, artefatos e caches velhos (D2-11).

## Consoles do RH-Emu (lidos do `rhemu/consoles.json`)

- **Prontos (15):** NES, Super Nintendo, Game Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega
  Drive, PlayStation, PlayStation 2, PSP, Nintendo 64, Nintendo DS, Dreamcast e Saturn.
- **(em breve) (1):** Nintendo 3DS, na v0.5.

## Pendências abertas

- **T-1** — Nada foi testado num console: o Rholow faz o teste único com `teste-final.md` (v0.4.2, o roteiro do topo primeiro) e manda a lista, a
  tabela de FPS, os relatórios e os logs (parte 10).
- **R-1** — Cobrança do Actions (auditoria-v0.1.md): só o Rholow resolve, se voltar a faltar minuto.
- **R-2** — Repositório público: o dono decide se fica privado no fim (o RH Updater continua funcionando, C11-10).
- **E-1** — Correção emuNAND (CE-1 a CE-7, na v0.3): falta o console (`teste-final.md`, parte 1, casos A e B, com o
  log `rhpack/logs/rhboot-emunand.txt`).
- **S-1** — Correção sysNAND (D3-35 a D3-43): falta o console (`teste-final.md`, parte 1, os itens "(corrigido na
  v0.3)": sem "AMS" na NAND original, "AMS" e "E" na emuNAND, a caixa dos jogos, nenhuma linha "escrita na NAND
  original bloqueada" no log) e a republicação da v0.3 (Prompt 9B). O monitor da Nintendo no Mariko
  (`HOS_MARIKO_STOCK_SECMON`) só liga se um teste no console provar que inicia.
- **E2.4-5** — um `nyx.bin` do hekate oficial da mesma versão ainda é carregado (anotado, sem mudança).
- **E4-5** — confirmar o nome do `.nro` do OlympusPort no `pesados.txt` quando existir.
- **N-1** — O `nuvem.ini`, a nuvem pelo RH Setup e pelo RH Launcher (parte 7.0k) e o RetroAchievements só foram testados no PC: falta o console
  (`teste-final.md`, partes 2, 3, 7g e 7h).
- **v0.5** — Nintendo 3DS e os jogos só de DSi; o resto de `rhemu/docs/pendencias.md` (Transfer Pak do N64, Wi-Fi e microfone do DS, o
  Prompt 3, o pulo de quadros medido no PS1, N64 e Dreamcast, a lista do que o Rápido quebra); RH Steam.

## Regras que valem sempre

- Nada roda no PC do Rholow; nada é testado no Switch pela nuvem: o que precisa de console vai para `teste-final.md`.
- Nunca chaves (`prod.keys` e outras), firmware, BIOS, jogos, backups da NAND, número de série nem o cliente do Google
  (ID e chave secreta) no repositório, logs, artefatos, cache, release ou zip. O `nuvem.ini` nunca entra no zip, nem
  vazio, e o RH Updater nunca mexe nele (D3-16); valores de teste do Google sempre montados em pedaços. Nunca sigpatches nem sys-patch. Nada de loja de jogos comerciais.
- O pack não leva `.nsp` (D3-64): nenhum para instalar no zip nem na release; só as peças do Atmosphère nesse formato
  (`atmosphere/hbl.nsp` e os `exefs.nsp` dos sysmodules).
- Terceiros só da página original no GitHub (os temas, do Themezer), com SHA-256 no `terceiros.lock` e licença
  conferida.
- Builds em `rhpack/build`, fora do git. Não mudar a visibilidade do repositório.
- Não pedir confirmação: decidir, anotar no `decisoes-v0.4.md` (a v0.5 abre o `decisoes-v0.5.md`) e seguir. Ao fim de cada item: `git pull --rebase`,
  commit e push no `main`.
- Depois de cada release nova, rodar o `limpeza.yml` com a versão nova.

## Próximo passo

A **v0.4.4 está publicada** (tag no `18a5541`; a v0.4.3 foi apagada). O Rholow baixa o **`RH-Pack-v0.4.4-microSD.zip`** da
[release v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4) e copia por cima na raiz do microSD. Depois faz o **roteiro da v0.4.4**, no topo do
`teste-final.md` (uns 40 minutos): o login das conquistas (sair da conta, o teclado, a senha errada, o celular e o RH Launcher → Ajustes), o Budokai 3
pela placa por 30 segundos e o God of War: Ghost of Sparta. Ele manda pelo RH Transfer o `sdmc:/switch/rhemu/log.txt` de cada passo (`rhemu-log.txt`)
e, se existir, o `sdmc:/switch/rhemu/ps2-preso.txt` (`rhemu-comparacao-ps2-preso.txt`), mais o `rhsetup-log.txt` e os relatórios do `crash_reports`.
Com eles, o PS2 (até onde o Budokai 3 vai; se parou, o `ps2-preso.txt` diz o próximo conserto), o PSP e o login fecham ou voltam a ser trabalho. Em
seguida vem a **v0.5**: Nintendo 3DS, jogos só de DSi e o resto de `rhemu/docs/pendencias.md`.
