# Teste da Fase S1 — `rhemu.nro` no Switch, a 60 FPS no portátil e na TV

> **Histórico, só consulta.** Desde 17/12/2026 o dono não roda nada no PC e não testa no Switch entre
> fases. O único teste no console é o [`teste-final.md`](teste-final.md), feito uma vez depois da release
> v0.1 do RH Pack (D-58).

Passo a passo para gerar o `rhemu.nro` no seu PC (`C:\RhOS\rhemu`), mandar ao Switch pelo **nxlink** e
conferir se o SNES roda a 60 FPS no modo portátil e na TV.

O que a S1 entrega: o app `rhemu.nro` com lista de jogos de SNES, jogo, menu de pausa (estado no slot 1,
FPS, reiniciar, voltar à lista, sair) e o contador de FPS na tela. O vídeo é OpenGL ES pelo switch-mesa, o
som é audren e os controles são HID. O log vai para o nxlink e para `sdmc:/switch/rhemu/log.txt`. O núcleo
de SNES é o LakeSnes, só interpretador (decisoes.md, D-35).

> Nesta sessão na nuvem o `rhemu.nro` **compilou**, mas **não rodou em um Switch**. A lógica do app rodou
> e passou nos testes do PC com uma plataforma falsa. O que só o Switch mostra (vídeo, som, controles,
> FPS de verdade, modo Álbum) é o que este teste confere (pendencias.md, P-9).

## 1. Instalar o devkitPro no Windows (uma vez)

1. Baixe o instalador **devkitProUpdater** da página oficial
   (github.com/devkitPro/installer/releases, o `.exe` mais novo) e instale em `C:\devkitPro`, marcando
   **Switch Development**.
2. Abra o atalho **MSYS2** do devkitPro (menu Iniciar → devkitPro → MSYS2) e instale o que o RH-Emu usa
   além do básico (vídeo OpenGL, CMake e Ninja):

   ```bash
   pacman -Syu --needed switch-dev switch-mesa switch-libdrm_nouveau cmake ninja git
   ```

   Se o `pacman` pedir para fechar a janela no meio (atualização do próprio MSYS2), feche, abra de novo e
   rode o mesmo comando.

**Plano B (WSL ou Docker):** no Ubuntu do WSL, rode `tools/preparar-nuvem.sh` da raiz do repositório,
que é o mesmo jeito usado na nuvem: o instalador oficial do `dkp-pacman` ou, se ele falhar, as imagens
`devkitpro/*` do Docker. Depois siga o passo 2 dentro do WSL, trocando `/c/RhOS/rhemu` por
`/mnt/c/RhOS/rhemu`.

## 2. Gerar o `rhemu.nro`

No MSYS2 do devkitPro:

```bash
cd /c/RhOS/rhemu
```

```bash
export DEVKITPRO=/opt/devkitpro
```

```bash
tools/compilar.sh switch
```

O script **apaga a `build-switch/` antiga** antes de gerar a nova. No fim ele lista:

- `build-switch/rhemu.nro`: o app, uns 6 MB, porque o switch-mesa vai dentro.
- `build-switch/rhemu-headless.nro`: o front-end de testes da Fase 1. Não é preciso para este teste.

Nenhuma build vai para o GitHub: `build-switch/` e `*.nro` estão no `.gitignore`.

Sem o script, os mesmos passos são:

```bash
cmake --preset switch && cmake --build build-switch
```

## 3. Preparar o cartão SD (uma vez)

1. Crie a pasta `sdmc:/switch/rhemu/jogos/snes/` e coloque nela os seus jogos de SNES (`.sfc` ou
   `.smc`). Na primeira vez que o RH-Emu abrir, ele mesmo cria:
   - `sdmc:/switch/rhemu/bios/` e `sdmc:/switch/rhemu/cache/` vazias (o SNES não usa BIOS);
   - `jogos/snes/`, `saves/snes/` e `estados/snes/`.
2. Os jogos são seus (cópia dos seus cartuchos) e **nunca** vão para o GitHub nem para a nuvem.

## 4. Mandar ao Switch pelo nxlink

O nxlink manda o `.nro` pela rede Wi-Fi e mostra o log no PC enquanto o app roda.

1. **No Switch**, abra o Homebrew Menu **por um jogo**, não pelo Álbum: segure **R** enquanto abre um
   jogo instalado na tela inicial. Pelo Álbum o app recebe só parte da memória; o RH-Emu avisa e pede para
   abrir por um título ou pelo forwarder.
