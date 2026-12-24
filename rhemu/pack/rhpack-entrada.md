# Entrada do RH-Emu no RH Pack v0.1 (aplicar na S7)

Nada daqui foi aplicado em `rhpack/` (pedido: trabalhar só em `rhemu/`). Na S7, com um `rhemu.nro`
de verdade, aplicar:

1. **Zip do pack** (`rhpack/build.py`): copiar `rhemu/build-switch/rhemu.nro` para
   `switch/rhemu/rhemu.nro` e criar vazias `switch/rhemu/bios/` e `switch/rhemu/cache/`
   (como o `pastas_vazias` do `packages.json`). Conferir que nenhuma BIOS/cache/forwarder entra.
2. **`rhpack/packages.json`:** item "RH-Emu", origem `Rholow/rhos` (release), arquivo `rhemu.nro`,
   destino `switch/rhemu/`, licença do RH-Emu + avisos dos componentes reaproveitados.
3. **RH Updater** (`sd-overlay/switch/rh-launcher/updater.ini`): componente `rhemu`, que atualiza
   **trocando só o `rhemu.nro`** (nunca toca em `bios/` nem `cache/`).
4. **Forwarder opcional:** gerado pelo workflow `forwarders` do GitHub Actions, apontando para
   `sdmc:/switch/rhemu/rhemu.nro`, ID `0552484C45000000` (D-59, D-79); o `.nsp` sai só como artefato
   do workflow (1 dia), nunca no zip nem na release.
5. **Licença dos decodificadores de som do PSP (v0.3, D-121):** o `rhemu.nro` leva dois arquivos do FFmpeg sob a **LGPL 2.1**.
   Junto do pack vão o texto `rhemu/third_party/ffmpeg-atrac/COPYING.LGPLv2.1` e uma linha dizendo que o código inteiro e o
   build estão em `github.com/Rholow/rhos`, pasta `rhemu/` (é o que a licença pede para trocar essa parte).
