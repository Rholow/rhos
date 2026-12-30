# RH Pack v0.4.1 — decisões

Continuação de `decisoes-v0.4.md`. Numeração D41-20, D41-21...; a v0.4.1 é só de correções e sai num prompt só, o F1. O
que é só do RH-Emu fica em `rhemu/docs/decisoes.md` (D-515 a D-524 neste prompt).

## Prompt F1: v0.4.1 só com as correções, textos e publicação (30/12/2026)

- **D41-20 — O que entra na v0.4.1.** Só as correções: o **Prompt S** (som sem ruído, D-535 a D-542) e o **Prompt PS2 Correção**
  (imagem no PS2, D-435 a D-440). Os dois terminaram: o `main` tem "[fim do Prompt S]" (`6d1ab5d`) e "[fim do Prompt PS2
  Correção]" (`40db528`), os dois às 18:43 de 30/12, uma hora e meia antes deste prompt começar; não houve o que esperar nem
  código pela metade para desligar. As melhorias (Prompts 5, 6, PS2 de velocidade, V, O e 4) ficam para a **v0.5** e nada do
  roteiro depende delas.
- **D41-21 — Versões.** Pack **0.4.1** (`rhpack/packages.json` e `rhpack/version.json`; zips `RH-Pack-v0.4.1.zip` e
  `RH-Pack-v0.4.1-microSD.zip`; o LEIA-ME pega do `@VERSAO@`; o código-fonte do RH Boot vai como `RH-Boot-src-v0.4.1.zip`, com o
  LEIA-ME-FONTE dizendo que ele não mudou na v0.4 nem na v0.4.1) e **RH-Emu 0.4.1** (D-515). Dos outros apps, só o **RH
  Transfer** mudou de código desde a tag `v0.4` (`pegar.c`: o `teste-som.txt` e o `teste-som.wav` no "Pegar do console", do
  Prompt S): **0.2.1 → 0.2.2**. RH Launcher 0.3.2, RH Setup 0.3.0, RH Boot (a chave do cache dele não mudou, então o
  `payload.bin` e o `nyx.bin` são os mesmos da v0.4) e o `rh-uv-ok` não mudaram de código e ficam como estão. **Três partes:** o
  `decidir.py` do `build.yml` (`v[0-9]+(\.[0-9]+)+`), o `build.py` (`\d+(\.\d+)+`) e o `limpeza.yml` (`v[0-9]+(\.[0-9]+)+`) já
  aceitavam `v0.4.1`; o `conferir.py` não tem regra de versão (pega o `RH-Pack-v*.zip` e o `RH-Boot-src-v<versão do
  version.json>`); o `util_versao_cmp` do RH Updater compara número a número (até 6 partes, a que falta vale 0), então
  `v0.4 < v0.4.1 < v0.5` e `v0.4 = v0.4.0`. O "em breve" do LEIA-ME continua "na v0.5" (`consoles.proxima("0.4.1")` = `v0.5`).
  Nada precisou de correção; o teste novo fica no `rhpack/apps/rhlauncher/testes/logica-pc.sh`, seção "Versões de três partes":
  10 comparações do `util_versao_cmp` e as expressões do `limpeza.yml`, do `decidir.py` e do `build.py` lidas dos próprios
  arquivos, mais a versão seguinte.
