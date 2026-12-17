# RH-Emu

Emulador do RH (antes dentro do RhOS), agora app próprio:

- **Switch:** homebrew `sdmc:/switch/rhemu/rhemu.nro` (devkitPro + libnx), pastas `bios/` e `cache/`.
- **PC:** Windows e Linux (SDL3 + Vulkan).

O centro é um **tradutor universal**: um tradutor de entrada por CPU (6502, 65816, 68000, Z80, ARM,
MIPS R3000/Allegrex/EE, SH-2/SH-4, VU), uma IR comum, um otimizador comum e geradores ARM64 e x86-64,
com cache em disco (xxh3 + versão do tradutor) reotimizado em segundo plano.

- Plano e fases: [`docs/PLANO.md`](docs/PLANO.md)
- Decisões: [`docs/decisoes.md`](docs/decisoes.md) · Pendências: [`docs/pendencias.md`](docs/pendencias.md)
- Inventário do emulador do RhOS: [`docs/inventario.md`](docs/inventario.md)
- Como compilar e testar: [`docs/compilar.md`](docs/compilar.md)
- Biblioteca `rhemu-core` (interface `rhemu::Core`, adaptador libretro, medidor): [`include/rhemu/`](include/rhemu/) ·
  origem de cada parte: [`docs/origem.md`](docs/origem.md)
- God of War com o medidor no PC: [`docs/teste-fase1.md`](docs/teste-fase1.md)
- App do Switch (`rhemu.nro`, SNES), nxlink e teste de 60 FPS: [`docs/teste-s1.md`](docs/teste-s1.md)
- Tradutor universal da S2 (`src/core/jit`: IR, gerador ARM64, ligação de blocos, modo de comparação) e NES:
  teste de 10 minutos no Switch com a comparação ligada em [`docs/teste-s2.md`](docs/teste-s2.md)

Nunca entram no repositório: jogos, BIOS, firmware, `prod.keys` ou qualquer chave, ISOs, NSPs,
builds, `bios/`, `cache/` e `forwarders/`. A BIOS de PS1/PS2 é sempre a do console do dono.
