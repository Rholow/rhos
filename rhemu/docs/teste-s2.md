# Teste da Fase S2: um jogo de NES por 10 minutos no Switch, com o modo de comparação ligado

Este é o passo a passo para gerar o `rhemu.nro` no seu PC (`C:\RhOS\rhemu`), mandar ao Switch pelo
**nxlink** e jogar um jogo de NES por **10 minutos** com o **modo de comparação** ligado. O documento
também diz onde fica o log.

O que a S2 entrega:

- **O tradutor universal** (`src/core/jit`): a IR comum, o gerador ARM64 (pela `jitCreate` da libnx) e a
  ligação direta entre blocos.
- **O primeiro tradutor de entrada:** o 6502 do NES.
- **O modo de comparação:** roda o interpretador e o tradutor lado a lado e para na primeira diferença de
  registrador ou memória (decisoes.md, D-44 a D-55).
- **Um núcleo de NES próprio** para ter o que comparar: mappers 0, 1, 2, 3, 4 e 7, ou seja, NROM, MMC1,
  UxROM, CNROM, MMC3 e AxROM.

> Nesta sessão na nuvem, o `rhemu.nro` **compilou**, mas **não rodou num Switch**.
>
> O gerador ARM64 rodou no ARM64 Linux pelo qemu e passou em três testes, com a comparação ligada:
> nestest, o teste do Klaus Dormann e os `instr_test-v5` do blargg.
>
> O núcleo de NES rodou no PC e passou nos `instr_test` em três modos: interpretador, IR e tradutor com
> comparação. Este teste confere o que só o Switch mostra: a `jitCreate` de verdade, a velocidade e um
> jogo comercial (pendencias.md, P-11).

## 1. Gerar o `rhemu.nro`

O devkitPro é o mesmo da S1 (docs/teste-s1.md, passo 1). No MSYS2 do devkitPro:

```bash
cd /c/RhOS/rhemu
```

```bash
export DEVKITPRO=/opt/devkitpro
```

```bash
tools/compilar.sh switch
```

O script **apaga a `build-switch/` antiga** e gera `build-switch/rhemu.nro`. Nenhuma build vai para o
GitHub.

## 2. Preparar o cartão SD

1. Ponha o seu jogo de NES (`.nes`, cópia do seu cartucho) em `sdmc:/switch/rhemu/jogos/nes/`.
   - O RH-Emu cria essa pasta sozinho na primeira vez que abre, junto com `saves/nes/` e `estados/nes/`.
   - Jogos nunca vão para o GitHub nem para a nuvem.
2. Escolha um jogo de um destes mappers: 0, 1, 2, 3, 4 ou 7. Quase todos os jogos conhecidos de NES estão
   nesses mappers.
   - Se o mapper não for suportado, o app avisa ao abrir: `mapper N ainda não suportado`.
   - Para o teste valer mais, prefira um jogo de **MMC3** (mapper 4). Ele troca de banco o tempo todo e
     usa o IRQ por linha, então testa a troca de bancos, a invalidação de blocos e as interrupções.

## 3. Mandar ao Switch com o modo de comparação

1. **No Switch**, abra o Homebrew Menu **por um jogo**: segure **R** enquanto abre um jogo instalado.
   Pelo Álbum, a `jitCreate` pode não ter a memória de que precisa.
2. No Homebrew Menu, aperte **Y** (netloader) e anote o IP que aparece.
3. **No PC**, no MSYS2 do devkitPro, troque o IP e o nome do jogo pelos seus:

   ```bash
   nxlink -s -a 192.168.0.50 -p switch/rhemu/rhemu.nro build-switch/rhemu.nro -- "Meu Jogo.nes" --comparar --segundos 600
   ```

   - Os argumentos do app vêm depois de `--`:
     - o jogo: só o nome procura em `sdmc:/switch/rhemu/jogos/nes/`, pela extensão `.nes`;
     - `--comparar`: liga o modo de comparação desde o primeiro quadro;
     - `--segundos 600`: o app fecha sozinho depois de **10 minutos** de jogo e grava o resumo.
   - `--cpu tradutor|ir|interpretador` é opcional e escolhe a CPU. O padrão é `tradutor`, que no Switch é
     o gerador ARM64.

**Sem o nxlink:** abra o RH-Emu pelo Homebrew Menu (aberto por um jogo) e escolha o jogo. Na lista, os
jogos de NES aparecem marcados com **NES**. Depois abra o menu de pausa (**−** e **+** juntos) e ligue
**"Comparar tradutor e interpretador: sim"**. A comparação começa no próximo quadro. Jogue 10 minutos
pelo relógio e feche pelo menu de pausa (*Sair do RH-Emu*).

## 4. Jogar 10 minutos

Jogue normalmente: passe de fase, abra menus, morra, pause o jogo. Quanto mais partes do jogo rodarem,
mais código o modo de comparação confere.

- **Logo ao abrir**, o log mostra estas duas linhas:

  ```
  NES: CPU tradutor (padrão), modo de comparação LIGADO
  Jogo: sdmc:/switch/rhemu/jogos/nes/Meu Jogo.nes (núcleo nes rhemu S2, 256x240, 60,099 Hz, ...)
  ```

