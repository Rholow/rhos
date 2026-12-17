# Como compilar e testar o RH-Emu

Tudo sai em `rhemu/build*/` (fora do git). `tools/compilar.sh` apaga a build anterior antes de gerar
a nova.

## PC (Linux e Windows)

Precisa de: CMake ≥ 3.20, Ninja, um compilador C++20 (GCC 13+, Clang 16+ ou MSVC 2022), `curl`.

```bash
cd rhemu
tools/compilar.sh          # build/ + testes (preset "pc")
```

No Windows (`C:\RhOS\rhemu`), no "x64 Native Tools Command Prompt for VS 2022" (passo a passo completo,
com o LRPS2 e o God of War, em `teste-fase1.md`):

```bat
if exist build rmdir /s /q build
cmake --preset pc
cmake --build build
ctest --test-dir build --output-on-failure
```

(o `tests/baixar-externos.sh` precisa de bash; no Windows, rode pelo Git Bash ou baixe o arquivo
indicado nele para `tests/externos/`. Sem ele, o teste do 6502 é pulado.)

Windows cruzado pelo Linux (só compila; serve para pegar erro de Windows na nuvem):

```bash
tools/compilar.sh windows  # build-win/, MinGW (apt install g++-mingw-w64-x86-64-posix)
```

## ARM64 (o mesmo gerador do Switch), testado no PC pelo qemu

Precisa de: `g++-aarch64-linux-gnu` e `qemu-user` (Ubuntu: `apt install g++-aarch64-linux-gnu qemu-user`).

```bash
tools/compilar.sh arm64    # build-arm64/, testes rodam pelo qemu-aarch64
```

Compila com `-mcpu=cortex-a57 -mno-outline-atomics` (a CPU do Switch, sem instruções LSE).

## Switch

Precisa do devkitPro (`switch-dev`) com o **switch-mesa** (`switch-mesa` e `switch-libdrm_nouveau`, para o
OpenGL do app). Na nuvem: `tools/preparar-nuvem.sh` (raiz do repositório). No Windows: `docs/teste-s1.md`.

```bash
tools/compilar.sh switch   # preset "switch": build-switch/rhemu.nro e build-switch/rhemu-headless.nro
```

O alvo usa o `Switch.cmake` do próprio devkitPro (D-25). Saem:

- `rhemu.nro`: o app (SNES desde a S1, NES pelo tradutor desde a S2). Vai para
  `sdmc:/switch/rhemu/rhemu.nro`. Como mandar pelo nxlink e testar os 60 FPS: `docs/teste-s1.md`; o teste
  de 10 minutos de NES com o modo de comparação: `docs/teste-s2.md`.
- `rhemu-headless.nro`: o front-end de testes da Fase 1. Lê os argumentos de
  `sdmc:/switch/rhemu/headless.txt` (um por linha) e roda o núcleo "teste" se o arquivo não existir.

## Testes

| Teste | O que confere |
|---|---|
| `teste_ir` | 3.000 blocos aleatórios da IR: interpretador × otimizador (2 níveis) × gerador nativo. Registradores, memória, ordem das escritas e próximo PC têm que bater. |
| `teste_6502` | Teste funcional público do 6502 (Klaus Dormann, inclui modo decimal) pelo interpretador da IR, pelo gerador nativo, com cache frio + reotimizador e com o cache lido do disco; os ciclos têm que bater entre todos. Também confere que um cache de outra versão do tradutor é descartado. |

Os arquivos de teste de terceiros (o teste do 6502 do Klaus Dormann, e, desde a S2, o `nestest` e os
`instr_test-v5` do NES) são baixados por `tests/baixar-externos.sh` (sha256 conferido) para
`tests/externos/`, que fica fora do git. Sem eles, o `teste_6502`, o `teste_jit` e o `teste_nes` são
pulados (código 77), e o caso de NES do `teste_app` também.

| Teste | O que confere |
|---|---|
| `core` | `teste_core`: regras de nome de thread, ajustes em camadas, trapaças `.cht`, estados (cabeçalho, corrompido, cortado, estado cru antigo, nomes dos slots), gravação atômica, reamostrador (44,1→48 kHz: frequência, amplitude e quantidade), velocidade (1,5× = 3 rodadas a cada 2 quadros, orçamento do Máximo); núcleo próprio "teste" e núcleo libretro de teste: determinismo, estado no meio volta aos mesmos quadros, estado em arquivo, `.srm`, opção muda a imagem; medidor separa EE, VU1 e GS por thread. |
| `headless-teste` | `rhemu-headless` com o núcleo "teste" por 10 s de jogo: o hash final tem que ser `6d1e52e838002f5e` (igual no x86-64 e no ARM64). |
| `snes` | `teste_snes`: monta um cartucho de SNES próprio (32 KB, LoROM, 2 KB de SRAM com bateria; não há jogos no repositório) e confere o núcleo LakeSnes: quadros 512×480, som a 48 kHz, determinismo, estado salvo e carregado, entrada chegando ao jogo, SRAM e recusa de arquivo que não é de SNES. Grava o cartucho para os testes seguintes. |
| `app` | `teste_app`: a lógica do `rhemu.nro` com uma plataforma falsa. Confere as pastas (`bios/` e `cache/` vazias), a tela de texto com acentos, o aviso do modo applet, a lista → jogo → pausa → salvar estado → sair, o `.srm` gravado ao sair, o jogo inicial com limite de quadros e o erro com jogo inexistente. |
| `headless-snes` | `rhemu-headless --nucleo snes` com o cartucho de teste por 10 s e um roteiro de botões: o hash final tem que ser `72c84029ad679531` (igual no x86-64 e no ARM64). |
| `jit` | `teste_jit` (S2): 3.000 blocos de IR aleatória (otimizada × sem otimizar; no ARM64, gerador × interpretador da IR); o modo de comparação acha um tradutor sabotado; o nestest pelo interpretador de referência contra o `nestest.log` (8.991 linhas) e depois pelo executor com a comparação; o teste do Klaus Dormann pelo executor (com e sem ligação de blocos, e pelo interpretador). Sem as ROMs, é pulado (77). |
| `nes` | `teste_nes` (S2): `instr_test-v5` `official_only` pelo interpretador, pela IR e pelo tradutor, e `official_only` + `all_instrs` com o modo de comparação ligado (resultado em $6000 = 0); o mesmo hash (imagem, RAM e registradores) entre a IR e o tradutor em 1.854 quadros (D-53); estado salvo e carregado volta ao mesmo hash. Sem as ROMs, é pulado (77). |
| `headless-libretro` | `rhemu-headless` com o núcleo libretro de teste, `--opcao`, `--entrada`, `--regras` e o medidor; confere a soma do perfil interno imitado (`SPU2 mix`). |
