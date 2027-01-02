# RH Pack v0.4.4 — decisões

Continuação de `decisoes-v0.4.3.md`. Numeração D44-1, D44-2...; cada prompt da v0.4.4 acrescenta a sua parte, na sua seção, nos
números que recebeu. O que é só do RH-Emu fica em `rhemu/docs/decisoes.md`. A versão do pack fica 0.4.3 até a publicação da
v0.4.4.

## Prompt R: login do RetroAchievements mais claro, e uma conta só no RH-Emu, no RH Setup e no RH Launcher (02/01/2027)

Números D44-1 a D44-19. As do RH-Emu são a D-645 a D-654 (`rhemu/docs/decisoes.md`).

- **D44-1 — RH Setup 0.4.1: o passo 5, "Conquistas".** Depois da nuvem, o assistente ganhou o passo "Conquistas: entre com a
  sua conta do RetroAchievements" (as abas agora são Tema, Horizon OC, App fixo, Nuvem, Conquistas e Fim; no console, "Passo N
  de 5"). Um item, "Entrar no RetroAchievements" (ou "Ver a conta no RH-Emu", com a conta ligada), com a pílula "Não ligada" ou
  "Conta ligada". A abre o `sdmc:/switch/rhemu/rhemu.nro` com `--conquistas --voltar rhsetup` (`envSetNextLoad`, como o passo
  da nuvem, D43-1; D-653); X pula ("depois: RH-Emu, − → Conquistas, ou RH Launcher → Ajustes"). Antes de sair, o `estado.ini`
  fica com `tela=5` e `concluido=0`. Sem o `rhemu.nro` no cartão, o passo diz isso e deixa pular. O RH Setup não tem login
  próprio: a conta é a do RH-Emu.
- **D44-2 — RH Launcher 0.3.5: Ajustes → "Conquistas do RH-Emu".** O terceiro item da aba Ajustes abre o RH-Emu com
  `--conquistas --voltar rhlauncher` (`util_conquistas_rhemu`, a mesma base do `util_nuvem_rhemu`, D43-5): sem conta, a página de
  entrar; com ela, "Conectado como X" e "Sair da conta". Sem o `rhemu.nro`, o aviso de sempre. Sem login próprio.
- **D44-3 — A volta: `--voltou-das-conquistas`.** O RH-Emu abre o RH Setup com esse argumento (D-653). O RH Setup volta ao passo
  5 e mostra "Conta ligada" ou "Não ligada" olhando **só** se `switch/rhemu/conquistas/conta.txt` existe (não lê o arquivo). Com a
  conta ligada, segue para o Fim; sem ela, fica no passo 5 (A tenta de novo, X pula). A volta da nuvem com a conta ligada agora
  vai para o passo 5, não para o Fim.
- **D44-4 — Os testes.** RH Setup (`testes/logica-pc.sh`): a seção 12 do `teste-logica.c` (o passo 5, o argv com
  `--conquistas --voltar rhsetup`, a volta com e sem `conta.txt`, o X que pula, sem o `rhemu.nro`), e as telas novas no
  `tela-pc.sh` (4a-conquistas, conquistas-ligada e 17-conquistas-sem-rhemu), olhadas uma a uma. RH Launcher
  (`testes/logica-pc.sh`): o argv com `--conquistas --voltar rhlauncher` (com espaço no caminho), sem o `rhemu.nro`, o item 2 de
  Ajustes e nenhum teclado nem senha no `main.c`; a tela `24-ajustes-conquistas` no `tela-pc.sh`.

- **D44-5 — O `conferir.py` confere as conquistas, e o RH Setup leva os argumentos inteiros.** O primeiro `build` depois do RH-Emu
  verde (run 53266467012) falhou em dois pontos: o `rhsetup.nro` não tinha mais o texto "--nuvem --voltar" que o `conferir.py`
  procura (a D44-1 passou a montar o argv por partes), e o `tela-pc.sh` do RH Launcher ainda esperava 23 imagens. Agora os
  argumentos ficam inteiros no `config.h` do RH Setup (`RHS_RHEMU_ARGS_NUVEM`, `RHS_RHEMU_ARGS_NUVEM_RHL`, `RHS_RHEMU_ARGS_RA`), o
  `tela-pc.sh` espera 24, e o `conferir.py` também exige no zip o passo das conquistas: "--conquistas --voltar rhsetup",
  "--voltou-das-conquistas" e "conquistas/conta.txt" no `rhsetup.nro`, "--conquistas --voltar rhlauncher" no `hbmenu.nro` e
  "--voltou-das-conquistas" no `rhemu.nro`.

