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
4. **Forwarder opcional:** como o do RH Launcher (`rhpack/tools/forwarder.py`), apontando para
   `sdmc:/switch/rhemu/rhemu.nro`; ID do título a definir junto com a decisão do RH Launcher
   (`0552484C41000000`), por exemplo `0552484C45000000` ("RHE"); `.nsp` salvo só em
   `RhOS/forwarders` no Drive.
