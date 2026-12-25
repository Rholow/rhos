# Entrada do RH-Emu no RH Pack v0.1 (aplicar na S7)

> **Tudo aplicado** (itens 1 a 4 na v0.1 e v0.2; 5 e 6 no Prompt 6 da v0.3, D3-19 e D3-20 do `rhpack/docs/decisoes-v0.3.md`).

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
6. **Fila das conquistas sem internet (v0.3, Prompt 5B, D-171 a D-174):** o RH-Emu grava `switch/rhemu/conquistas/fila.json`
   (os desbloqueios que o site ainda não confirmou), `fila-estragada-*.json` (um arquivo estragado posto de lado) e
   `conquistas/cache/` (a lista de conquistas de cada jogo e o que a conta já ganhou nele). Já estão protegidos pelo pack, sem
   mudança: o RH Updater não apaga nem troca (`regras_do_dono`, `switch/rhemu/conquistas/*`), os zips não levam (`build.py`) e o
   "Pegar do console" do RH Transfer não mostra (`pegar_proibido`, `conquistas/`). **Falta só no Relatório do RH Launcher**
   (`apps/rhlauncher/source/relatorio.c`, perto da seção da nuvem): uma linha com **só a quantidade**, nunca o conteúdo
   (o arquivo tem o nome da conta):
   `Conquistas guardadas no microSD esperando o RetroAchievements: N`. N = número de linhas de `fila.json` que começam com
   `{"usuario"` (o RH-Emu grava um item por linha justamente para isso; 0 se o arquivo não existir), e na mesma seção
   `Login no RetroAchievements feito (conquistas/conta.txt existe): sim/não`. Nunca copiar a linha do usuário nem o token.
