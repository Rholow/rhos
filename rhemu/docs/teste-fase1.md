# Teste da Fase 1 no PC: God of War com o medidor ligado

> **Histórico, só consulta.** Desde 17/12/2026 o dono não roda nada no PC e não testa no Switch entre
> fases. O único teste no console é o [`teste-final.md`](teste-final.md), feito uma vez depois da release
> v0.1 do RH Pack (D-58).

Passo a passo para rodar o God of War no `rhemu-headless`, no seu PC com Windows, com o medidor ligado. O
headless roda o jogo **sem janela** por 60 segundos de jogo e grava o hash de cada quadro. O medidor grava,
**por quadro**, quanto tempo foi para **EE**, **VU1**, **GS** e **áudio**.

Tudo fica dentro de `C:\RhOS\rhemu`. O núcleo do PS2 de lá (LRPS2) **não vai para o GitHub**. A **BIOS** e o
**jogo** também não: as pastas `bios/`, `nucleos/` e `logs/` e os arquivos `.iso`, `.bin` da BIOS e `.dll`
ficam fora do git (`.gitignore`).

> **O que foi testado nesta sessão:**
> - No Linux, o `rhemu-headless` e o medidor rodaram com núcleos de teste, no PC (x86-64) e em ARM64. O
>   ARM64 é o mesmo processador do Switch, testado pelo qemu.
> - O LRPS2 do commit fixado, com o patch e o `-DPROFILER=ON`, compilou no Linux e carregou no RH-Emu. Ele
>   se apresenta como **"ParaLLEl PS2 v2.0.0-fc64d5527"** e aceitou as opções. Sem BIOS, parou com a mensagem
>   certa. O jogo em si não rodou, porque a BIOS e a ISO nunca vêm para a nuvem.
> - Para Windows, o código só foi **compilado** (MinGW), não rodado (`decisoes.md`, D-33). Se algum passo
>   abaixo der erro, anote a mensagem: ela vira a pendência P-7.

## 0. Uma vez só: programas

1. **Visual Studio 2022 Community** (ou "Build Tools for Visual Studio 2022"), com a carga de trabalho
   **"Desenvolvimento para desktop com C++"**. Ela já traz o CMake e o Ninja. O LRPS2 também compila com ele.
2. **Git for Windows** (git-scm.com), se ainda não tiver.

Todos os comandos abaixo são digitados no **"x64 Native Tools Command Prompt for VS 2022"** (procure no menu
Iniciar). É o prompt que já sabe onde estão o compilador, o CMake e o Ninja.

## 1. Compilar o RH-Emu

Com o código do `main` já em `C:\RhOS\rhemu` (como você faz à noite):

```bat
cd /d C:\RhOS\rhemu
if exist build rmdir /s /q build
cmake --preset pc
cmake --build build
ctest --test-dir build --output-on-failure
```

- A primeira linha com `rmdir` apaga a build antiga, como manda a regra do projeto.
- O `ctest` deve mostrar `core`, `headless-teste`, `headless-libretro` e `ir` como **Passed**. O teste `6502`
  pode sair como **Skipped**, porque o arquivo dele é baixado por um script bash. Isso é normal.
- O programa fica em `C:\RhOS\rhemu\build\rhemu-headless.exe`.

