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
- **Nada foi inventado:** os recursos foram levantados só pelos documentos.
- **Para resolver** (no PC, à noite, sem mexer no Drive): extrair do backup só as pastas `emu/`,
  `ui/src/painel.rs`, `lib/nuvem`, `lib/http`, `lib/alsa` e `componentes/emu/` e copiar para
  `rhemu/consulta/rhos-emu/` (só consulta, não compila com o RH-Emu). Exemplo:
  `tar -xzf ubuntu-backup.tar.gz --wildcards '*/rhos/emu/*' '*/rhos/componentes/emu/*'`.

## P-2. devkitPro na nuvem — aberta (não bloqueia a Fase 1)

- A Fase 1 é C++ portável testado no Linux (x86-64 nativo e ARM64 por qemu). O `.nro` (S1) precisa
  do devkitPro: `tools/preparar-nuvem.sh` (raiz) instala; no PC do dono já existe.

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
