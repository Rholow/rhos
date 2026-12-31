# Como compilar e testar o RH-Emu

Tudo sai em `rhemu/build*/` (fora do git). `tools/compilar.sh` apaga a build anterior antes de gerar
a nova.

**Na nuvem e no GitHub Actions** (o dono não roda nada no PC): `tools/testar-ci.sh` compila e testa no PC
(x86-64), no ARM64 pelo qemu e no Windows (só compila); `tools/testar-ci.sh switch` gera o `.nro`. Ele falha
com qualquer aviso de compilação, qualquer teste falhando, os testes `cache` e `preconverter` pulados no ARM64, ou chave,
firmware, BIOS, jogo, ROM, ISO ou NSP no git. O workflow `.github/workflows/rhemu.yml` (na raiz do
repositório) roda esse script a cada push no `main` que mexe em `rhemu/`, sem gerar artefato nem release: em um job o
`pc-windows`, em outro o `arm64` (D-407).

## PC (Linux e Windows)

Precisa de: CMake ≥ 3.20, Ninja, um compilador C++20 (GCC 13+, Clang 16+ ou MSVC 2022), `curl`.

```bash
cd rhemu
tools/compilar.sh          # build/ + testes (preset "pc")
```

No Windows, só para referência (nada roda no PC do dono: o Actions já compila o Windows pelo MinGW), no
"x64 Native Tools Command Prompt for VS 2022":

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
OpenGL do app). Na nuvem: `tools/preparar-nuvem.sh` (raiz do repositório). No Actions: a imagem `devkitpro/devkita64` já traz tudo.

```bash
tools/compilar.sh switch   # preset "switch": build-switch/rhemu.nro e build-switch/rhemu-headless.nro
```

O alvo usa o `Switch.cmake` do próprio devkitPro (D-25). Saem:

- `rhemu.nro`: o app (SNES desde a S1, NES pelo tradutor desde a S2). Vai para
  `sdmc:/switch/rhemu/rhemu.nro`. O teste no Switch é um só, feito uma vez depois da
  release v0.1 do RH Pack, sem PC nem nxlink: `docs/teste-final.md`.
- `rhemu-headless.nro`: o front-end de testes da Fase 1. Lê os argumentos de
  `sdmc:/switch/rhemu/headless.txt` (um por linha) e roda o núcleo "teste" se o arquivo não existir.

## Testes

| Teste | O que confere |
|---|---|
| `teste_ir` | 3.000 blocos aleatórios da IR: interpretador × otimizador (2 níveis) × gerador nativo. Registradores, memória, ordem das escritas e próximo PC têm que bater. |
| `teste_6502` | Teste funcional público do 6502 (Klaus Dormann, inclui modo decimal) pelo interpretador da IR, pelo gerador nativo, com cache frio + reotimizador e com o cache lido do disco; os ciclos têm que bater entre todos. Também confere que um cache de outra versão do tradutor é descartado. |

Os arquivos de teste de terceiros (o teste do 6502 do Klaus Dormann, desde a S2 o `nestest` e os
`instr_test-v5` do NES, e desde a S3 o `240pee.nes`, a 240p test suite do NES, licença zlib) são baixados por `tests/baixar-externos.sh` (sha256 conferido) para
`tests/externos/`, que fica fora do git. Sem eles, o `teste_6502`, o `teste_jit` e o `teste_nes` são
pulados (código 77), e o caso de NES do `teste_app` também.

