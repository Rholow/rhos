# Teste final do RH-Emu no Switch (uma vez só, depois da release v0.1 do RH Pack)

Este é o **único** teste do RH-Emu no console. Ele é feito **uma vez**, com o sistema todo junto,
depois de instalar a **release v0.1 do RH Pack**. Entre as fases ninguém testa nada no Switch: cada fase
roda os testes dela na nuvem (PC e ARM64 pelo qemu) e **acrescenta aqui** o que só o Switch pode
mostrar (seção 6).

Não precisa de PC, de nxlink nem de devkitPro. Precisa só de:

- o Switch com o RH Pack v0.1 instalado;
- os seus jogos (cópias dos seus cartuchos);
- um jeito de copiar arquivos de e para o microSD: um celular com adaptador de microSD (USB-C/OTG) ou
  qualquer computador com leitor. Ele serve só para copiar arquivos; nada é instalado nele.

O RH-Emu vem no zip do RH Pack em `sdmc:/switch/rhemu/rhemu.nro`.

## 1. Pôr os jogos no microSD

O **RH Transfer** da v0.1 **não serve** para este passo. Ele só recebe arquivos para três destinos:
"Jogos para instalar" (`.nsp`), "Homebrew" (`.nro`) e "Temas". Não tem um destino para os jogos do
RH-Emu. Por isso, use o microSD:

1. Desligue o Switch: segure o botão **POWER** por 3 segundos → **Opções de energia** → **Desligar**.
2. Tire o microSD e ponha no leitor do celular ou do computador.
3. Copie os jogos para estas pastas. Crie as pastas se ainda não existirem: o RH-Emu também cria na
   primeira vez que abre.

   | Console | Pasta no microSD | Extensão |
   |---|---|---|
   | NES | `switch/rhemu/jogos/nes/` | `.nes` |
   | SNES | `switch/rhemu/jogos/snes/` | `.sfc` ou `.smc` |

   - **NES:** escolha **um** jogo de mapper 0, 1, 2, 3, 4 ou 7. Quase todos os jogos de NES conhecidos
     estão nesses mappers. Se puder, use um jogo de **MMC3** (mapper 4), que é o que mais exercita o
     tradutor: troca de banco o tempo todo e usa a interrupção por linha.
   - **SNES:** escolha **um** jogo pesado, com bastante coisa na tela.
4. Ponha o microSD de volta e ligue o Switch.

Os jogos ficam só no seu cartão. **Nunca** vão para o GitHub, para a nuvem ou para a release.

## 2. Como abrir o RH-Emu

| Jeito de abrir | Modo | Memória | `jitCreate` (tradutor ARM64) |
|---|---|---|---|
| **App fixo do RH Launcher** (o ícone "RH Launcher" na tela inicial) → **RH-Emu** | aplicativo | toda | **Liga.** É o jeito certo para o teste |
| Segurando **R** enquanto abre um jogo instalado → **RH-Emu** | aplicativo | toda | **Liga** (mesmo efeito do app fixo) |
| Pelo **Álbum** → **RH-Emu** | applet | só uma parte | **Não é garantida.** Se falhar, o RH-Emu segue com a IR interpretada, mais lenta. Use só no passo 3 |

O que mostra que a `jitCreate` ligou: a linha `Status` do log diz
`Motor: tradutor (ARM64); memória executável: jitCreate (CodeMemory)`, ou `(SetProcessMemoryPermission)`.

## 3. Primeiro: o aviso do Álbum (1 minuto)

Faça este passo **antes** do teste principal. O `log.txt` recomeça a cada abertura do RH-Emu e o da vez
anterior vai para `log-anterior.txt`. Com esta ordem, o `log-anterior.txt` fica com o Álbum e o
`log.txt` com o teste principal.

1. Abra o **Álbum** → **RH-Emu**.
2. Deve aparecer a tela **"Aberto pelo Álbum (modo applet)"**, pedindo para abrir por um jogo (segurando
   R) ou pelo app fixo.
3. Aperte **+** para sair.

Na primeira abertura, o RH-Emu também cria `sdmc:/switch/rhemu/rhemu.ini` com os valores padrão e
comentários em português (seção 7). Para este teste, **não mexa nele**.

## 4. O teste principal (uns 25 minutos, sem fechar o RH-Emu)

Faça tudo numa abertura só, **sem fechar o RH-Emu** entre os passos. Assim fica tudo no mesmo `log.txt`.
O menu de pausa abre com **−** e **+** juntos.

1. Com o Switch **fora da base** (portátil), abra pelo **app fixo do RH Launcher** → **RH-Emu**.
2. Na lista, os jogos aparecem com **NES** ou **SNES** do lado. Escolha o de **NES** com **A**.