2. No Homebrew Menu, aperte **Y** (netloader). A tela mostra o IP do Switch, por exemplo `192.168.0.50`.
3. **No PC**, no MSYS2 do devkitPro, troque o IP e o nome do jogo pelos seus:

   ```bash
   nxlink -s -a 192.168.0.50 -p switch/rhemu/rhemu.nro build-switch/rhemu.nro -- "Super Mario World.sfc" --segundos 120
   ```

   - `-s` deixa o nxlink esperando o log do app, que aparece nesta janela.
   - `-p switch/rhemu/rhemu.nro` grava o app no lugar certo do cartão (`sdmc:/switch/rhemu/rhemu.nro`).
     Assim ele também fica instalado para abrir depois pelo Homebrew Menu.
   - Depois de `--` vêm os argumentos do app:
     - o jogo: só o nome procura em `sdmc:/switch/rhemu/jogos/snes/`; um caminho com `sdmc:/` também
       serve;
     - `--segundos 120`: o app fecha sozinho depois de 2 minutos de jogo e grava o resumo.

     Sem argumentos, o app abre na lista de jogos.
   - Se o Windows perguntar sobre o firewall para o `nxlink.exe`, permita na **rede privada**. O log
     volta pela porta 28771.

## 5. Teste de 60 FPS no portátil e na TV

O contador no canto da tela mostra `60,0 FPS · núcleo 9,8 ms · portátil` (um exemplo), atualizado a cada
segundo. Ele liga e desliga no menu de pausa (**−** e **+** juntos → *Mostrar FPS*). A cada 5 segundos o
log ganha uma linha como esta:

```
FPS 60,00 | núcleo média 9,80 ms, pior 12,10 ms, 0 quadro(s) acima de 16,7 ms | som: fila 50%, faltas 0 | portátil
```

O FPS é medido de verdade: são os quadros mostrados por segundo de relógio, com o vsync da tela. "Núcleo" é
o tempo que o SNES emulado leva por quadro. Acima de 16,7 ms ele não cabe num quadro de 60 Hz.

### a) Portátil

1. Com o Switch **fora da base**, rode o comando do passo 4.
2. Jogue normalmente por 2 minutos, de preferência numa fase com bastante coisa na tela. O app fecha
   sozinho.
3. No fim do log aparece:

   ```
   RESUMO portátil: 120 s medidos, FPS médio 60,00, pior segundo 59,9 FPS, 100% dos segundos a 60 FPS (>= 59,5), núcleo 9,80 ms/quadro em média, pior quadro 12,10 ms, 0 quadros acima de 16,7 ms
   ```

### b) TV

1. Coloque o Switch **na base**, com a TV ligada, e repita o passo 4. O nxlink funciona na base pelo Wi-Fi.
2. No fim aparece `RESUMO TV: ...`.

Dá também para fazer os dois numa partida só: comece no portátil, coloque na base no meio do jogo e use
`--segundos 240`. O log marca `Modo mudou: portátil -> TV` e o resumo sai separado por modo.

### Como ler o resultado

| Resultado | O que quer dizer |
|---|---|
| FPS médio ≥ 59,5, 100% (ou quase) dos segundos a 60 FPS, `faltas 0` | **Passou**: roda a 60 FPS nesse modo |
| FPS perto de 30 e "núcleo" acima de 16,7 ms | O LakeSnes interpretado não cabe no tempo do quadro nesse jogo. Anote o jogo e o "núcleo" médio e pior; o caminho é o tradutor 65816 da S2 (D-35) |
| FPS 60, mas `faltas` subindo ou som picotado | Problema na fila de som (audren). Mande o log |
| Tela preta, app fecha ou trava | Mande o `log.txt`: cada linha é gravada no cartão na hora, então ele vai até onde o app chegou |

### Sem o nxlink

Abra o RH-Emu pelo Homebrew Menu (aberto por um jogo, segurando R) → **RH-Emu** → escolha o jogo. Jogue um
pouco em cada modo e feche pelo menu de pausa (**−** e **+** juntos → *Sair do RH-Emu*). O resumo fica em
`sdmc:/switch/rhemu/log.txt`. O log da vez anterior fica em `log-anterior.txt`.

## 6. Conferir o aviso do modo Álbum

Abra o Homebrew Menu **pelo Álbum** e abra o RH-Emu. Deve aparecer a tela **"Aberto pelo Álbum (modo
applet)"**, pedindo para abrir por um jogo (segurando R) ou pelo forwarder.

- **A** continua mesmo assim (o SNES cabe na memória menor).
- **+** sai.

O log mostra `ABERTO COMO APPLET (Álbum)` e a memória que o app recebeu.

## 7. Controles

| Switch | SNES |
|---|---|
| A, B, X, Y | A, B, X, Y (mesma posição) |
| L, R | L, R |
| + / − | Start / Select |
| Direcional ou analógico esquerdo | Direcional |
| **− e + juntos** | Menu de pausa |

Na lista: A joga, Y lê a pasta de novo, + sai. Na pausa: A escolhe, B volta ao jogo.

## 8. O que mandar de volta

Os dois `RESUMO` (portátil e TV), o nome dos jogos testados e, se algo deu errado, o
`sdmc:/switch/rhemu/log.txt`. Os números entram no `PLANO.md` e fecham a P-9.