**Se o Visual Studio não compilar o RH-Emu** (plano B, D-33): instale o MSYS2 (msys2.org). No terminal
"MSYS2 UCRT64", rode:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
```

```bash
cd /c/RhOS/rhemu
```

```bash
cmake --preset pc && cmake --build build && ctest --test-dir build --output-on-failure
```

## 2. Compilar o núcleo do PS2 (LRPS2) com o patch do RH-Emu

O núcleo vem da **página original** (github.com/libretro/ps2), no commit fixado `fc64d55`.

O patch `patches/lrps2/0001-rhemu-nomes-das-threads.patch` só **dá nome às threads**: "EE", "MTVU" (o VU1) e
"GS-SW". Sem ele, no Windows as threads do núcleo ficam sem nome, e o medidor não sabe separar o EE do VU1.

O `-DPROFILER=ON` liga o perfil interno do LRPS2, que separa o **som (SPU2)**. O SPU2 roda dentro da thread do
EE, e o tempo por thread não consegue separar ele.

```bat
cd /d C:\RhOS\rhemu
if not exist nucleos mkdir nucleos
cd nucleos
git clone -c core.autocrlf=false -c core.eol=lf https://github.com/libretro/ps2 lrps2
cd lrps2
git checkout fc64d5527a76772954cf6f062df4d3ea113e0208
git submodule update --init --recursive
git apply ..\..\patches\lrps2\0001-rhemu-nomes-das-threads.patch
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROFILER=ON
cmake --build build
dir /s /b build\*libretro*.dll
```

- O `git apply` não mostra nada quando dá certo. Se ele reclamar, confira se o clone foi feito com os dois
  `-c` da linha do `git clone` (o patch precisa das quebras de linha do Linux).
- A compilação leva vários minutos.
- O último comando mostra onde ficou a DLL. O nome deve ser `pcsx2_libretro.dll`. Copie para a pasta `nucleos`:

```bat
copy /y <caminho que o dir mostrou> C:\RhOS\rhemu\nucleos\pcsx2_libretro.dll
```

## 3. BIOS e jogo

- **BIOS do seu PS2** (a mesma que você usa no RhOS): copie para `C:\RhOS\rhemu\bios\pcsx2\bios\`. O LRPS2
  procura nessa subpasta da pasta do sistema, e a pasta do sistema do RH-Emu é `bios\`. Se houver mais de uma
  BIOS, ele usa a primeira. Para escolher outra, use `--opcao "pcsx2_bios=<nome do arquivo>"`.
- **Jogo:** a sua ISO (ou CHD) do God of War, em qualquer pasta. Se quiser comparar com o número do RhOS (P-5),
  use o **God of War II**.

## 4. Rodar com o medidor

```bat
cd /d C:\RhOS\rhemu
build\rhemu-headless.exe --nucleo nucleos\pcsx2_libretro.dll --jogo "D:\Jogos\PS2\God of War II.iso" --segundos 60 --medidor --entrada docs\exemplos\roteiro-pular-abertura.txt
```

(troque `D:\Jogos\PS2\God of War II.iso` pelo caminho da sua ISO.)

- "60 segundos" são **60 segundos de jogo** (cerca de 3.596 quadros em NTSC), não de relógio. Por isso o
  hash sai igual toda vez. Com o GS em software, o PC pode levar mais que 60 s. A cada 5 s aparece
  `quadro N de 3596 (X quadros/s)`.
- O RH-Emu já liga sozinho, para o headless (dá para trocar com `--opcao chave=valor`):
  - `pcsx2_renderer = Software (SW)`: o GS em software, já que o headless não tem janela nem GPU, e a imagem
    sai igual em qualquer PC;
  - `pcsx2_mtvu = enabled`: o VU1 numa thread própria, como no Switch;
  - `pcsx2_fastboot = enabled`.
- O `--entrada` aperta START e × de 5 em 5 segundos para sair dos vídeos de abertura. Sem ele, os 60 s ficam
  nos vídeos, que medem o decodificador de vídeo (IPU) e não o jogo.

### Medida justa, dentro do jogo (opcional)

O próprio LRPS2 avisa: medir a partir da abertura mede os vídeos, não o jogo. A medida justa começa de um
**estado salvo no meio do jogo**:

1. Abra o God of War no **RetroArch** com a **mesma** `pcsx2_libretro.dll` (copie para a pasta `cores` do
   RetroArch).
2. Jogue até o trecho que você usa no RhOS e salve um estado (F2). O arquivo fica em
   `RetroArch\states\...\God of War II.state`.
3. Rode o headless com `--estado`, sem o roteiro:

```bat
build\rhemu-headless.exe --nucleo nucleos\pcsx2_libretro.dll --jogo "D:\Jogos\PS2\God of War II.iso" --estado "C:\RetroArch\states\God of War II.state" --segundos 60 --medidor
```

O RH-Emu lê o estado do RetroArch como está (sem o cabeçalho do RH-Emu, D-32).

## 5. Onde fica o log

No fim, o programa mostra o resumo e a linha:

```
Resultado em: C:\RhOS\rhemu\logs\20261218-213000-God of War II
```

A pasta é `C:\RhOS\rhemu\logs\<data>-<hora>-<nome do jogo>\`, uma nova a cada execução, com:

| Arquivo | O que tem |
|---|---|
| `resumo.txt` | **O principal.** Núcleo, jogo, quadros, quadros/s sem limite, **% da velocidade real**, hash final, opções usadas e de onde veio cada uma, a tabela do medidor (média, mediana, p99 e pior, em ms por quadro, para `EE`, `VU1`, `GS`, `audio`, `outros` e `frontend`), a lista das threads com o tempo de cada uma e o **perfil interno** do LRPS2 (zona `SPU2 mix` = som). |
| `medidor.csv` | Uma linha por quadro: `quadro, quadro_ms, EE_ms, VU1_ms, GS_ms, audio_ms, outros_ms, frontend_ms, hash`. Abre no Excel (separador vírgula, decimal ponto). |
| `hashes.txt` | O hash de cada quadro e o `final`. |
| `registro.txt` | As mensagens do núcleo, inclusive as linhas `[profile]` do perfil interno a cada 60 quadros. |
| `ultimo-quadro.bmp` | A imagem do último quadro, para conferir de olho que o jogo desenhou. |

### Como ler

- **`EE`, `VU1`, `GS`** são tempo de **CPU** de cada parte no quadro. Como rodam em threads diferentes ao mesmo
  tempo, a soma pode passar do tempo do quadro (`quadro_ms`). O mais lento manda.
- **`audio`** na tabela do medidor só pega threads de som próprias (o LRPS2 não tem). O som do PS2 de verdade
  está em **`SPU2 mix`**, no "Perfil interno do núcleo" do `resumo.txt`, em ms por quadro, e esse tempo está
  **dentro** do EE.
- **`frontend`** é o tempo do próprio RH-Emu (hash e cópia do som). Deve ser pequeno.
- **`outros`** são threads sem nome conhecido. Se `EE` e `VU1` vierem zerados e `outros` alto, o patch do
  passo 2 não entrou (a lista de threads mostra "(sem nome)").
- Para conferir que nada mudou entre duas execuções, o **hash final** tem que ser o mesmo. Rode de novo com
  `--esperado <hash>`: o programa sai com código 1 se for diferente.

### Problemas comuns

| Mensagem | O que fazer |
|---|---|
| `não consegui carregar ...pcsx2_libretro.dll (erro 126)` | Falta uma DLL que o núcleo usa. Rode o comando no mesmo prompt do Visual Studio, ou copie as DLLs que a build do LRPS2 gerou junto para a pasta `nucleos`. |
| `o núcleo ParaLLEl PS2 não carregou o jogo (veja o registro: BIOS faltando?)` e, acima, `Could not find any valid PS2 BIOS File in "...\bios/pcsx2/bios"` | Confira a BIOS em `C:\RhOS\rhemu\bios\pcsx2\bios\` (rode o comando de dentro de `C:\RhOS\rhemu`). |
| `o núcleo pediu GPU (SET_HW_RENDER)` no registro | Alguém trocou o `pcsx2_renderer`. Deixe `Software (SW)`, que é o padrão do headless. |
| Muito lento | Normal com o GS em software. Para um teste curto, use `--segundos 10`. |

Para ver todas as opções do programa: `build\rhemu-headless.exe --ajuda`.