As D44-6 a D44-19 (reservadas para o Prompt R) ficaram sem uso.

## Prompt F4: v0.4.4, textos e publicação (02/01/2027)

Números D44-40 a D44-59. As do RH-Emu são a D-665 a D-674 (`rhemu/docs/decisoes.md`).

- **D44-40 — O que entra na v0.4.4: os dois prompts.** O `main` tem o "[fim do Prompt ...]" dos dois que a v0.4.4 junta: P1
  (`f789baa`, 02/01 04:34) e R (`ae6ce70`, 02/01 07:41). Quando este prompt começou (08:48), o último commit do `main` era o
  próprio "[fim do Prompt R]", de mais de uma hora antes; nenhum commit na última meia hora. Não houve o que esperar nem código pela
  metade para desligar ou desfazer: nada fica de fora.
- **D44-41 — Versões.** Pack **0.4.4** (`rhpack/packages.json` e `rhpack/version.json`; zips `RH-Pack-v0.4.4.zip` e
  `RH-Pack-v0.4.4-microSD.zip`, que o `build.py` tira do `version.json`; o LEIA-ME pega do `@VERSAO@`; o `RH-Boot-src-v0.4.4.zip`
  com o LEIA-ME-FONTE dizendo que o RH Boot não mudou da v0.4 à v0.4.4) e **RH-Emu 0.4.4** (D-665). Os apps do pack ficam com a
  versão que o Prompt R deixou: RH Setup **0.4.1** e RH Launcher **0.3.5** (D44-1, D44-2); o RH Transfer continua **0.2.4**. O RH
  Boot, o `rh-uv-ok`, o RH Transfer e o `rhpack/apps/comum` não mudaram (`git diff v0.4.3 HEAD` vazio nas pastas deles): o
  `payload.bin` e o `nyx.bin` têm de sair iguais aos da v0.4.3. **Três partes:** o `decidir.py`, o `build.py`, o `limpeza.yml` e o
  `util_versao_cmp` do RH Updater já aceitavam a `v0.4.4`; nada precisou de correção. O `logica-pc.sh` do RH Launcher, seção
  "Versões de três partes", ganhou 8 comparações com a v0.4.4 (acima da v0.4.3 e da v0.4.2, abaixo da v0.5 e da v0.4.10, igual à
  0.4.4 e à v0.4.4.0), a v0.4.4 no `limpeza.yml`, no `decidir.py` e no `build.py`, "depois da v0.4.4 vem a v0.5" e a versão 0.4.4
  nos dois JSON (rc 0, nenhuma falha nesta sessão).
