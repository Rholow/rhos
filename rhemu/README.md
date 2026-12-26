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
- **Teste no Switch (o único, uma vez, com a release v0.1 do RH Pack):** o roteiro único é [`rhpack/docs/teste-final.md`](../rhpack/docs/teste-final.md); o detalhe do RH-Emu fica em [`docs/teste-final.md`](docs/teste-final.md)
- Históricos (só consulta, de antes da regra do teste único): [`docs/teste-fase1.md`](docs/teste-fase1.md), [`docs/teste-s1.md`](docs/teste-s1.md)
- Tradutor universal da S2 (`src/core/jit`: IR, gerador ARM64, ligação de blocos, modo de comparação) e NES:
  conferido no Switch pela seção "S2" do `teste-final.md` ("Teste de 10 minutos" do menu de pausa)

Nunca entram no repositório: jogos, BIOS, firmware, `prod.keys` ou qualquer chave, ISOs, NSPs,
builds, `bios/`, `cache/` e `forwarders/`. A BIOS de PS1/PS2 é sempre a do console do dono.

## Licença

GPL-3.0 ou mais nova ([`LICENSE`](LICENSE)). As partes de terceiros e a licença de cada uma: [`docs/origem.md`](docs/origem.md).
