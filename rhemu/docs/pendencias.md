# Pendências

## P-1. Código-fonte do rhos-emu (Rust) não acessível nesta sessão — aberta

- No Drive, a pasta `RhOS` tem os **documentos** do rhos-emu (lidos; ver `inventario.md`), mas o
  **código** (`emu/`, `ui/`, `lib/` do repositório `~/rhos`) só aparece dentro de
  `RhOS/RHOS - WORK/ubuntu-backup.tar.gz` (68,6 GB). A ferramenta do Drive desta sessão devolve o
  arquivo inteiro em base64; não dá para ler só uma parte de um `.tar.gz` desse tamanho.
- Os branches de consulta do `Rholow/rhos` (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) **não têm** o
  rhos-emu.
- **Releases (conferido em 17/12/2026):**
  - O `Rholow/rhos` no GitHub não tem nenhum release nem tag.
  - No Drive, a pasta `release/RhOS_3.0-v27alfa-20261211-4f4f032` tem só `Instalar RhOS.exe`,
    `LEIA-ME.txt` e `dados/`. A pasta `dados/` traz `hekate/`, `fat/`, `VERSAO` e `raiz.ext4`.
  - O `raiz.ext4` é a imagem do sistema já compilado (11 GB, ext4), com os binários e não com o
    código Rust. A ferramenta do Drive desta sessão não consegue baixá-lo.
  - Busca no Drive inteiro por `.rs`, `Cargo.toml`, `Cargo.lock`, `rhos-ui`, `rhos-nuvem` e `armsx2`:
    nenhum código do rhos-emu.
  - As pastas `sgo-os/src` (sistema antigo em C) e `src_ext` (fontes do box64) não são do RH-Emu.
  - **No PC:** montar o `raiz.ext4` só para leitura (`mount -o ro,loop raiz.ext4 /mnt`) e rodar
    `strings` no binário do rhos-emu e no `.so` do ARMSX2. Isso confirma o commit 46f1575 e o JIT
    (P-6), mas não substitui o código-fonte.
- **Fase 1 (rhemu-core, 17/12/2026):** conferido de novo, só leitura; nada novo do `rhos-emu` no Drive desde
  16/12. Por isso os recursos foram **reescritos** pelas descrições (D-28, `origem.md`). Quando o código
  aparecer, cada parte do `rhemu-core` deve ser conferida com o arquivo Rust que `origem.md` aponta.
- **Nada foi inventado:** os recursos foram levantados só pelos documentos.
- **Para resolver** (no PC, à noite, sem mexer no Drive): extrair do backup só as pastas `emu/`,
  `ui/src/painel.rs`, `lib/nuvem`, `lib/http`, `lib/alsa` e `componentes/emu/` e copiar para
  `rhemu/consulta/rhos-emu/` (só consulta, não compila com o RH-Emu). Exemplo:
  `tar -xzf ubuntu-backup.tar.gz --wildcards '*/rhos/emu/*' '*/rhos/componentes/emu/*'`.

## P-2. devkitPro na nuvem — resolvida (17/12/2026; na S1 já estava instalado, com o switch-mesa)

- `tools/preparar-nuvem.sh` (raiz) instalou o devkitPro pelas imagens Docker oficiais. O alvo `switch` do
  CMake gera `build-switch/rhemu-headless.nro`. Ele foi compilado, mas **não rodou** num Switch nesta sessão.

## P-3. Integração com o RH Pack — para a S7

- O pedido é trabalhar **só em `rhemu/`**. A entrada do `rhemu.nro` no `rhpack/packages.json`, no
  `updater.ini` do RH Updater e as pastas vazias `switch/rhemu/bios` e `switch/rhemu/cache` no zip
  ficam descritas em `rhemu/pack/rhpack-entrada.md` para serem aplicadas na S7, quando houver um
  `rhemu.nro` de verdade.

## P-4. Forwarder `.nsp` — prompt próprio

- Gerado depois com o `prod.keys` do Drive, salvo **só** em `RhOS/forwarders` (única exceção de
  escrita no Drive). Nunca no GitHub (`*.nsp` e `forwarders/` estão no `.gitignore`).

## P-5. FPS "antes" do PS2 no RhOS — aberta (depende do dono)

- Passo a passo em `medir-fps.md`. Falta o dono jogar o God of War II e mais dois jogos de PS2 no RhOS
  atual e mandar a tabela (ou a coleta). Os números entram no `PLANO.md` como referência.
- Não achei nos documentos do Drive o que dispara a coleta (`rhos-coleta`). O passo a passo explica
  como contornar sem mudar nada no RhOS.

## P-6. Conferências do diagnóstico que dependem do código — abertas