- **D44-42 — Textos da v0.4.4.** LEIA-ME: o "Novo na v0.4.4" no topo, com as duas novidades, sem termos técnicos: o login das
  conquistas (partes 9, 10 e 12: usuário e senha separados, mensagens em português que ficam, o celular pelo QR, a mesma conta no
  RH-Emu, no RH Setup e no RH Launcher) e o PS2 passando da tela preta (parte 12: o Budokai 3; se parar, um arquivo diz onde). Na
  parte 12, o "Se algo der errado" também manda o `switch/rhemu/ps2-preso.txt`, se existir (no "Pegar do console",
  `comparacao-ps2-preso.txt`, D-628). `teste-final.md` do pack: título e cabeçalho na v0.4.4 ("Precisa de" com o celular na mesma
  rede, o Budokai 3, o God of War e o nome de usuário do RetroAchievements), e a seção do topo virou **"Primeiro: o roteiro da
  v0.4.4"**, com 9 passos na ordem pedida: pôr a v0.4.4 por cima; **o login das conquistas** (sair da conta, entrar pelo teclado,
  errar a senha de propósito e corrigir só ela, entrar pelo celular com o QR e o código, entrar pelo RH Launcher → Ajustes →
  Conquistas do RH-Emu, e o RH Setup, tela 5, se der tempo), da parte 7.0n; **o PS2** (Budokai 3 pela placa, 30 s, anotando o que
  aparece na tela), da 7.0m; **o PSP** (God of War: Ghost of Sparta pela placa e pelo processador), da 7.0h, que ainda falta testar; e
  **o que guardar e mandar pelo RH Transfer**: o `sdmc:/switch/rhemu/log.txt` (que chega como `rhemu-log.txt`) com nome
  (`conquistas`, `ps2-placa`, `psp-placa`, `psp-processador`), o `sdmc:/switch/rhemu/ps2-preso.txt` se existir (na lista do RH
  Transfer `comparacao-ps2-preso.txt`, baixado como `rhemu-comparacao-ps2-preso.txt`, conferido no `pegar.c`), o `rhsetup-log.txt` e,
  se fechou, o `.log` de `atmosphere/crash_reports`. O que já foi testado da v0.4.3 (o RH Transfer, a lista com a cena e a nuvem com
  um login só) saiu do topo e fica na parte 2 e nas partes 7.0k e 7.0l, "novo na v0.4.3", com uma linha dizendo isso. A parte 0 (a
  release e o `RH-Boot-src-v0.4.4.zip`), a 1 (o rodapé "RH Pack v0.4.4"), a 7 (RH-Emu 0.4.4) e a 10 (o passo 9 do roteiro e as partes
  7.0m e 7.0n) seguiram a versão. O `rhemu/docs/teste-final.md` ganhou a mesma seção, com as linhas do log de cada passo (D-666).