### 4a. NES: Teste de 10 minutos com o modo de comparação

1. Abra o menu de pausa (**−** e **+** juntos) → **Teste de 10 minutos** → **A**.
   - O teste **liga o modo de comparação sozinho**. O jogo roda no tradutor e de novo no interpretador
     e para na primeira diferença.
   - No canto de cima, à direita, aparece **"Teste: falta 9:59"**, contando para baixo.
   - O tempo parado no menu de pausa não conta.
2. Jogue normalmente por 10 minutos: passe de fase, abra menus, morra, pause o jogo. Quanto mais partes do
   jogo rodarem, mais código é conferido. Com a comparação ligada, o jogo pode ficar mais lento; isso é
   esperado.
3. No meio do teste, confira o estado e o save:
   1. Pausa → **Salvar estado (slot 1)**.
   2. Jogue mais um pouco.
   3. Pausa → **Carregar estado (slot 1)**. O jogo volta ao ponto salvo.
4. Quando o tempo acaba, aparece a tela **"Teste de 10 minutos terminou"**, com
   **"Nenhuma diferença entre o tradutor e o interpretador."**
   - **A** volta ao jogo.
   - Para seguir o roteiro, aperte **A** e depois Pausa → **Voltar à lista de jogos**.
5. **Se aparecer a tela "Diferença entre o tradutor e o interpretador"**, o teste achou um erro do
   tradutor. O relatório já foi gravado. Cima e baixo rolam o texto, **A** volta à lista. Siga com o
   SNES (4b).

### 4b. SNES: Teste de 10 minutos no portátil e na TV

1. Na lista, escolha o jogo de **SNES**.
2. Pausa → **Teste de 10 minutos** → **A**. No SNES ele mede o FPS e o som; não há comparação.
3. Jogue **5 minutos no portátil** (o contador vai de 9:59 até perto de 4:59).
4. **Sem pausar**, ponha o Switch **na base**, com a TV ligada. Jogue os outros 5 minutos na TV.
5. Na tela **"Teste de 10 minutos terminou"**, aperte **+** para **sair do RH-Emu**. Isso fecha o log
   direito.

### 4c. Desligar

Desligue o Switch: **POWER** por 3 segundos → **Opções de energia** → **Desligar**.

## 5. Pegar os arquivos

O RH Transfer da v0.1 só recebe arquivos; ele **não manda** arquivos do Switch para o celular. Use o
microSD:

1. Tire o microSD e ponha no leitor.
2. Copie da pasta `switch/rhemu/`:

   | Arquivo | O que é |
   |---|---|
   | `log.txt` | O teste principal (seção 4) |
   | `log-anterior.txt` | A abertura pelo Álbum (seção 3) |
   | `comparacao-<nome do jogo>.txt` | **Só existe se o NES achou uma diferença.** Exemplo: `comparacao-Meu Jogo.txt` |
   | `rhemu.ini` | A configuração usada (confere que ficou no padrão) |

3. Ponha o microSD de volta.

**Não copie** nada de `bios/`, `cache/`, `jogos/`, `saves/` ou `estados/`: são seus e não são
necessários.

## 6. O que conferir, por fase

Cada fase do RH-Emu acrescenta uma subseção aqui, com as linhas do log que provam que ela funciona no
Switch. Os nomes entre aspas são o texto exato do log.

### S1: app, vídeo, som e controles (SNES)

- [ ] `log-anterior.txt` tem **`ABERTO COMO APPLET (Álbum)`**, e a tela do aviso apareceu.
- [ ] `log.txt` começa com **`RH-Emu 0.1.0 — modo portátil, memória ...`**, **sem** "APPLET".
- [ ] A lista mostrou os jogos com **NES** e **SNES**.
- [ ] No fim do SNES (4b), há duas linhas de resumo:
  - **`RESUMO portátil: ... FPS médio ...`**
  - **`RESUMO TV: ... FPS médio ...`**

  Passou se, nas duas, o FPS médio for **≥ 59,5** e "% dos segundos a 60 FPS" ficar perto de 100.
- [ ] Nas linhas `FPS ... | som: fila ..%, faltas N`, o número de **faltas** não sobe sem parar, e o som
      não picotou.
- [ ] Os controles responderam na posição certa: A, B, X, Y; L e R; + e − como Start e Select;
      direcional e analógico esquerdo.
- [ ] Depois de 4a, existe `estados/nes/<jogo>.state`. Se o jogo tem bateria, existe também
      `saves/nes/<jogo>.srm`.

### S2: tradutor universal (IR, gerador ARM64, ligação de blocos, comparação) com o NES

- [ ] `log.txt` tem **`rhemu.ini lido: comparar=0, cpu=tradutor, segundos=0.`**, ou, na primeira
      abertura, `rhemu.ini não existia: criado com os valores padrão`.
