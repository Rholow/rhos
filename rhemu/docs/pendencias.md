# Pendências

## P-1. Código-fonte do rhos-emu (Rust) não acessível nesta sessão — aberta

- No Drive, a pasta `RhOS` tem os **documentos** do rhos-emu (lidos; ver `inventario.md`), mas o
  **código** (`emu/`, `ui/`, `lib/` do repositório `~/rhos`) só aparece dentro de
  `RhOS/RHOS - WORK/ubuntu-backup.tar.gz` (68,6 GB). A ferramenta do Drive desta sessão devolve o
  arquivo inteiro em base64; não dá para ler só uma parte de um `.tar.gz` desse tamanho.
- Os branches de consulta do `Rholow/rhos` (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) **não têm** o
  rhos-emu.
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