- **D44-43 — O `ps2-preso.txt` citado no LEIA-ME.** O primeiro `build` depois da bateria do RH-Emu verde
  ([53293914575](https://github.com/Rholow/rhos/actions/runs/53293914575), no `e056b28`) deu 23/24: o item "LEIA-ME.txt" recusou a
  linha nova da parte 12 (D44-42), porque ela cita `switch/rhemu/ps2-preso.txt`, que não vem no zip. É um arquivo que o RH-Emu grava
  no console só quando um jogo de PS2 fica preso (D-628), como o `medidas.txt` e o `teste-som.txt`: entrou na lista
  `CRIADOS_DEPOIS` do `conferir.py` ("caminhos citados no LEIA-ME que não vêm no zip"). A lista "nunca no zip" não mudou. Erro meu:
  o texto foi escrito sem rodar a conferência do LEIA-ME.
- **D44-44 — Publicação da v0.4.4.** A bateria do RH-Emu da 0.4.4 ficou verde no
  [run 53274498576](https://github.com/Rholow/rhos/actions/runs/53274498576) (`959a831`: PC e Windows, ARM64 pelo qemu, ASan e
  UBSan nas duas metades e o `rhemu.nro` do Switch; o ARM64 levou 3 h 06 min, dentro dos 200 do limite). O `e056b28` e o `18a5541`
  só mexeram em `.md`, no LEIA-ME e no `conferir.py`, que não contam para o `TESTADO` do `decidir.py`: o run do RH-Emu do `e056b28`
  foi cancelado (o mesmo código) e o build reaproveitou a bateria. Com a pré-release `rhpack-teste` do `18a5541` pronta
  ([build 53294259656](https://github.com/Rholow/rhos/actions/runs/53294259656), verde, 24/24), o `build.yml` rodou com
  `versao=v0.4.4` ([build 53294719908](https://github.com/Rholow/rhos/actions/runs/53294719908)): o "O que fazer" deu `final=1`,
  `montar=1` e `rhemu_ok=1`; os apps, o RH Boot, o `rhemu.nro` e os terceiros vieram do cache (mesmas chaves, mesmo código); o
  "Montar e conferir o pack" montou de verdade (312 entradas, 201,5 MB em cada zip, a lista "nunca no zip" sem nada) e a conferência
  deu **24/24**. A release **v0.4.4** é a `latest`, sem pré-release nem rascunho, com a **tag no `18a5541`**:
  `RH-Pack-v0.4.4-microSD.zip` e `RH-Pack-v0.4.4.zip` (201.461.931 bytes e 312 entradas cada) e os sete do RH Updater
  (`RH-Boot.zip`, `RH-Launcher.nro`, `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip`, `rh-aprovados.ini`). **O cliente do
  Google:** a chave do cache do `rhemu.nro` foi `rhpack-rhemu-065dec5f-a44cb702…-g837e650b96ed` (não `-g0`: os secrets estavam lá) no
  build do `main` e no da release, e o `rhemu.nro` da release tem os dois pedaços embutidos (D44-45), conferidos sem ler nem imprimir
  os valores. Nada precisou de correção.
- **D44-45 — Conferência por fora.** Os nove arquivos da release foram baixados pela API para uma pasta vazia do rascunho (cada um
  com o tamanho que a API diz) e conferidos por um script à parte (`python3 -I`), contra o `RH-Boot.zip` e o `rhemu.nro` da v0.4.3
  baixados antes da limpeza: **107 conferências certas, 0 falhas**, nos dois zips. O script foi ensaiado antes com a pré-release da
  0.4.3 (105 certas e só as 2 falhas esperadas, a frase da v0.4.4). Versões: `version.json` 0.4.4, LEIA-ME "RH Pack v0.4.4" com o
  "Novo na v0.4.4", `RH-Boot-src-v0.4.4.zip` com o LEIA-ME-FONTE até a v0.4.4, e nos NACP RH-Emu 0.4.4, RH Setup 0.4.1, RH Launcher
  0.3.5 e RH Transfer 0.2.4, cada `.nro` igual ao avulso da release e o `rhemu.nro` também à cópia de `switch/MeusApps/` (e
  diferente do da v0.4.3). RH Setup com o passo novo das conquistas (`--conquistas --voltar rhsetup`, `--voltou-das-conquistas`,
  `conquistas/conta.txt`); RH Launcher com `--conquistas --voltar rhlauncher`; RH-Emu com a página "Entrar no RetroAchievements", o
  "Digitar pelo celular" e o `comparacao-ps2-preso.txt`. **O cliente do Google embutido:** o começo público do segredo ("GOCSPX-") e o
  fim público do identificador (".apps.googleusercontent.com") foram embaralhados como o `cliente_google.cmake` faz e achados no
  `.nro`; nenhum dos dois em texto, e nenhuma credencial inteira em arquivo nenhum dos zips. Nenhum `nuvem.ini`, `conta.txt` nem
  `fila.json`, nada em `switch/rhemu/nuvem/` nem `conquistas/`; `capas/`, `cheats/` e `patches/` só com o LEIA-ME, nenhuma imagem
  nem pasta de cenas em `switch/rhemu/`. O `payload.bin` com o `RHBT` e igual ao da v0.4.3, o `bootloader/update.bin` e o
  `atmosphere/reboot_payload.bin` iguais a ele, o `bootloader/sys/nyx.bin` e o conteúdo do `RH-Boot.zip` avulso iguais aos da v0.4.3.
  9 `.nsp`, todos do Atmosphère (`hbl.nsp` e os `exefs.nsp`), nenhum para instalar, sem `rhpack/instalar/`. Nada da lista "nunca no
  zip" (pela `proibidos` do próprio `build.py`), nenhuma chave, BIOS, jogo, sigpatch nem sys-patch. Os dois zips iguais por dentro.
- **D44-46 — Limpeza.** O `limpeza.yml` com `manter=v0.4.4` ([run 53295326239](https://github.com/Rholow/rhos/actions/runs/53295326239),
  verde) apagou a release e a tag `v0.4.3` e a pré-release `rhpack-teste`. Ficaram só a release e a tag `v0.4.4`, com 0 artefatos.
  Os branches antigos (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) estão iguais. Os commits de texto depois disso levam `[skip ci]`.
- **D44-47 — O que ficou de fora da v0.4.4.** Nenhum prompt pronto: P1 e R entraram inteiros (D44-40). Ficam para a v0.5, como já
  estava: o **Nintendo 3DS**, os **jogos só de DSi** e o resto de `rhemu/docs/pendencias.md`, além do RH Steam. A troca do
  `comparacao-ps2-preso.txt` por um `ps2-preso.txt` na lista do "Pegar do console" (PLANO do RH-Emu, D-628) não entrou: é uma
  mudança de código do RH Transfer que nenhum prompt pediu, e a cópia já faz o arquivo chegar.

As D44-48 a D44-59 (reservadas para o Prompt F4) ficaram sem uso.