- **D41-22 — DBI (PT-BR) trocado na origem: aceito.** O build do pack no `main` falhava desde o `ca513e0` (runs 52815577974 e
  52830573936) no "Montar e conferir o pack": o `DBI.nro` e o `translation_ptbr.bin` da release `921` do
  `rashevskyv/DBIPatcher` mudaram em 26/12/2026. O `consulta.yml` ([run 52831246223](https://github.com/Rholow/rhos/actions/runs/52831246223))
  mostrou que quem trocou foi o próprio autor da release, e a nota dela diz "Release updated on 2026-12-26 (v0.0.125). Please
  redownload both DBI.nro and translation_<lang>.bin" (o DBI continua o 921, com a tradução nova, e os dois têm de ir juntos). O
  `terceiros.py fixar "DBI (PT-BR)"` do mesmo run deu o `terceiros.lock` novo (`DBI.nro` c69e4fde…, 16.637.485 bytes;
  `translation_ptbr.bin` b001f48b…, 872.308 bytes), copiado igual. A versão no `packages.json` continua `921`.
- **D41-23 — Textos da v0.4.1.** LEIA-ME: "Novo na v0.4.1" no topo, antes do "Novo na v0.4", com quatro linhas sem termos técnicos
  (som limpo, Teste de som, PS2 com imagem e a troca sozinha, o estado salvo de PS2 da v0.4 que não abre). `teste-final.md` do pack:
  título e cabeçalho na v0.4.1, e uma seção nova **"Primeiro: o roteiro curto da v0.4.1"**, antes da parte 0, com 7 passos na ordem do
  teste (pôr a v0.4.1 por cima, Budokai 3 pela placa, guardar o log, pelo processador, Teste de som, NES, SNES e GBA, e o que guardar:
  os dois logs do Budokai 3, o `rhemu-log.txt`, o `rhemu-teste-som.txt` e o `rhemu-teste-som.wav`); os passos iguais das partes 7.0 e
  7.0b dizem "pule se já fez o roteiro curto". Os nomes da release (`RH-Pack-v0.4.1-microSD.zip`, `RH-Boot-src-v0.4.1.zip`, rodapé
  "RH Pack v0.4.1"), RH Transfer 0.2.2 e RH-Emu 0.4.1 no lugar dos da v0.4. O `rhemu/docs/teste-final.md` ganhou a mesma seção, com as
  linhas do log, e as duas "Novo na v0.4.1" ficam como o detalhe. Nada do roteiro dependia de um prompt que ficou de fora (os Prompts 5,
  6, PS2 de velocidade, V, O e 4 não rodaram); o "Não é defeito" da v0.5 (vibração, mais de 2 jogadores, trapaças e patches) continua.
- **D41-24 — Publicação da v0.4.1.** O RH-Emu run 52831716414 (do 094ee0c) passou inteiro: Switch, PC com ASan e UBSan, e PC, ARM64
  (qemu) e Windows (2 h 14 min, dentro dos 150). O build do fim dele (run 52853427866) montou a `rhpack-teste` (22/22). Depois, o
  `build.yml` com `versao=v0.4.1` (run 52854323223, no b82cc3b, o mesmo código do 094ee0c, porque o b82cc3b só mudou textos) pegou os
  .nro, o RH-Emu e o RH Boot do cache, como manda o `decidir.py`. No job "Montar e conferir o pack", o `build.py` montou de verdade,
  com 308 entradas e 199,5 MB em cada zip, e a conferência deu **22/22 itens certos**. A release
  [v0.4.1](https://github.com/Rholow/rhos/releases/tag/v0.4.1) saiu como **latest** e não como pré-release, com a tag no commit
  **b82cc3b6f7521a6bbb77fe0fc061288ad9efbe6a**, os dois zips e os sete do RH Updater soltos. A `rhpack-teste` foi apagada. Os zips
  foram baixados e conferidos por fora, sem falha:
  - `rhemu.nro` com NACP RH-Emu 0.4.1, igual a `switch/MeusApps/RH-Emu.nro` e ao solto;
  - `rhemu.ini` igual a `rhemu/config/rhemu.ini`, com `ritmo=som`;
  - `RH-Emu-GPL-3.0.txt`, que é o cabeçalho de 8 linhas do RH-Emu (de onde vem o código) mais o `rhemu/LICENSE` sem mudança, e as
    licenças GPL-2.0, GPL-3.0, FFmpeg-LGPL-2.1, CREDITOS e RH-Emu-avisos;
  - `payload.bin`, com a marca RHBT, e `nyx.bin`, iguais byte a byte aos da v0.4 (o RH Boot não mudou);
  - `override_config.ini` com o Álbum e o R, e os 5 temas;
  - .nsp só os 9 do Atmosphère e dos sysmodules (hbl e exefs);
  - RH Transfer 0.2.2, RH Launcher 0.3.2, RH Setup 0.3.0, `version.json` 0.4.1 e `RH-Boot-src-v0.4.1.zip`;
  - nada da lista proibida, nem nuvem.ini, conquistas ou credencial do Google;
  - os dois zips iguais por dentro.
- **D41-25 — Limpeza.** O `limpeza.yml` rodou com `manter=v0.4.1` ([run 52855184020](https://github.com/Rholow/rhos/actions/runs/52855184020)) e terminou com sucesso. Conferido pela
  API:
  - só a release `v0.4.1` existe, como `latest` e não como pré-release;
  - só a tag `v0.4.1` existe;
  - há 0 artefatos e nenhuma `rhpack-teste`;
  - os branches antigos (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) estão intactos.
  - Sobram sem uso: D41-26 a D41-39; do RH-Emu, D-516 a D-524.
