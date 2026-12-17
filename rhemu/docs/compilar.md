# Como compilar e testar o RH-Emu

Tudo sai em `rhemu/build*/` (fora do git). `tools/compilar.sh` apaga a build anterior antes de gerar
a nova.

## PC (Linux; no Windows, o mesmo pelo CMake com Visual Studio 2022 ou MSYS2/MinGW)

Precisa de: CMake ≥ 3.20, Ninja, um compilador C++20 (GCC 13+, Clang 16+ ou MSVC 2022), `curl`.

```bash
cd rhemu
tools/compilar.sh          # build/ + testes
```

No Windows (`C:\RhOS\rhemu`), num "Developer PowerShell":

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

(o `tests/baixar-externos.sh` precisa de bash; no Windows, rode pelo Git Bash ou baixe o arquivo
indicado nele para `tests/externos/`.)

## ARM64 (o mesmo gerador do Switch), testado no PC pelo qemu

Precisa de: `g++-aarch64-linux-gnu` e `qemu-user` (Ubuntu: `apt install g++-aarch64-linux-gnu qemu-user`).

```bash
tools/compilar.sh arm64    # build-arm64/, testes rodam pelo qemu-aarch64
```

Compila com `-mcpu=cortex-a57 -mno-outline-atomics` (a CPU do Switch, sem instruções LSE).

## Switch (`rhemu.nro`) — a partir da S1

Precisa do devkitPro (`switch-dev`). Na nuvem: `tools/preparar-nuvem.sh` (raiz do repositório).
O `Makefile` do `.nro` entra na S1.

## Testes

| Teste | O que confere |
|---|---|
| `teste_ir` | 3.000 blocos aleatórios da IR: interpretador × otimizador (2 níveis) × gerador nativo. Registradores, memória, ordem das escritas e próximo PC têm que bater. |
| `teste_6502` | Teste funcional público do 6502 (Klaus Dormann, inclui modo decimal) pelo interpretador da IR, pelo gerador nativo, com cache frio + reotimizador e com o cache lido do disco; os ciclos têm que bater entre todos. Também confere que um cache de outra versão do tradutor é descartado. |

O arquivo do teste do 6502 é baixado por `tests/baixar-externos.sh` (sha256 conferido) para
`tests/externos/`, que fica fora do git. Sem ele, o `teste_6502` é pulado (código 77).
