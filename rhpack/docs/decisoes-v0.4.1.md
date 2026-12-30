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