- [ ] Há **`TESTE DE 10 MINUTOS COMEÇOU (600 s de jogo, NES com o modo de comparação LIGADO)`**.
- [ ] A cada 60 s há uma linha **`Status (N s de jogo): NES: ... CPU tradutor com comparação ...`** com:
  - **`Motor: tradutor (ARM64)`**, e não `tradutor (IR interpretada)`;
  - **`memória executável: jitCreate (CodeMemory)`** ou `(SetProcessMemoryPermission)`, e não `nenhuma`;
  - **`ligações:`** acima de zero, que mostra a ligação direta entre blocos funcionando;
  - **`fatias comparadas:`** subindo a cada minuto.
- [ ] Há **`TESTE DE 10 MINUTOS TERMINOU: 600 s de jogo, ... nenhuma diferença entre tradutor e
      interpretador.`**, seguida de `RESUMO portátil: ...` e `Status final: NES: ...`.
- [ ] **Não** há nenhuma linha `COMPARAÇÃO: DIFERENÇA ENTRE TRADUTOR E INTERPRETADOR` nem o arquivo
      `comparacao-<jogo>.txt`.
- [ ] Anote o **FPS médio** do `RESUMO portátil` do NES. Com a comparação ligada, ele pode ficar abaixo
      de 60; ali ele é só informativo.

<!-- As próximas fases (S3 em diante) acrescentam a subseção delas aqui, no mesmo formato. -->

## 7. O `rhemu.ini`

Fica em `sdmc:/switch/rhemu/rhemu.ini`. Se ele não existir, o RH-Emu cria um com estes valores e com
comentários em português:

| Chave | Valores | Padrão | O que faz |
|---|---|---|---|
| `comparar` | `0` ou `1` | `0` | Liga o modo de comparação do NES desde o primeiro quadro |
| `cpu` | `tradutor`, `ir` ou `interpretador` | `tradutor` | CPU do NES: o gerador ARM64, a IR interpretada ou o interpretador instrução por instrução |
| `segundos` | número inteiro | `0` | Fecha o RH-Emu sozinho depois de tantos segundos de jogo (`0` = nunca) |

- Para o teste final, deixe tudo no padrão: o **Teste de 10 minutos** liga a comparação sozinho.
- Uma linha que o RH-Emu não entende é ignorada e aparece no log como `rhemu.ini, linha N: ... ignorada`.
- Para voltar ao padrão, apague o arquivo.
- Os argumentos `--comparar`, `--cpu` e `--segundos` do nxlink ainda funcionam e ganham do `.ini`, mas são
  só um extra; este teste não usa.

## 8. Se algo der errado

| O que aconteceu | O que quer dizer |
|---|---|
| Tela "Diferença entre o tradutor e o interpretador" | Erro do tradutor. O `comparacao-<jogo>.txt` tem tudo para achar o erro: três estados, últimas 24 instruções, acessos à memória e a IR do bloco |
| `Motor: tradutor (IR interpretada)` e `memória executável: nenhuma` | A `jitCreate` falhou. Confira se abriu pelo app fixo e não pelo Álbum |
| `mapper N ainda não suportado` ao abrir o NES | Escolha outro jogo de NES (mappers 0, 1, 2, 3, 4 ou 7) |
| SNES com FPS perto de 30 e "núcleo" acima de 16,7 ms | O SNES ainda roda no interpretador LakeSnes. Anote o jogo; o caminho é o tradutor 65816 |
| O RH-Emu fecha ou trava | O `log.txt` é gravado linha a linha e vai até onde o app chegou |
| Imagem ou som estranhos no NES, sem diferença na comparação | A CPU está certa; o problema é da PPU ou da APU, que ficam fora da comparação. Anote o jogo e o trecho |
| A tela do Álbum não apareceu (seção 3) | Mande o `log-anterior.txt` |

## 9. O que mandar de volta

- `log.txt` e `log-anterior.txt`;
- `comparacao-<jogo>.txt`, se existir;
- o nome dos dois jogos e a marcação da seção 6 (o que passou e o que não passou).

## Controles

| Switch | NES | SNES |
|---|---|---|
| A, B, X, Y | A (A ou X), B (B ou Y) | A, B, X, Y (mesma posição) |
| L, R | — | L, R |
| + / − | Start / Select | Start / Select |
| Direcional ou analógico esquerdo | Direcional | Direcional |
| **− e + juntos** | Menu de pausa | Menu de pausa |

- **Lista:** A joga, Y lê a pasta de novo, + sai.
- **Pausa:** A escolhe, B volta ao jogo.
- **Fim do teste:** A volta ao jogo, + sai do RH-Emu.