- Se o commit `46f1575` do ARMSX2 (o do RhOS) já tinha os JITs de EE, IOP, VU0 e VU1 que o README atual
  anuncia, e o que é o "VU1 vu-aot comp" visto no console.
- O formato e o tamanho do cartão de memória do PS2 que o ARMSX2 grava em `saves/ps2/`.
- A causa do "conflito" na primeira subida da nuvem (12/12).
- Os três dependem do código (P-1) ou do cartão do console; nenhum bloqueia as fases seguintes.

## P-7. Windows: rodar os testes e compilar com o Visual Studio — aberta (depende do dono)

- Nesta sessão o RH-Emu foi **compilado** para Windows com MinGW (GCC 13 cruzado, sem avisos), mas não rodou:
  o Wine do container quebra até num `cmd /c echo` (D-33). O Visual Studio 2022 não foi testado.
- O que conferir no PC, seguindo `teste-fase1.md`:
  - o `ctest` passa no Windows;
  - o tempo por thread do Windows (`QueryThreadCycleTime` + `GetThreadDescription`) mostra EE, MTVU e GS
    com o LRPS2 do patch;
  - o hash final do núcleo `teste` é `6d1e52e838002f5e`, igual ao do Linux x86-64 e do ARM64 (teste
    `headless-teste`).
- Qualquer erro de compilação ou de execução entra aqui, com a mensagem.

## P-8. God of War com o medidor no PC — aberta (depende do dono)

- Passo a passo em `teste-fase1.md`. Falta o dono rodar no PC (precisa da BIOS e da ISO dele, que nunca
  vêm para a nuvem) e mandar o `resumo.txt` da pasta `logs/`.
- Os números do PC **não** se comparam 1:1 com o FPS do RhOS (P-5): outra CPU e o GS em software (D-30, D-31).
  Servem de linha de base do medidor e de hash de referência para as fases seguintes.

## P-9. `rhemu.nro` no Switch de verdade: 60 FPS no portátil e na TV — aberta (depende do dono)

- Nesta sessão o `rhemu.nro` foi **compilado** (devkitA64 + libnx 4.12 + switch-mesa 20.1), sem avisos.
  Não há Switch na nuvem: vídeo, som, controles, modo Álbum e FPS de verdade **não foram vistos rodando**.
- A lógica do app (lista, jogo, pausa, estado, `.srm`, aviso do applet, log, limite de tempo) passou no
  teste `app`, com uma plataforma falsa no PC. O núcleo de SNES passou no teste `snes` e no
  `headless-snes`, com o mesmo hash no x86-64 e no ARM64 (qemu).
- O dono roda `teste-s1.md` e manda os dois `RESUMO` (portátil e TV). Se algo der errado, manda também o
  `log.txt`.
- Risco conhecido: a velocidade do LakeSnes no Cortex-A57 (D-35).

## P-10. Retirar o tradutor antigo da Fase 1 — aberta

- A Fase 1 tem um tradutor próprio (`src/tradutor`, bibliotecas `rhtradutor` e `rhcpu`, com gerador x86-64
  e ARM64 e cache em disco). A S2 escreveu a IR comum nova em `src/core/jit` (D-45), que é a que vale daqui
  para a frente.
- O antigo **ficou intocado** nesta fase, com os testes `ir` e `6502` passando, porque apagar código
  pede para mostrar ao dono antes (regra da raiz).
- Quando: na P2, quando o gerador x86-64 for portado para a IR nova, junto com o cache em disco (xxh3 +
  versão do tradutor) e a reotimização em segundo plano. Aí o `src/tradutor` e o `src/cpu` saem, depois de
  o dono ver a lista do que sai.

## P-11. Teste da S2 no Switch: NES por 10 minutos com o modo de comparação — aberta (depende do dono)

- O `rhemu.nro` com o NES compilou. O gerador ARM64 rodou no ARM64 Linux pelo qemu: nestest, Klaus
  Dormann e `instr_test-v5` passaram, com a comparação ligada e sem diferença. **Não há Switch na
  nuvem**, então a `jitCreate` de verdade (memória `CodeMemory` com o apelido RW e a limpeza de cache só do
  trecho) e a velocidade **não foram vistas rodando**.
- O dono roda `teste-s2.md`. Manda o `Status final`, o `RESUMO` e, se houver, o
  `comparacao-<jogo>.txt`.
- Riscos conhecidos:
  - a `jitCreate` falhar se o app for aberto pelo Álbum. Nesse caso o app segue com a IR interpretada, e o
    log mostra isso;
  - o FPS cair com a comparação ligada, porque a CPU roda duas vezes.