| Teste | O que confere |
|---|---|
| `core` | `teste_core`: regras de nome de thread, ajustes em camadas, trapaças `.cht`, estados (cabeçalho, corrompido, cortado, estado cru antigo, nomes dos slots), gravação atômica, reamostrador (44,1→48 kHz: frequência, amplitude e quantidade), velocidade (1,5× = 3 rodadas a cada 2 quadros, orçamento do Máximo); núcleo próprio "teste" e núcleo libretro de teste: determinismo, estado no meio volta aos mesmos quadros, estado em arquivo, `.srm`, opção muda a imagem; medidor separa EE, VU1 e GS por thread. |
| `headless-teste` | `rhemu-headless` com o núcleo "teste" por 10 s de jogo: o hash final tem que ser `6d1e52e838002f5e` (igual no x86-64 e no ARM64). |
| `snes` | `teste_snes`: monta um cartucho de SNES próprio (32 KB, LoROM, 2 KB de SRAM com bateria; não há jogos no repositório) e confere o núcleo LakeSnes: quadros 512×480, som a 48 kHz, determinismo, estado salvo e carregado, entrada chegando ao jogo, SRAM e recusa de arquivo que não é de SNES. Grava o cartucho para os testes seguintes. |
| `app` | `teste_app`: a lógica do `rhemu.nro` com uma plataforma falsa. Confere as pastas (`bios/` e `cache/` vazias), a tela de texto com acentos, o aviso do modo applet, a lista → jogo → pausa → salvar estado → sair, o `.srm` gravado ao sair, o jogo inicial com limite de quadros, o erro com jogo inexistente e a tela Biblioteca (S3b): Pré-converter em pausa na bateria e liberado no dock, o marcador `preconversao.txt` e o Otimizar. |
| `headless-snes` | `rhemu-headless --nucleo snes` com o cartucho de teste por 10 s e um roteiro de botões: o hash final tem que ser `6c198a7cd5ec1e09` (igual no x86-64 e no ARM64; desde a D-177 a saída tem 256x224, e o `headless-snes-fixa` confere o antigo `72c84029ad679531` com `saida=fixa`). |
| `jit` | `teste_jit` (S2): 3.000 blocos de IR aleatória (otimizada × sem otimizar; no ARM64, gerador × interpretador da IR); o modo de comparação acha um tradutor sabotado; o nestest pelo interpretador de referência contra o `nestest.log` (8.991 linhas) e depois pelo executor com a comparação; o teste do Klaus Dormann pelo executor (com e sem ligação de blocos, e pelo interpretador). Sem as ROMs, é pulado (77). |
| `nes` | `teste_nes` (S2): `instr_test-v5` `official_only` pelo interpretador, pela IR e pelo tradutor, e `official_only` + `all_instrs` com o modo de comparação ligado (resultado em $6000 = 0); o mesmo hash (imagem, RAM e registradores) entre a IR e o tradutor em 1.854 quadros (D-53); estado salvo e carregado volta ao mesmo hash. Sem as ROMs, é pulado (77). |
| `cache` | `teste_cache` (S3): o arquivo do cache (gravar e ler de volta, versão diferente e arquivo cortado ou trocado = descartado, limite tira os blocos velhos, meia-vida do uso, sessão), a thread otimizando na ordem de uso, a ROM livre `240pee.nes` duas vezes (a 2ª instala tudo antes da 1ª tela, não traduz nada e termina igual) e uma ROM de estresse gerada pelo teste duas vezes: a 2ª com **menos quadros acima de 33 ms**. Essa comparação é exigida no ARM64 pelo qemu com a IR interpretada (D-65); no x86 ela só é medida. |
| `preconverter` | `teste_preconverter` (S3b): o leitor de jogos com imagens montadas pelo teste (NES, SNES, GBA, Mega Drive, PS1 em ISO e BIN/CUE, PS2 com módulos IRX e IOPRP, PSP, Saturn, Dreamcast em GDI); a pré-conversão da `240pee.nes` (a maioria dos blocos usados vem dela e o jogo termina igual); a pré-conversão com pausas igual à de uma vez; o Otimizar jogos; e a ROM de estresse sem e com pré-conversão: pré-convertida, **menos quadros acima de 33 ms** em 1 minuto de jogo, exigido no ARM64 pelo qemu com a IR interpretada (D-70); no x86, 2 minutos medidos. |
| `ee`, `vu` | S6: programas aleatórios do EE (com MMI e FPU) e microprogramas das VUs, tradutor contra interpretador |
| `iop` | S6: os 23 módulos do IOP do ps2autotests, com a saída de um PS2 de verdade |
| `ps2-cpu` … `ps2-vu`, `ps2-*-thread` | S6: programas do ps2autotests, com a saída de um PS2 de verdade e o modo de comparação; as diferenças conhecidas ficam em `tests/ps2_conhecidos.txt`; `-thread` = com a VU1 e o GS na thread deles |
| `ps2-disco` | S6: o console inteiro com um disco nosso (`tests/dados/ps2-disco.c`): imagem, som, controle e leitura do disco |
| `gs-placa` | S6: o sombreador do GS no OpenGL por software do Mesa contra o desenhista por software |
| `headless-libretro` | `rhemu-headless` com o núcleo libretro de teste, `--opcao`, `--entrada`, `--regras` e o medidor; confere a soma do perfil interno imitado (`SPU2 mix`). |
