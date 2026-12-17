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

Precisa do devkitPro (`switch-dev`). Na nuvem: `tools/preparar-nuvem.sh` (raiz do repositório).

```bash
tools/compilar.sh switch   # preset "switch": build-switch/rhemu-headless.nro
```

O alvo usa o `Switch.cmake` do próprio devkitPro (D-25). Na Fase 1 sai o `rhemu-headless.nro`, que lê os
argumentos de `sdmc:/switch/rhemu/headless.txt` (um por linha) e roda o núcleo "teste" se o arquivo não
existir. O `rhemu.nro` (app) entra na S1.

## Testes

| Teste | O que confere |
|---|---|
| `teste_ir` | 3.000 blocos aleatórios da IR: interpretador × otimizador (2 níveis) × gerador nativo. Registradores, memória, ordem das escritas e próximo PC têm que bater. |
| `teste_6502` | Teste funcional público do 6502 (Klaus Dormann, inclui modo decimal) pelo interpretador da IR, pelo gerador nativo, com cache frio + reotimizador e com o cache lido do disco; os ciclos têm que bater entre todos. Também confere que um cache de outra versão do tradutor é descartado. |

O arquivo do teste do 6502 é baixado por `tests/baixar-externos.sh` (sha256 conferido) para
`tests/externos/`, que fica fora do git. Sem ele, o `teste_6502` é pulado (código 77).

| Teste | O que confere |
|---|---|
| `core` | `teste_core`: regras de nome de thread, ajustes em camadas, trapaças `.cht`, estados (cabeçalho, corrompido, cortado, estado cru antigo, nomes dos slots), gravação atômica, reamostrador (44,1→48 kHz: frequência, amplitude e quantidade), velocidade (1,5× = 3 rodadas a cada 2 quadros, orçamento do Máximo); núcleo próprio "teste" e núcleo libretro de teste: determinismo, estado no meio volta aos mesmos quadros, estado em arquivo, `.srm`, opção muda a imagem; medidor separa EE, VU1 e GS por thread. |
| `headless-teste` | `rhemu-headless` com o núcleo "teste" por 10 s de jogo: o hash final tem que ser `6d1e52e838002f5e` (igual no x86-64 e no ARM64). |
| `headless-libretro` | `rhemu-headless` com o núcleo libretro de teste, `--opcao`, `--entrada`, `--regras` e o medidor; confere a soma do perfil interno imitado (`SPU2 mix`). |