- **A cada 60 s de jogo**, o log ganha uma linha `Status` assim:

  ```
  Status (60 s de jogo): NES: quadro 3606, CPU tradutor com comparação, PC=C1A2, ciclos ... Motor: tradutor (ARM64); memória executável: jitCreate (CodeMemory); blocos: ... traduzidos, ... ; ligações: ...; ... fatias comparadas: ... (... instruções)
  ```

  Confira três coisas nela:
  - **`Motor: tradutor (ARM64)`**: o gerador está rodando. Se aparecer
    `tradutor (IR interpretada)` com `memória executável: nenhuma`, a `jitCreate` falhou e o app seguiu
    com a IR interpretada. Anote isso; foi aberto pelo Álbum?
  - **`fatias comparadas`** subindo a cada minuto: a comparação está ligada.
  - **`ligações`** acima de zero: a ligação direta entre blocos está funcionando.

- **A cada 5 s**, a linha de FPS da S1 continua aparecendo. A comparação roda a CPU duas vezes, então o
  FPS pode cair. Para o teste da S2, o que vale é a comparação, e não os 60 FPS. Anote o FPS médio mesmo
  assim.

## 5. Onde fica o log

- **`sdmc:/switch/rhemu/log.txt`** é o log desta vez. Cada linha é gravada no cartão na hora, então ele vai
  até onde o app chegou, mesmo se travar. Com o nxlink (`-s`), as mesmas linhas aparecem na janela do PC.
- **`sdmc:/switch/rhemu/log-anterior.txt`** é o log da vez anterior. O `log.txt` recomeça a cada
  abertura.
- **`sdmc:/switch/rhemu/comparacao-<nome do jogo>.txt`** só existe se o modo de comparação **achou uma
  diferença**. Veja o passo 6.

## 6. Como ler o resultado

### Passou

Depois de 10 minutos o app fecha sozinho, ou você fecha pelo menu. No fim do log aparecem estas linhas:

```
Tempo do teste acabou.
RESUMO portátil: 600 s medidos, FPS médio ...
Status final: NES: quadro 36059, CPU tradutor com comparação, ... Motor: tradutor (ARM64); ... fatias comparadas: ...
Jogo fechado depois de 36059 quadros (600,0 s).
```

O teste passou quando:

- não há nenhuma linha `COMPARAÇÃO: DIFERENÇA`;
- não existe o arquivo `comparacao-<jogo>.txt`;
- o `Status final` diz `Motor: tradutor (ARM64)`.

### Achou uma diferença

O jogo **para na hora** e a tela mostra **"Diferença entre o tradutor e o interpretador"** com o
relatório. Cima e baixo rolam o texto, **A** volta à lista e **+** sai. O app **não fecha sozinho** nessa
tela, mesmo com `--segundos`, para você ver.

O mesmo relatório vai para dois lugares:

- `sdmc:/switch/rhemu/comparacao-<jogo>.txt`;
- o `log.txt`, depois da linha `COMPARAÇÃO: DIFERENÇA ENTRE TRADUTOR E INTERPRETADOR no quadro N`.

Ele traz:

- **o motivo**: registradores diferentes, memória diferente, acesso diferente ou ciclos diferentes;
- **os três estados**: o começo da fatia, onde o tradutor terminou e onde o interpretador terminou;
- **as últimas 24 instruções** do interpretador, desmontadas, com os registradores antes de cada uma;
- **os acessos à memória e aos chips** que o tradutor gravou na fatia;
- **a IR do bloco** onde a fatia começou.

É tudo de que eu preciso para achar o erro. Mande o arquivo `comparacao-<jogo>.txt` e o nome do jogo.

### Outros resultados

| O que aconteceu | O que fazer |
|---|---|
| `Motor: tradutor (IR interpretada)` e `memória executável: nenhuma` | A `jitCreate` falhou. Confira se abriu por um jogo (segurando R), e não pelo Álbum, e mande o log |
| O app fecha ou trava no meio | Mande o `log.txt`; a última linha `Status` mostra até onde chegou |
| Imagem ou som estranhos, mas sem diferença na comparação | A CPU está certa; o problema é da PPU ou da APU, que ficam fora da comparação. Anote o jogo e o trecho |
| `mapper N ainda não suportado` | Escolha outro jogo, ou anote o mapper para uma próxima fase |

## 7. Controles do NES

| Switch | NES |
|---|---|
| A ou X | A |
| B ou Y | B |
| + / − | Start / Select |
| Direcional ou analógico esquerdo | Direcional |
| **− e + juntos** | Menu de pausa (com "Comparar tradutor e interpretador") |

## 8. O que mandar de volta

Mande:

- o nome do jogo e o mapper (aparece no log se não for suportado);
- o `Status final` e o `RESUMO` do log;
- se houver, o `comparacao-<jogo>.txt`.

Isso fecha a P-11 e diz se o próximo passo é corrigir o tradutor ou seguir para o próximo console.

## No PC, o mesmo teste sem o Switch

O front-end headless roda o mesmo núcleo com a comparação ligada. No PC, o tradutor é a IR interpretada,
porque o x86-64 só entra na P2:

```bash
./build/rhemu-headless --nucleo nes --jogo "C:/RhOS/jogos/Meu Jogo.nes" --segundos 600 --opcao comparar=1
```

Se a comparação achar uma diferença, ele grava `comparacao.txt` na pasta de saída e sai com o código 1.
Os testes automáticos estão em `ctest` (`nes`, `jit` e `app`) e usam as ROMs de teste baixadas por
`tests/baixar-externos.sh`.
