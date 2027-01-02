# Teste final do RH-Emu no Switch (uma vez só, com a release v0.4.4 do RH Pack)

> **O roteiro a seguir é o único: `rhpack/docs/teste-final.md`.** Ele junta o pack, o RH Boot, os apps, o RH-Emu e o
> streaming numa ordem só (o RH-Emu é a parte 7 dele). Este arquivo fica como o detalhe do RH-Emu: os passos de cada
> tela, as linhas exatas do log (seção 6), o `rhemu.ini` e o que fazer se algo der errado.

Este é o **único** teste do RH-Emu no console. Ele é feito **uma vez**, com o sistema todo junto,
com a **release v0.4.4 do RH Pack** (RH-Emu 0.4.4: a S7 da v0.3, com barra lateral, velocidade, FSR, voltar no tempo, nuvem e
conquistas, a Parte 1 da v0.4, na seção "Novo na v0.4", as correções da v0.4.1, as novidades da v0.4.2, da v0.4.3 e da v0.4.4; o
que ainda falta testar está no **roteiro logo abaixo, que é o primeiro a fazer**). Entre as fases ninguém testa nada no Switch: cada
fase roda os testes dela na nuvem (PC e ARM64 pelo qemu) e **acrescenta aqui** o que só o Switch pode
mostrar (seção 6).

Não precisa de PC, de nxlink nem de devkitPro. Precisa só de:

- o Switch com essa release v0.4.4 do RH Pack instalada;
- os seus jogos (cópias dos seus cartuchos e discos); a BIOS do seu PlayStation é opcional;
- um jeito de copiar arquivos de e para o microSD: um celular com adaptador de microSD (USB-C/OTG) ou
  qualquer computador com leitor. Ele serve só para copiar arquivos; nada é instalado nele.

O RH-Emu vem no zip do RH Pack em `sdmc:/switch/rhemu/rhemu.nro`.

## Primeiro: o roteiro da v0.4.4 (uns 40 minutos)

É o mesmo da seção "Primeiro: o roteiro da v0.4.4" do `rhpack/docs/teste-final.md`, com as linhas do log. Junta o novo da v0.4.4
(Prompts R, o login das conquistas, D-645 a D-654, e P1, o PS2 saindo da tela preta, D-625 a D-636; D-665) com o PSP da v0.4.2, que
ainda falta testar (D-560 a D-569). Os passos de cada parte, com mais casos, estão nas seções "Novo na v0.4.4" e "Novo na v0.4.2: PS2
e PSP abrindo e com imagem" (seção 6). O `log.txt` (`sdmc:/switch/rhemu/log.txt`) é reescrito a cada abertura: baixe quando o
passo pedir (pelo RH Transfer → 4. Pegar do console, ele chega como `rhemu-log.txt`). No alto da lista, "RH-Emu 0.4.4".

1. **Conquistas: sair da conta.** **−** → **Conquistas**: "Conectado como <você>." → **Sair da conta**.
2. **Conquistas: entrar pelo teclado.** **Conquistas** → **Entrar**: a página "Entrar no RetroAchievements" (Usuário, Senha, Entrar
   e Digitar pelo celular). O teclado do usuário com "Passo 1 de 2: o nome da conta, não o e-mail" e o da senha com "Passo 2 de 2".
   Entrar: "Entrando como <você>..." e "Conectado como <você>.".
3. **Conquistas: errar a senha.** Sair, entrar com a senha errada: "O site não aceitou o usuário ou a senha. Confira o nome de
   usuário (não o e-mail) e a senha.", em amarelo, que fica na página. Corrigir só a senha e entrar.
4. **Conquistas: entrar pelo celular.** Sair → Entrar → **Digitar pelo celular**: QR, `http://<ip do console>:8490/` e um código de 6
   números. Um código errado ("Código errado (1 de 3)") e depois o certo: o celular diz "Recebido" e o console entra.
5. **Conquistas: entrar pelo RH Launcher → Ajustes → Conquistas do RH-Emu**, sem conta: o RH-Emu abre direto na página de entrar;
   ao entrar, "Conectado como <você>. Voltando para o RH Launcher..." e volta sozinho. Com a conta, abre a página Conquistas; B volta.
   Se der tempo, o RH Setup, tela 5 Conquistas: "Conta ligada". Guarde o `log.txt` como `conquistas`.
6. **PS2: Budokai 3 pela placa, 30 segundos.** **Desenho 3D** em **Placa de vídeo**, **Mostrar FPS** ligado, 30 s sem fechar: anote
   o que aparece (nada, logotipo, vídeo, menu, luta) e o FPS. Guarde o `log.txt` como `ps2-placa` e, se existir, o
   `sdmc:/switch/rhemu/ps2-preso.txt` (no RH Transfer, `comparacao-ps2-preso.txt`, que chega como `rhemu-comparacao-ps2-preso.txt`).
7. **PSP: God of War: Ghost of Sparta**, ainda não testado, pela placa e pelo processador, 2 minutos cada (`psp-placa` e
   `psp-processador`). Se o app fechar, abra de novo antes de guardar o log e guarde o `.log` mais novo de `atmosphere/crash_reports`.
8. **Guardar para o Claude ler:** os `log.txt` com nome (`conquistas`, `ps2-placa`, `psp-placa` e `psp-processador`), o
   `ps2-preso.txt` se existir, o `rhsetup-log.txt` se abriu o RH Setup e, se fechou, o relatório do Atmosphère.

O que procurar no log (todas as linhas conferidas no código da 0.4.4):
- **Versão:** `RH-Emu 0.4.4 para Switch (libnx), nxlink ...` na primeira linha.
- **Conquistas:** `Conquistas: o site recusou o login (Invalid user/password ...)` na senha errada; `celular: código errado.` e
  `celular: recebido.`; pelo RH Launcher, `Conquistas (--conquistas): sem conta; mostrando a página de entrar.`, `Conquistas
  (--conquistas): conta ligada.` e `Volta para sdmc:/hbmenu.nro.` (com a conta: `... a conta já está ligada; mostrando a página
  Conquistas.` e, no B, `Conquistas (--conquistas): voltando para o RH Launcher.`). Pelo RH Setup, `Volta para
  sdmc:/switch/rhsetup/rhsetup.nro --voltou-das-conquistas.`, e no `rhsetup-log.txt`, `abrindo o RH-Emu (--conquistas --voltar
  rhsetup)` e `voltou do RH-Emu (conquistas): conta ligada`. O usuário aparece como `<usuário>`: nunca o seu usuário, a senha nem o
  token.
- **PS2:** `PS2: o jogo trocou a chamada do sistema 83 por ...` e `... 5a por ...` no começo; depois `PS2 N s: placa | mostrou ...`
  uma vez por segundo até 30 s. Se ele ficar preso: `PS2: laço sem saída em ...; detalhes em ps2-preso.txt` ou `PS2: 20 s sem
  imagem, e não é um laço sem saída: ...; detalhes em ps2-preso.txt`, e o `ps2-preso.txt` é o que diz o próximo conserto. Com 5 s de
  preto pela placa, `PS2: 5 s de tela preta pela placa, com o jogo desenhando: o desenho passou para o processador.` e, se só assim
  aparecer, `PS2: a imagem só aparece pelo processador: este jogo fica nele.`.
- **PSP:** `PSP 1 s` a `PSP 30 s` (caminho, framebuffer, listas do GE e as funções do sistema mais chamadas) e, com a tela preta aos 5,
  15 e 30 s, uma linha por thread com o que ela espera (D-568).
- **Fechamento:** depois de "O software foi fechado", ao abrir de novo, o motivo, o PC, o LR e 10 linhas da pilha como
  `rhemu.nro + 0x…` (D-560).

O que a v0.4.3 e a v0.4.2 trouxeram e o dono já testou (a lista com a cena de fundo, a nuvem com um login só, o Teste de velocidade,
as capas, o som, os outros consoles, as Otimizações e dois jogadores) continua nas seções "Novo na v0.4.3" e "Novo na v0.4.2", se
quiser repetir. **Não é defeito:** um estado salvo de PS2 da v0.4 não carrega (o save de dentro do jogo continua valendo); os de DS e
PSP da v0.4.1 abrem.

## 1. Pôr os jogos no microSD

O **RH Transfer** da v0.2 **não serve** para este passo. Ele só recebe arquivos para três destinos:
"Jogos para instalar" (`.nsp`), "Homebrew" (`.nro`) e "Temas". Não tem um destino para os jogos do
RH-Emu. Por isso, use o microSD:

1. Desligue o Switch: segure o botão **POWER** por 3 segundos → **Opções de energia** → **Desligar**.
2. Tire o microSD e ponha no leitor do celular ou do computador.
3. Copie os jogos para estas pastas. Elas **já vêm no zip do RH Pack** (não precisa criar): uma por console
   pronto na v0.2. A lista sai do `rhemu/consoles.json`, o mesmo arquivo que monta o pack e o `LEIA-ME.txt`.

   | Console | Pasta no microSD | Arquivo |
   |---|---|---|
   | NES | `switch/rhemu/jogos/nes/` | `.nes` |
   | Super Nintendo | `switch/rhemu/jogos/snes/` | `.sfc` ou `.smc` |
   | Game Boy | `switch/rhemu/jogos/gb/` | `.gb` |
   | Game Boy Color | `switch/rhemu/jogos/gbc/` | `.gbc` ou `.cgb` |
   | Game Boy Advance | `switch/rhemu/jogos/gba/` | `.gba` |
   | Master System | `switch/rhemu/jogos/sms/` | `.sms` |
   | Game Gear | `switch/rhemu/jogos/gg/` | `.gg` |
   | Mega Drive | `switch/rhemu/jogos/md/` | `.md`, `.gen` ou `.smd` |
   | PlayStation | `switch/rhemu/jogos/ps1/` | `.cue` (com os `.bin` ao lado), `.chd`, `.cso`, `.iso` ou `.img` |
   | PSP | `switch/rhemu/jogos/psp/` | `.iso`, `.cso` ou `.chd` |

   | PlayStation 2 (a partir da v0.2) | `switch/rhemu/jogos/ps2/` | `.iso`, `.chd` ou `.cso` |

   O Nintendo 3DS aparece como "(em breve)" e fica para depois; a pasta dele o RH-Emu cria na primeira vez que abre.

   - **NES:** escolha **um** jogo qualquer (desde a v0.4 abrem os cartuchos de quase todos os jogos lançados). Se puder,
     use um jogo de **MMC3**, que é o que mais exercita o tradutor: troca de banco o tempo todo e usa a interrupção por linha.
   - **SNES:** escolha **um** jogo pesado, com bastante coisa na tela.
   - **Os outros:** um jogo de cada um que você tiver, para a seção 6 ("Consoles 2D e PS1 (S4)" e "Consoles 3D (S5)").
     A BIOS do PlayStation (opcional desde a v0.4) vai em `switch/rhemu/bios/`.
4. Ponha o microSD de volta e ligue o Switch.

Os jogos ficam só no seu cartão. **Nunca** vão para o GitHub, para a nuvem ou para a release.

## 2. Como abrir o RH-Emu

| Jeito de abrir | Modo | Memória | `jitCreate` (tradutor ARM64) |
|---|---|---|---|
| **App fixo do RH Pack**: na tela inicial, abra **sem segurar R** o jogo ou demo escolhido na tela "App fixo" do RH Setup. Ele abre o RH Launcher → **RH-Emu** | aplicativo | toda | **Liga.** É o jeito certo para o teste |
| Ícone **RH-Emu** na tela inicial (o forwarder instalado até a v0.3; o pack não traz mais `.nsp`), **se** ele existir | aplicativo | toda | **Liga.** Opcional; o teste não depende dele |
| Pelo **Álbum** → **RH-Emu** | applet | só uma parte | **Não é garantida.** Se falhar, o RH-Emu segue com a IR interpretada, mais lenta. Use só no passo 3 |

O que mostra que a `jitCreate` ligou: a linha `Status` do log diz
`Motor: tradutor (ARM64); memória executável: jitCreate (CodeMemory)`, ou `(SetProcessMemoryPermission)`.

## 3. Primeiro: o aviso do Álbum (1 minuto)

Faça este passo **antes** do teste principal. O `log.txt` recomeça a cada abertura do RH-Emu e o da vez
anterior vai para `log-anterior.txt`. Com esta ordem, o `log-anterior.txt` fica com o Álbum e o
`log.txt` com o teste principal.

1. Abra o **Álbum** → **RH-Emu**.
2. Deve aparecer a tela **"Aberto pelo Álbum (modo applet)"**, pedindo para abrir pelo app fixo do RH Pack
   ou pelo ícone RH-Emu (forwarder).
3. Aperte **+** para sair.

Na primeira abertura, o RH-Emu também cria `sdmc:/switch/rhemu/rhemu.ini` com os valores padrão e
comentários em português (seção 7). Para este teste, **não mexa nele**.

## 4. O teste principal (uns 35 minutos, sem fechar o RH-Emu)

Faça tudo numa abertura só, **sem fechar o RH-Emu** entre os passos. Assim fica tudo no mesmo `log.txt`.
A **barra lateral** abre com **−** e **+** juntos (na v0.3 ela ficou no lugar do menu de pausa). "Barra →" quer dizer: abra a
barra e escolha o item.

1. Com o Switch **fora da base** (portátil), abra o **app fixo do RH Pack** (sem segurar R) → RH Launcher →
   **RH-Emu**.
2. Na lista, os jogos aparecem com **NES** ou **SNES** do lado. Escolha o de **NES** com **A**.

### 4a. NES: Teste de 10 minutos com o modo de comparação

1. Barra → **Medir** → **Teste de 10 minutos** → **A**.
   - O teste **liga o modo de comparação sozinho**. O jogo roda no tradutor e de novo no interpretador
     e para na primeira diferença.
   - No canto de cima, à direita, aparece **"Teste: falta 9:59"**, contando para baixo.
   - O tempo parado na barra não conta.
2. Jogue normalmente por 10 minutos: passe de fase, abra menus, morra, pause o jogo. Quanto mais partes do
   jogo rodarem, mais código é conferido. Com a comparação ligada, o jogo pode ficar mais lento; isso é
   esperado.
3. No meio do teste, confira o estado e o save:
   1. Barra → **Salvar estado** (com "slot 1" do lado).
   2. Jogue mais um pouco.
   3. Barra → **Carregar estado**. O jogo volta ao ponto salvo.
4. Quando o tempo acaba, aparece a tela **"Teste de 10 minutos terminou"**, com
   **"Nenhuma diferença entre o tradutor e o interpretador."**
   - **A** volta ao jogo.
   - Para seguir o roteiro, aperte **A** e depois Barra → **Voltar à biblioteca**.
5. **Se aparecer a tela "Diferença entre o tradutor e o interpretador"**, o teste achou um erro do
   tradutor. O relatório já foi gravado. Cima e baixo rolam o texto, **A** volta à lista. Siga com o
   passo 6.
6. **Cache (S3):** na lista, abra **o mesmo jogo de NES de novo** com **A**. Jogue **1 minuto**, passando
   pelas mesmas telas do começo, e volte: Barra → **Voltar à biblioteca**. Desta vez o código do jogo
   vem do cache gravado na primeira abertura (o que conferir está na seção 6, "Cache (S3)"). Não ligue o
   Teste de 10 minutos aqui.
7. **Biblioteca (S3b), ainda no portátil e fora do carregador:** o rodapé da lista é branco e diz **"X:
   Pré-converter"** (Prompt 9B). Abra pela barra lateral (**−**), item **"Pré-converter jogos"**. Abre a tela
   **Biblioteca** com todos os jogos. Desça até o jogo de **NES**, aperte **A** (aparece `[x]`) e depois
   **X** (Pré-converter). Desde o Prompt 9B ele roda **também na bateria** (`so_dock_ou_carregando=0`): a barra
   fica **azul** e termina **verde** com "pré pronto". Aperte **B** para voltar à lista.

### 4b. SNES: Teste de 10 minutos no portátil e na TV

1. Na lista, escolha o jogo de **SNES**.
2. Barra → **Medir** → **Teste de 10 minutos** → **A**. No SNES ele mede o FPS e o som; não há comparação.
3. Jogue **5 minutos no portátil** (o contador vai de 9:59 até perto de 4:59).
4. **Sem pausar**, ponha o Switch **na base**, com a TV ligada. Jogue os outros 5 minutos na TV.
5. Na tela **"Teste de 10 minutos terminou"**, aperte **A** e depois Barra → **Voltar à biblioteca**.
   Continue **na base**.

### 4c. Biblioteca: Pré-converter e Otimizar (S3b), na TV

1. Na lista, aperte **X** (Biblioteca). O jogo de NES já está **verde** com **"pré pronto"** (passo 7 de 4a).
2. (Nada a esperar.)
3. Aperte **R** (Otimizar jogos). Espere a barra do NES mostrar **"otim pronto"** ou a linha de baixo dizer
   **"nada a otimizar"** (os dois estão certos).
4. Aperte **L** duas vezes: o botão vira **Continuar** e volta para **Pausar**.
5. Aperte **+** para **sair do RH-Emu**. Isso fecha o log direito.

### 4d. Desligar

Desligue o Switch: **POWER** por 3 segundos → **Opções de energia** → **Desligar**.

## 5. Pegar os arquivos

O RH Transfer da v0.2 só recebe arquivos; ele **não manda** arquivos do Switch para o celular. Use o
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
- [ ] `log.txt` começa com **`RH-Emu 0.3.0 — modo portátil, memória ...`**, **sem** "APPLET".
- [ ] A lista mostrou os jogos com **NES** e **SNES**.
- [ ] No fim do SNES (4b), há duas linhas de resumo:
  - **`RESUMO portátil: ... FPS médio ...`**
  - **`RESUMO TV: ... FPS médio ...`**

  Passou se, nas duas, o FPS médio for **≥ 59,5** e "% dos segundos a 60 FPS" ficar perto de 100.
- [ ] Nas linhas `FPS ... | som: fila ..% (de ..% a ..%), faltas N, emendas M`, o número de **faltas** não sobe sem parar, e o som
      não picotou.
- [ ] Os controles responderam na posição certa: A, B, X, Y; L e R; + e − como Start e Select;
      direcional e analógico esquerdo.
- [ ] Depois de 4a, existe `estados/nes/<jogo>.state`. Se o jogo tem bateria, existe também
      `saves/nes/<jogo>.srm`.

### S2: tradutor universal (IR, gerador ARM64, ligação de blocos, comparação) com o NES

- [ ] `log.txt` tem **`rhemu.ini lido: comparar=0, cpu=tradutor, segundos=0, cache=1, video3d=auto, video_thread=1, video=auto, so_dock_ou_carregando=0.`** e **`rhemu.ini: overclock=1 (CPU a 1785 MHz no jogo, ...)`**, ou, na primeira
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

### Cache (S3)

O cache guarda o código já traduzido de cada jogo em `cache/<jogo>/` e uma thread no 3º núcleo traduz
em segundo plano. Confira no `log.txt`, nas duas aberturas do jogo de NES (4a e o passo 6 de 4a):

- [ ] Na **1ª abertura**, logo depois de `NES: CPU tradutor (padrão), ...`, há
      **`Cache: sdmc:/switch/rhemu/cache/nes-<16 letras e números>/2a03.rhc, sessão 1, 0 blocos ...`**.
      **Não** há linha `Aviso do cache: ...`.
- [ ] Nas linhas **`Status (N s de jogo): ...`** da 1ª abertura, o trecho
      **`Cache e thread (S3): ...`** mostra:
  - **`thread: núcleo 2 (agora no 2), prioridade baixa (0x3B)`**, **sem** `RECUSADO` nem `RECUSADA`;
  - **`N pedidos, N prontos`** com os dois números perto um do outro, e **`0 erros`**;
  - **`trocados para o otimizado`** acima de zero.
- [ ] Na **2ª abertura** (passo 6 de 4a), logo depois de `NES: CPU tradutor ...`, há
      **`Cache: ..., sessão 2, N blocos (N otimizados, ...), N lidos do disco em X ms`**, com N acima de
      zero e os dois N iguais (ou quase), e **`Cache e thread (S3): K blocos do cache (K antes da 1ª tela)`**
      com K acima de zero.
- [ ] No **`Status final: NES: ...`** da 2ª abertura, o número de **`traduzidos`** é bem menor que o da
      1ª (o jogo quase não traduz de novo) e **`do cache`** é alto.
- [ ] O começo do jogo na 2ª abertura não deu nenhuma travadinha que a 1ª tenha dado. Se nenhuma das duas
      travou, está certo também: no NES a tradução é rápida; o ganho grande é nos consoles maiores.
- [ ] Anote o **`lidos do disco em X ms`** da 2ª abertura (tempo para ler o cache antes da primeira tela).

### Pré-converter e Otimizar (S3b)

O Pré-converter percorre o jogo a partir do ponto de entrada e traduz antes de jogar; o Otimizar termina os
blocos que ficaram traduzidos às pressas. Desde o Prompt 9B os dois trabalham sempre (antes, só no dock ou carregando), e param
sempre que um jogo abre. Tiram as travadas da primeira vez; não aumentam o FPS. Confira no `log.txt` (passo 7 de 4a e seção 4c) e na tela:

- [ ] Logo no começo há **`Pré-converter/Otimizar: sempre (so_dock_ou_carregando=0)`** (desde o Prompt 9B) e
      **`Thread do Pré-converter/Otimizar: núcleo 2 (agora no 2), prioridade baixa (0x3B)`**, **sem**
      `RECUSADO` nem `RECUSADA`.
- [ ] No passo 7 de 4a (portátil, sem carregador): **`Biblioteca aberta pelo menu lateral.`**,
      **`Pré-converter: ...nes entrou na fila`** e, **sem** pausa (Prompt 9B: roda na bateria),
      **`Pré-converter: começou ...`**.
- [ ] Enquanto o jogo de SNES estava aberto (4b), **nenhuma** linha `Pré-converter: começou` apareceu.
- [ ] **`Pré-converter ...: pré-convertido: N blocos, X MB`**, com a linha
      seguinte **`Descoberta: N blocos alcançados ... 0 erros`** (N acima de zero).
- [ ] Na tela, a barra do NES ficou **verde** com **"pré pronto"**, e a linha do jogo selecionado diz
      **"pré-convertido"** com o número de blocos e o tamanho.
- [ ] **`Otimizar ...: otimizado: N blocos`** ou **`Otimizar ...: nada a otimizar`** (os dois estão certos).
- [ ] **`Pré-converter/Otimizar: pausado pela pessoa`** e **`retomado pela pessoa`** (o **L** do passo 4).
- [ ] O jogo de SNES aparece na biblioteca com **SNES** e "tradutor 65816 na S2" (ainda sem tradutor).
- [ ] Se tiver uma ISO de PS1/PS2 ou outro jogo de disco em `jogos/` (não é preciso): ele aparece com o
      sistema certo (PS1, PS2, PSP, SAT, DC) e, no Pré-converter, termina dizendo que ainda não há pré-conversão dele.

### Consoles 2D e PS1 (S4)

Na S4 cada processador ganhou o seu tradutor na IR comum, e na S4b cada console ganhou vídeo, som e controle.
Já dá para jogar **NES, SNES, Game Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega Drive
e PlayStation**. Ponha, se tiver, um jogo de cada um na pasta dele (não é preciso ter todos): `jogos/gb` (`.gb`),
`jogos/gbc` (`.gbc`, `.cgb`), `jogos/gba` (`.gba`), `jogos/sms` (`.sms`), `jogos/gg` (`.gg`), `jogos/md` (`.md`,
`.gen`, `.smd`, `.bin`) e `jogos/ps1` (`.cue` com os `.bin` ao lado, `.iso`, `.img`). A BIOS do PS1 é a sua, em
`sdmc:/switch/rhemu/bios` (arquivo de 512 KB, por exemplo `scph1001.bin`; sem ela o PS1 não abre). A do GBA
(`gba_bios.bin`) é opcional.

- [ ] As pastas `jogos/`, `saves/` e `estados/` têm uma subpasta para cada console: `nes`, `snes`, `gb`,
      `gbc`, `gba`, `sms`, `gg`, `md`, `ps1`, `ps2`, `psp`, `saturn`, `dc`, `n64`, `nds` e `3ds`.
- [ ] O cabeçalho da lista diz **`0.1.0 · ...`** com os consoles que já abrem, do NES ao PS1 e o PSP.
- [ ] Cada jogo aparece com a sigla do console dele (**GB**, **GBC**, **GBA**, **SMS**, **GG**, **MD**,
      **PS1**), **sem** "(em breve)". Os que ainda têm "(em breve)", em cor apagada,
      estão na seção "Consoles 3D (S5)".
- [ ] No SNES (4b), as linhas **`Status (N s de jogo): ...`** mostram **`Motor: tradutor (ARM64)`** e
      **`blocos: N traduzidos`** subindo: a CPU do SNES agora passa pelo tradutor 65C816 (antes era o
      interpretador do LakeSnes). O FPS médio do `RESUMO portátil` e do `RESUMO TV` continua **≥ 59,5**.
- [ ] Com um jogo de cada console, a linha **`Status`** também diz **`Motor: tradutor (ARM64)`**.
- [ ] Se puser `comparar=1` no `rhemu.ini` e abrir um jogo de cada console por um minuto: **nenhuma** linha
      `COMPARAÇÃO: DIFERENÇA ENTRE TRADUTOR E INTERPRETADOR` e nenhum arquivo `comparacao-<jogo>.txt`.
      O jogo fica lento nesse modo. Volte para `comparar=0` depois.

**Game Boy e Game Boy Color (S4b)**

- [ ] Um jogo de GB e um de GBC abrem direto no jogo (sem o logotipo da Nintendo descendo: não há ROM de boot),
      com imagem e som certos, a **≥ 59 FPS** (o Game Boy real roda a 59,7).
- [ ] O jogo de GBC tem cores; o de GB fica em tons de cinza.
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`saves/gb` ou `saves/gbc`).
- [ ] Salvar e carregar estado pela barra funciona.

**Mega Drive, Master System e Game Gear (S4b)**

- [ ] Um jogo de cada um abre com imagem e som certos, a **≥ 59 FPS** (jogo europeu: 50).
- [ ] No Mega Drive, os botões são **Y = A, B = B, A = C, L = X, X = Y, R = Z**, Start = Start e Select = Mode.
- [ ] Num jogo com fundo que ondula ou placar fixo no alto (efeito por linha), a divisão fica parada, sem tremer.
- [ ] A música e os efeitos do Mega Drive tocam juntos (som FM, vozes e PSG).
- [ ] No Master System, **B = 1** e **A = 2**, e **Start** pausa o jogo. No Game Gear, Start é o Start.
- [ ] O Game Gear aparece só com a tela pequena dele, cheia, sem borda de lixo em volta.
- [ ] Um jogo com save (RPG) guarda o progresso depois de fechar e abrir (`saves/md`, `saves/sms`, `saves/gg`).
- [ ] Salvar e carregar estado pela barra funciona nos três.

**Game Boy Advance (S4b)**

- [ ] Um jogo de GBA abre com imagem e som certos, a **≥ 59 FPS**.
- [ ] Com o seu `gba_bios.bin` (16 KB) em `sdmc:/switch/rhemu/bios`, a linha **`Status`** do log diz
      **`BIOS: do dono (gba_bios.bin)`**. Sem ele o jogo abre do mesmo jeito e a linha diz **`BIOS: livre (Cult-of-GBA)`**.
- [ ] A mesma linha diz o tipo de save certo do jogo (**SRAM**, **flash 64 KB**, **flash 128 KB** ou **EEPROM**).
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`saves/gba`).
- [ ] Num jogo com cenário que gira ou aumenta (Mario Kart, F-Zero, tela de abertura), o chão gira sem rasgar nem tremer.
- [ ] A música toca sem chiado e sem estalar.
- [ ] Num jogo com relógio (Pokémon Ruby, Sapphire ou Emerald), a hora do jogo anda e bate com a do Switch.
- [ ] Os botões são **A = A, B = B, L = L, R = R**, Start e Select. Salvar e carregar estado pela barra funciona.

**PlayStation (S4b)**

- [ ] Sem BIOS em `sdmc:/switch/rhemu/bios`, abrir um jogo de PS1 mostra um erro que fala da BIOS, e o app **não fecha**.
- [ ] Com a BIOS, aparece a abertura do PlayStation com o som dela, e o jogo começa. A linha **`Status`** do log diz
      **`BIOS: `** com o nome do seu arquivo.
- [ ] Um jogo 2D e um 3D rodam com imagem e som certos. Anote o FPS do `RESUMO`: americano ou japonês deve ficar em
      **≥ 59**, europeu em **≥ 49**. É o console mais pesado desta fase e ainda não foi medido no Switch.
- [ ] Um vídeo do jogo (abertura) toca inteiro, com o som junto da imagem.
- [ ] Num jogo com faixa de música no CD (`.cue` com vários `.bin` ou várias faixas), a música toca e repete.
- [ ] Salve no cartão de memória do **slot 1** dentro do jogo, feche, abra de novo: o save continua lá (`saves/ps1`).
- [ ] Os botões são **B = X, A = círculo, Y = quadrado, X = triângulo**, L/R = L1/R1, ZL/ZR = L2/R2, Start e Select.
- [ ] Num jogo que liga o analógico sozinho (Ape Escape, Gran Turismo 2), os dois direcionais respondem. (Ainda não há vibração.)
- [ ] Salvar e carregar estado pela barra funciona, inclusive no meio de uma música do CD.
- [ ] Um jogo em `.chd` (de CD, com as músicas em faixas) abre e toca as músicas. Um em `.pbp` mostra um erro claro dizendo que o
      formato ainda não abre: não é defeito.

### Consoles 3D (S5)

O **PSP** abre jogos desde a v0.1 e o **Nintendo 64**, o **Nintendo DS**, o **Dreamcast** e o **Saturn** desde a v0.3. O Nintendo 3DS já tem
o tradutor do processador, mas faltam o vídeo e o som: aparece na lista com "(em breve)" e mostra uma mensagem
ao abrir. Nada aqui foi medido num Switch de verdade: os números que você anotar são os primeiros.

Ponha **um jogo de cada**, se tiver (não é preciso ter todos):

| Console | Pasta | Arquivo | Abrir | Salvar | FPS no portátil | FPS na TV |
|---|---|---|---|---|---|---|
| **PSP** | `jogos/psp` | `.iso`, `.elf` ou `.prx` | [ ] | [ ] | ______ | ______ |
| **Saturn** (v0.3) | `jogos/saturn` | `.chd`, ou `.cue` com os `.bin` ao lado | [ ] | [ ] | ______ | ______ |
| **Dreamcast** (v0.3) | `jogos/dc` | `.chd`, ou `.gdi` com as faixas ao lado | [ ] | [ ] | ______ | ______ |
| **Nintendo 64** (v0.3) | `jogos/n64` | `.z64`, `.n64` ou `.v64` | [ ] | [ ] | ______ | ______ |
| **Nintendo DS** (v0.3) | `jogos/nds` | `.nds` | [ ] | [ ] | ______ | ______ |
| Nintendo 3DS | `jogos/3ds` | `.3ds` ou `.cci` | "(em breve)" | — | — | — |

**O `EBOOT.BIN` do PSP.** Quase todo jogo comercial de PSP vem com o programa criptografado (`~PSP`). Desde a v0.4 o RH-Emu
abre ele sozinho, só na memória: não precisa de arquivo nenhum ao lado. Se um jogo não abrir, a tela diz o motivo; mande o
`log.txt`.

**PSP**

- [ ] Um jogo em 3D abre, passa da tela de título e chega ao jogo, com a imagem certa. Anote o FPS do `RESUMO` na tabela.
      A tela do PSP roda a 60; muitos jogos em 3D rodam a 30 ou a 20 no PSP de verdade.
- [ ] A linha **`Status`** do log diz **`Vídeo 3D: placa de vídeo (deko3d)`**. Se disser `processador`, a placa não passou na
      conferência da abertura: anote, é importante. Se disser `falhou: seguindo pelo processador`, também.
- [ ] Se a imagem sair errada ou lenta, ponha `video3d=processador` no `rhemu.ini`, abra o mesmo jogo e anote o que mudou
      (imagem e FPS). Depois volte para `video3d=auto`.
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`switch/rhemu/dados/psp/ms/PSP/SAVEDATA`). O RH-Emu
      não mostra a tela do PSP para escolher o save: ao carregar pega o mais novo; ao salvar usa o primeiro espaço livre e, se
      não houver, grava por cima do mais antigo.
- [ ] Salvar e carregar estado pela barra funciona.
- [ ] O analógico esquerdo é o do PSP. Os botões são **B = X, A = círculo, Y = quadrado, X = triângulo**, L e R, Start e Select.
- [ ] Se aparecer `Funções do PSP que faltam:` no `Status`, mande o log: é a lista do que falta para aquele jogo.
- **Não é defeito nesta versão:** sem rede. As músicas e os vídeos dos jogos chegaram na v0.3: a conferência está em "PS2 e PSP na
  v0.3 (Prompt 4)", mais abaixo.

**Os outros**

- [ ] Um jogo de Nintendo 3DS aparece com a sigla **3DS** e "(em breve)", em cor apagada.
- [ ] Ao escolhê-lo, aparece uma mensagem que diz o que falta, e o app **não fecha**.

### PS2 (S6)

Vale para a **release v0.2 em diante**. Nenhum jogo comercial de PS2 rodou ainda neste emulador, e a velocidade no Switch
nunca foi medida: a nuvem só tem programas de teste livres. **O jogo pode não abrir, e isso também é resultado.**

**Preparar:** a ISO do **God of War II (USA)**, a mesma das medidas antigas, em `switch/rhemu/jogos/ps2/`. Se quiser, mais dois
jogos de PS2 seus, um pesado e um leve. Não precisa de BIOS. Se você tiver a do seu console, em `switch/rhemu/bios/`, ela
só é usada quando um jogo pede um módulo de dentro dela. Deixe o `rhemu.ini` no padrão (`overclock=0`).

**Medir** (o mesmo trecho e as mesmas medidas do `medir-fps.md`), no modo portátil, com bateria acima de 50% e fora da tomada:

1. Abra o jogo e chegue ao **começo da primeira fase**, depois do vídeo de abertura. Se o vídeo não aparecer, espere
   ou pule com **+**.
2. Jogue **1 minuto** sem anotar nada.
3. Aperte **+ e −** juntos e escolha **`Medir 3 minutos (FPS e som)`**. Jogue nesse trecho até aparecer "Medida de 3 minutos
   terminada". Não use o "Teste de 10 minutos" para o FPS: ele liga a comparação, que deixa o PS2 muito mais lento.
4. Repita uma vez (duas medidas por jogo). Se diferirem em mais de 3 FPS, faça uma terceira.
5. No `log.txt`, logo depois de `MEDIDA DE 3 MINUTOS TERMINOU`, estão as linhas `RESUMO portátil`.

| God of War II (USA) | FPS médio | 1% pior | Travadas | Falhas de som |
|---|---|---|---|---|
| **RhOS** v25, 03/12 (registro da partida) | 25,9 | 14,2 FPS | 1.596 em 5 min | — |
| **RhOS** v25, 03/12 (MangoHud) | 27,4 | 15,1 FPS | — | — |
| **RhOS** alfa 27, 12/12 | 21,8 | mais de 250 ms (menos de 4 FPS) | 576 em 2 min (168 por sombreador) | 304 |
| **RH-Emu**, 1ª medida (portátil) | ______ | ______ | ______ em 3 min | ______ |
| **RH-Emu**, 2ª medida (portátil) | ______ | ______ | ______ em 3 min | ______ |
| **RH-Emu**, na TV (opcional) | ______ | ______ | ______ em 3 min | ______ |
| **RH-Emu**, com overclock (opcional, abaixo) | ______ | ______ | ______ em 3 min | ______ |

- "FPS médio" e "1% pior" se comparam direto: são os quadros que chegaram à tela por segundo, e 60 é a velocidade cheia.
- "Travada" no RH-Emu é um quadro que ficou mais de 50 ms na tela. A conta exata do RhOS não está nos documentos dele, então
  compare só a ordem de grandeza, por minuto: 319 por minuto na v25 e 288 na alfa 27.

**Conferir**

- [ ] O jogo aparece com a sigla **PS2** e abre. Se não abrir, anote a mensagem.
- [ ] A imagem está certa, sem partes faltando, e o som não picota.
- [ ] O `Status` do log diz **`GS: placa de vídeo (deko3d), VU1 e GS na thread deles`**. Se disser `processador`, a placa não
      passou na conferência da abertura: anote, é importante, e o jogo fica bem mais lento.
- [ ] O `Status` diz `Jogo SCUS-97481, perfil: tabela do RH-Emu` no God of War II (USA).
- [ ] Se aparecer `O que o jogo pediu e falta:`, mande o log: é a lista do que falta para aquele jogo.
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`switch/rhemu/saves/ps2/cartao`).
- [ ] Os dois analógicos funcionam. **B = X, A = círculo, Y = quadrado, X = triângulo**; L e R = L1 e R1; ZL e ZR = L2 e R2.
- [ ] Na **segunda vez** que o jogo abre, o começo trava menos que na primeira (o código já traduzido vem do cache).
- [ ] *Opcional:* com o RH-Emu fechado, troque para `overclock=1` no `rhemu.ini` e meça de novo. O Horizon OC, que já vem no RH
      Pack, muda os clocks (sem ele, vale o sys-clk). O log diz `overclock pedido ao Horizon OC: cpu 1785 MHz gpu 768 MHz mem 1600 MHz`,
      e `clocks devolvidos ao Horizon OC` na pausa e ao sair. No portátil o próprio Horizon OC segura o vídeo num valor menor. Se o
      log disser `Uncapped Clocks`, essa opção está ligada no Horizon OC e o RH-Emu não mexe no vídeo. Esquenta e gasta mais
      bateria; volte para `0` depois.
- [ ] **Os vídeos do jogo** (abertura e cenas) aparecem, com as cores certas, sem blocos fora do lugar e na mesma hora que o som. Se
      travar neles ou andarem devagar, anote o jogo e mande o log.
- [ ] **Estado salvo:** no meio de uma fase, `Salvar estado`; jogue 1 minuto; `Carregar estado`: volta ao mesmo ponto, com imagem e
      som. Feche o jogo e o app, abra de novo e carregue outra vez. Anote quanto tempo leva para salvar (o arquivo tem até 40 MB).
- [ ] `Voltar no tempo` (5 s, 10 s e 30 s) funciona, com uma foto a cada 4 segundos (D-378). Anote se o jogo engasga.
- [ ] O mesmo jogo em `.chd` e em `.cso` abre e carrega no mesmo tempo que em `.iso`, sem engasgar nas cenas com vídeo.
- **Não é defeito nesta versão:** sem vibração; carregar um estado não desfaz o que o jogo gravou no cartão; um estado de mais de
  8 MB não sobe para a nuvem.

### PS2 e PSP na v0.3 (Prompt 4)

Vale para a **release v0.3 em diante**. O PS2 está na lista "PS2 (S6)" logo acima, já com os vídeos, o estado salvo, o `.chd`, o
`.cso` e o overclock. Falta o PSP, uns 10 minutos com um jogo que tenha vídeo de abertura e música:

- [ ] **Vídeo de abertura** (PMF): aparece com as cores certas, sem listras nem blocos, na velocidade certa e junto com o som. Pular
      com Start funciona e o jogo segue.
- [ ] **Música e vozes** (ATRAC3, ATRAC3+ e MP3): tocam, sem picotar, e a música recomeça no ponto certo quando dá a volta.
- [ ] **FPS durante o vídeo**: anote o número. O vídeo é decodificado pelo processador e a velocidade no Switch nunca foi medida.
- [ ] **Estado salvo no meio do vídeo ou da música**: salve, espere 10 segundos e carregue. A imagem e o som continuam do mesmo ponto.
- [ ] **PS1, PS2 e PSP em `.chd`; PS2 e PSP em `.cso`**: abrem como o `.iso` ou o `.cue`.
- [ ] Se faltar algo, o `Status` diz **`Funções do PSP que faltam:`**. Mande o log.

### Nintendo 64 (Prompt 5)

Vale para a **release v0.3 em diante**. Nenhum jogo comercial de N64 rodou ainda neste emulador, e a velocidade no Switch nunca foi
medida. **O jogo pode não abrir, e isso também é resultado.** Não precisa de BIOS. Uns 15 minutos, com dois jogos seus: um leve
e um pesado, em `switch/rhemu/jogos/n64/` (`.z64`, `.n64` ou `.v64`).

- [ ] O jogo aparece com a sigla **N64**, abre, passa do título e chega ao jogo, com a imagem certa e o som sem picotar. Anote o FPS do
      `RESUMO` na tabela de "Consoles 3D", no portátil e na TV. Muitos jogos de N64 rodam a 20 ou 30 no console de verdade.
- [ ] A linha **`Status`** do log diz **`Vídeo: placa de vídeo (deko3d)`**. Se disser `processador`, a placa não passou na conferência da
      abertura: anote, é importante, e o jogo fica bem mais lento.
- [ ] Se a imagem sair errada, ponha `video3d=processador` no `rhemu.ini`, abra o mesmo jogo e anote o que mudou. Depois volte para
      `video3d=auto`.
- [ ] **Controle:** analógico esquerdo = o do N64; **A = A, B = B**, **ZL ou ZR = Z**, **L e R** iguais, **+ = Start**, direcional igual;
      os **botões C** no analógico da direita (e **X = C↑**, **Y = C←**).
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`switch/rhemu/saves/n64`). O Controller Pak também funciona,
      nos jogos que gravam nele.
- [ ] Salvar e carregar estado pela barra funciona. `Voltar no tempo` também (D-378).
- [ ] Pré-converter na biblioteca termina em "pré pronto".
- **Não é defeito nesta versão:** sem vibração (Rumble Pak), sem Transfer Pak e sem 64DD; as bordas saem mais serrilhadas que no console,
  porque os filtros da saída de vídeo não foram feitos.

### Nintendo DS (Prompt 5)

Vale para a **release v0.3 em diante**. Nenhum jogo comercial de DS rodou ainda neste emulador, e a velocidade no Switch nunca foi
medida. **O jogo pode não abrir, e isso também é resultado.** Não precisa de BIOS nem de firmware. Uns 15 minutos, com dois jogos
seus: um em 2D e um em 3D, em `switch/rhemu/jogos/nds/` (`.nds`).

- [ ] O jogo aparece com a sigla **DS**, abre direto (sem o menu do DS), passa do título e chega ao jogo, com as **duas telas** certas e
      o som sem picotar. Anote o FPS do `RESUMO` na tabela de "Consoles 3D", no portátil e na TV. O DS roda a 60, e muitos jogos em 3D a 30.
- [ ] A linha **`Status`** do log diz **`3D: placa de vídeo (deko3d)`**. Se disser `processador`, a placa não passou na conferência da
      abertura: anote, é importante.
- [ ] Se o 3D sair errado, ponha `video3d=processador` no `rhemu.ini`, abra o mesmo jogo e anote o que mudou. Depois volte para
      `video3d=auto`.
- [ ] **Caneta no portátil:** o dedo na tela de baixo do jogo faz o que a caneta faria, no lugar certo (teste nos cantos). Na tela de
      cima não acontece nada.
- [ ] **Caneta na TV:** o analógico direito move o cursor e **ZR** (ou ZL, ou apertar o analógico) encosta. O cursor some sozinho.
- [ ] **Telas do DS** na barra: **Lado a lado** e **Uma sobre a outra** trocam na hora, e a caneta continua certa nos dois.
- [ ] **Botões:** iguais aos do DS (A, B, X, Y, L, R, direcional), **+ = Start**, **− = Select**.
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`switch/rhemu/saves/nds`).
- [ ] Salvar e carregar estado pela barra funciona. `Voltar no tempo` também (D-378).
- [ ] Pré-converter na biblioteca termina em "pré pronto".
- **Não é defeito nesta versão:** sem Wi-Fi, sem microfone (jogo que pede para soprar não passa dali) e sem jogos de DSi.

### Dreamcast (Prompt 5)

Vale para a **release v0.3 em diante**. Nenhum jogo comercial de Dreamcast rodou ainda neste emulador, e a velocidade no Switch nunca
foi medida. **O jogo pode não abrir, e isso também é resultado.** Não precisa de BIOS. Uns 20 minutos, com dois jogos seus, em
`switch/rhemu/jogos/dc/`: `.chd`, `.cdi`, ou `.gdi` com todas as faixas ao lado.

- [ ] O jogo aparece com a sigla **DC**, abre direto (sem a tela do console), passa do título e chega ao jogo, com a imagem certa e o som
      sem picotar. Anote o FPS do `RESUMO` na tabela de "Consoles 3D", no portátil e na TV. Muitos jogos rodam a 60, vários a 30.
- [ ] A linha **`Status`** do log diz **`vídeo: placa de vídeo (deko3d)`**. Se disser `processador`, a placa não passou na conferência da
      abertura: anote, é importante.
- [ ] Se a imagem sair errada, ponha `video3d=processador` no `rhemu.ini`, abra o mesmo jogo e anote o que mudou. Depois volte para
      `video3d=auto`.
- [ ] Olhe com atenção a **névoa** ao longe, as **sombras** embaixo dos personagens e os vidros e a fumaça (transparência). Uma foto do
      que parecer estranho ajuda.
- [ ] **Botões, pelo lugar:** B = A do Dreamcast, A = B, Y = X, X = Y, **+ = Start**. **ZL e ZR são os gatilhos**; L e R fazem o mesmo (não há meio
      curso: num jogo de corrida, o acelerador é tudo ou nada).
      O analógico esquerdo é o do controle.
- [ ] A **música do disco** toca, se o jogo tiver (os da Sega de 1999 costumam ter), e continua certa depois de salvar e carregar estado.
- [ ] Salve dentro do jogo, na VMU, feche, abra de novo: o save continua lá (`switch/rhemu/saves/dc`). Cada jogo tem a sua VMU.
- [ ] Salvar e carregar estado pela barra funciona. `Voltar no tempo` também (D-378).
- [ ] Pré-converter na biblioteca termina em "pré pronto".
- **Não é defeito nesta versão:** sem vibração, sem segundo controle e
  sem a telinha da VMU. Um jogo japonês pode mostrar quadrados no lugar de letras se o `dc_boot.bin` do seu console não estiver em `bios/`.

### Saturn (Prompt 5)

Vale para a **release v0.3 em diante**. Nenhum jogo comercial de Saturn rodou ainda neste emulador, e a velocidade no Switch nunca foi
medida. **O jogo pode não abrir, e isso também é resultado.** Não precisa de BIOS. Uns 20 minutos, com dois jogos seus, em
`switch/rhemu/jogos/saturn/`: `.chd`, ou `.cue` com todos os `.bin` ao lado.

- [ ] O jogo aparece com a sigla **SAT**, abre direto (sem a tela do console), passa do título e chega ao jogo, com a imagem certa e o som
      sem picotar. Anote o FPS do `RESUMO` na tabela de "Consoles 3D", no portátil e na TV. Muitos jogos rodam a 60, vários a 30.
- [ ] A linha **`Status`** do log diz **`vídeo: placa de vídeo (deko3d) e placa de vídeo (deko3d)`** (o primeiro é o VDP2, o segundo o VDP1). Se algum
      disser `processador`, ele não passou na conferência da abertura: anote qual, é importante.
- [ ] Se a imagem sair errada, ponha `video3d=processador` no `rhemu.ini`, abra o mesmo jogo e anote o que mudou. Depois volte para
      `video3d=auto`.
- [ ] Olhe com atenção o **chão que gira** (jogos de luta e de corrida), as **sombras** e as transparências. Uma foto do que parecer
      estranho ajuda.
- [ ] **Botões, pelo lugar:** B, A e R são **A, B e C**; Y, X e L são **X, Y e Z**; ZL e ZR são os gatilhos L e R; **+ = Start**. O analógico
      esquerdo vale como direcional, ou como o analógico do controle 3D nos jogos que o aceitam (NiGHTS, por exemplo).
- [ ] A **música do disco** toca, se o jogo tiver, e continua certa depois de salvar e carregar estado.
- [ ] Salve dentro do jogo, feche, abra de novo: o save continua lá (`switch/rhemu/saves/saturn`). Cada jogo tem a sua memória de saves.
- [ ] Salvar e carregar estado pela barra funciona. `Voltar no tempo` também (D-378).
- [ ] Pré-converter na biblioteca termina em "pré pronto".
- [ ] Só se o jogo não abrir e você tiver a BIOS do **seu** Saturn: ponha em `switch/rhemu/bios/` como `mpr-17933.bin` (americana ou europeia)
      ou `sega_101.bin` (japonesa), abra de novo e anote se mudou. O `Status` passa a dizer `BIOS: a do dono`.
- **Não é defeito nesta versão:** sem segundo controle e sem pistola. The King of Fighters '95 e Ultraman precisam do arquivo do
  cartucho deles ao lado do jogo (`<nome do jogo>.cart`); sem ele, abrem com um aviso e param.

### Novo na v0.4.2: os consoles 3D em mais um núcleo do Switch (Prompt 5, D-400 a D-407)

O vídeo do Saturn, do Dreamcast, do DS e do PSP roda agora ao lado da CPU do console, noutro núcleo do Switch, e o jogo não para no
meio do quadro para esperar a placa. A imagem tem de ser **igual** à de antes. Nada disso rodou num Switch ainda. Ligue **Mostrar
FPS** e deixe o `rhemu.ini` como veio (`video_thread=1`, `video3d=auto`).

- [ ] **Um jogo seu de cada: Saturn, Dreamcast, DS e PSP**, 3 minutos no meio do jogo. Anote o **FPS**, o **"núcleo N ms"** e o
      **"placa Y ms"** (a espera da placa) de cada um. Imagem certa, sem piscar, sem pedaço faltando e sem som picotado.
- [ ] **Os mesmos quatro com `video_thread=0`:** edite o `switch/rhemu/rhemu.ini` com o microSD no leitor, abra de novo o RH-Emu e anote os mesmos
      números no mesmo lugar do jogo. Depois volte para `video_thread=1`. A diferença é o que o núcleo a mais trouxe.
- [ ] Em um deles, **voltar no tempo** (5 s e 10 s), **salvar e carregar estado** e **Desenho 3D** → **Processador** e de volta:
      o jogo segue do ponto certo, com a imagem certa.
- [ ] **HOME e sono** no meio de um jogo 3D: volta de onde parou.
- [ ] **Teste de velocidade** outra vez, no portátil: compare com o da v0.4.1.
- [ ] No `log.txt`: `rhemu.ini lido: ... video_thread=1 ...` e, no `Status` de 60 em 60 s, `vídeo em outra thread (núcleo 1 no Switch); N tarefas,
      M esperas da CPU (T ms)`. Se a placa falhar no meio, o jogo segue pelo processador, com aviso, sem fechar.

### Novo na v0.4.2: N64, Game Boy Color e chips do SNES mais rápidos (Prompt 6, D-415 a D-425)

O RSP do N64 (som e geometria), a CPU do SA-1 e o SuperFX deixaram de ser interpretados; o RDP do N64 (a imagem) foi para outro núcleo do Switch
e o Game Boy Color ficou mais leve. Imagem e som têm de ser **iguais** aos de antes. Nada disso rodou num Switch ainda, nem com um jogo
comercial. Ligue **Mostrar FPS**, no portátil, com `video_thread=1` e `video3d=auto` (os de fábrica). Uns 20 minutos.

- [ ] **Um jogo seu de N64** (Super Mario 64, por exemplo), 5 minutos, dentro do jogo. Anote o **FPS**, o **"núcleo N ms"** e o
      **"placa Y ms"**. Imagem sem pedaço faltando nem objeto na frente do que devia tapar; som sem falha.
- [ ] No mesmo jogo de N64: **salvar e carregar estado**, **voltar no tempo** e **Desenho 3D** → **Processador** (anote o FPS também) e de volta para **Placa**.
- [ ] **O mesmo jogo de N64 com `video_thread=0`** no `rhemu.ini`: anote o FPS no mesmo lugar e volte para `1`.
- [ ] **Um jogo seu de Game Boy Color**, 3 minutos: 60 FPS e "núcleo N ms" (a estimativa é de 2 a 6 ms).
- [ ] **Um jogo seu de SA-1** (Super Mario RPG, Kirby Super Star) **ou de SuperFX** (Star Fox, Yoshi's Island), 5 minutos: FPS e "núcleo N ms" (a
      estimativa é de 9 a 11 ms com o chip sem descanso). Imagem certa, sem travar.
- [ ] **Teste de velocidade:** agora são **13 programas** (entraram o SA-1, o SuperFX e o `ps2-jogo.iso`, este duas vezes). A tela diz "Programa N de 13".
- [ ] Se um deles travar ou sair diferente, abra de novo com `cpu=interpretador` no `rhemu.ini`: se aí ficar certo, o erro é do tradutor. Mande o
      `log.txt` das duas vezes e volte para `cpu=tradutor`.

### Novo na v0.4.2: PlayStation 2 mais rápido (Prompt PS2, D-441 a D-448)

O desenho do PS2 foi para outro núcleo do Switch (pelo processador, para dois), as esperas do jogo são puladas e a placa não é mais
esperada no meio do quadro. A imagem e o som têm de ser **iguais** aos de antes. Só rodou com programas nossos e livres. Ligue **Mostrar FPS**,
no portátil, com o `rhemu.ini` como veio (`video_thread=1`, `video3d=auto`). Uns 20 minutos.

- [ ] **Budokai 3 pela placa** (o de fábrica), 5 minutos: abertura, menu e uma luta. A imagem aparece? Na luta, anote o **FPS**, o **"núcleo N ms"** e
      o **"placa Y ms"**. Na v0.4 foram **17,6 FPS e 56,4 ms**, com a tela preta: é o número a bater.
- [ ] Saia do jogo e guarde o **`log.txt`** com o nome `placa`. O log diz por onde o vídeo foi, quantas vezes se esperou por ele e, com a tela preta, onde o
      jogo está parado.
- [ ] **Budokai 3 pelo processador:** barra lateral → **Desenho 3D** → **Processador**, na mesma luta. Anote os mesmos números e guarde o
      `log.txt` com o nome `processador`. Aqui pode ficar abaixo de 30 FPS. Volte para **Placa**.
- [ ] **Imagem:** sem faixas horizontais, sem pedaço faltando e sem piscar, dos dois jeitos. Se só um deles sair errado, diga qual e, se der, mande uma foto.
- [ ] **O mesmo lugar com `video_thread=0`** no `rhemu.ini`: anote o FPS e volte para `1`.
- [ ] **Salvar e carregar estado** e **HOME** no meio da luta: o jogo segue do ponto certo.
- [ ] Outro jogo seu de PS2, se tiver: 3 minutos, os mesmos números.
- [ ] **Teste de velocidade:** o `ps2.iso` e o `ps2-jogo.iso` (este pelo processador e pela placa). Estimativas: 5,9 ms e, pelo processador, 43,6 ms.

### Novo na v0.4.2: a lista nova, a letra lisa e as capas (Prompt V, D-455 a D-463)

A tela do app foi refeita: letra lisa (a Inter, desenhada no tamanho da tela), a lista no estilo do menu do PSP (consoles numa
linha em cima, jogos numa coluna com a capa) e as capas baixadas da Libretro. O jogo em si não muda. Uns 25 minutos, com pelo
menos 5 jogos de 3 consoles no cartão e o `rhemu.ini` como veio (`capas=1`).

- [ ] **Portátil, sem internet** (modo avião): a lista abre na hora, com um quadro com o nome do console no lugar de cada capa.
      Esquerda e direita trocam o console (o ícone e "N jogos" embaixo), cima e baixo trocam o jogo, L e R pulam de letra. As
      ondas do fundo andam devagar e nada treme.
- [ ] **A barra de baixo inteira:** os botões A, Y, ←→, L R, X, − e + aparecem inteiros, nenhum cortado (antes faltava o "Y").
      Nenhum texto sai da tela nem fica por cima de outro, também com o nome mais longo que você tiver.
- [ ] **Com internet:** em alguns segundos as capas aparecem, uma por vez, e embaixo passa "Baixando capas: …". A lista não
      trava enquanto isso: ande, troque de console. Abra um jogo no meio: ele abre normal.
- [ ] **Na TV:** a mesma lista, com a letra nítida (não ampliada) e tudo dentro da tela. Ligue **Mostrar FPS** num jogo: o FPS fica
      numa pílula escura no canto, dentro da tela.
- [ ] **"Escolher capa" num jogo sem capa** (ou com a capa errada): Y no jogo → **Escolher capa**: aparecem até 10 nomes; escolha um e
      a capa troca. Feche e abra o RH-Emu: a escolha continua. **Buscar pelo nome:** digite parte do nome em inglês e escolha.
      **Apagar capa:** volta o quadro do console e não baixa de novo sozinha.
- [ ] **Uma capa sua:** pelo RH Transfer não dá (de propósito); com o cartão no PC, ponha uma imagem `.png` em
      `switch/rhemu/capas/<console>/` com o nome do arquivo do jogo. Ela aparece no lugar da baixada.
- [ ] **− → Baixar capas de todos:** as que faltavam são procuradas de novo.
- [ ] **`fundo_animado=0`** e **`tamanho_letra=grande`** no `rhemu.ini`: as ondas param; a letra fica maior e continua cabendo.
- [ ] Mande o `log.txt` (as linhas "Capas: …" e "capas: …").

### Novo na v0.4.2: PS2 e PSP abrindo e com imagem (Prompt Correção PS2 e PSP, D-560 a D-569)

Os dois jogos que falharam na v0.4.1, de novo. As causas foram achadas no código e conferidas com programas nossos e livres, **não com os
jogos**: este teste é o que diz se acabou. `rhemu.ini` como veio (`video3d=auto`, `video_thread=1`). Uns 20 minutos.

- [ ] **Budokai 3 pela placa:** abra e espere 1 minuto. Aparece a abertura, e o RH-Emu **não fecha**? Se aparecer, vá até uma luta.
      Saia e guarde o **`log.txt`** com o nome `ps2-placa`.
- [ ] **Budokai 3 pelo processador:** barra lateral → **Desenho 3D** → **Processador**, abra de novo, 1 minuto. Guarde o `log.txt` como
      `ps2-processador`. Volte para **Placa**.
- [ ] **God of War: Ghost of Sparta pela placa:** abra e espere 2 minutos (a primeira carga pode ser demorada). Aparecem os logotipos e o
      menu? Guarde o `log.txt` como `psp-placa`.
- [ ] **God of War: Ghost of Sparta pelo processador:** o mesmo, com **Desenho 3D** → **Processador**. Guarde como `psp-processador`.
- [ ] **Tela preta por mais de 5 s:** o RH-Emu troca sozinho para o processador e avisa "Tela preta pela placa". Anote se a imagem
      apareceu depois disso. Espere **35 segundos** antes de sair: o log escreve onde o jogo está parado aos 5, 15 e 30 s.
- [ ] **Se aparecer "O software foi fechado":** abra o RH-Emu **mais uma vez** (ele copia para o `log.txt` o resumo do relatório do
      Atmosphère) e só então guarde o `log.txt`. Guarde também o arquivo **`.log` mais novo** da pasta `atmosphere/crash_reports` do cartão.
- [ ] Outro jogo seu de PSP e outro de PS2, 2 minutos cada: continuam como antes ou melhor? Um jogo de PSP de 30 quadros pode ficar mais
      rápido (a espera pela tela contava quadros a mais).
- [ ] Um **estado salvo de PSP** feito na v0.4.1 ainda abre.

### Novo na v0.4.3: a nuvem com um login só, também pelo RH Launcher e pelo RH Setup (Prompt U, D-605 a D-608)

O RH Setup e o RH Launcher não pedem mais ID nem chave do Google: os dois abrem **esta mesma tela do QR** do RH-Emu (com o
argumento `--nuvem`) e o RH-Emu volta sozinho para quem chamou. Uns 15 minutos, com o Wi-Fi e o celular; sem `nuvem.ini` no cartão.
Parte 7.0k do `rhpack/docs/teste-final.md`.

- [ ] **Pelo RH Launcher, sem conta:** **RH Launcher** → **Ajustes** → **Nuvem do RH-Emu** → **A**. O RH-Emu abre **direto no QR**
      (a lista de jogos não aparece), com o rodapé "**B** voltar para o RH Launcher". Entre pelo celular: a tela diz "Conta do Google
      ligada. Voltando para o RH Launcher..." e, em 1 a 2 segundos, o RH Launcher volta sozinho. No `log.txt`: `Aberto só para a
      nuvem (--nuvem)`, `Nuvem (--nuvem): conta ligada.` e `Volta para sdmc:/hbmenu.nro`.
- [ ] **O RH-Emu já mostra a conta ligada:** **Ajustes** → **Nuvem do RH-Emu** → **A** de novo: abre a **página Nuvem** (Arquivos na
      nuvem, Subir agora, Sair da conta), sem QR. **B** (ou **−**) volta ao RH Launcher.
- [ ] **Pelo Álbum:** o mesmo atalho com o RH Launcher aberto pelo Álbum: **sem** o aviso "Aberto pelo Álbum (modo applet)".
- [ ] **Sair da conta e o RH Setup mostrar "Não ligada":** RH Setup (pela lista) → **X** até a tela 4 ("Conta ligada") → **A**: a página
      Nuvem do RH-Emu. **Sair da conta**: a página fica, com **Entrar com o Google**. **B**: volta ao **RH Setup**, tela 4, com **"Não
      ligada"**. No `log.txt`: `Volta para sdmc:/switch/rhsetup/rhsetup.nro --voltou-da-nuvem`.
- [ ] **Pelo RH Setup, com o QR:** na tela 4, **A** → o QR; entre pelo celular: o RH-Emu volta sozinho para o **RH Setup**, no **Fim**,
      com **"Conta ligada"**.
- [ ] **B no QR:** com a conta desligada, tela 4 → **A** → **B** no QR: volta ao RH Setup, tela 4, **"Não ligada"**; nada no Drive
      mudou.

### Novo na v0.4.5: PS2 passando do quadro 1 (Prompt P2, D-675 a D-685)

O Budokai 3 parava no quadro 1, com o título errado de "diferença entre tradutor e interpretador". O que se reproduziu sem o jogo está
corrigido; o resto sai escrito no log. Uns 5 minutos:

- [ ] Abra o **Dragon Ball Z - Budokai 3** com **Desenho 3D** em **Placa de vídeo** e espere **60 segundos** sem fechar.
- [ ] Diga **o que aparece na tela**: nada, um logotipo, um vídeo, o menu, ou uma mensagem de parada (copie o título dela).
- [ ] Feche e, antes de abrir o RH-Emu de novo, mande pelo **RH Transfer → 4. Pegar do console**: o `sdmc:/switch/rhemu/log.txt`, o
      `comparacao-<jogo>.txt` (só existe se o jogo parou) e, **se existir**, o `comparacao-ps2-preso.txt`.

O que procurar no log:
- `PS2: a chamada 5b vai para a função do jogo em 80075000, ...` e `PS2: GetEntryAddress (5B) de ...`: a correção principal em ação.
- `PS2: chamada 1 (ResetEE a0 ...) de ..., volta para ...`: quem chamava a 1 e a 0, que a v0.4.4 não dizia.
- `PS2: o tratador de ... já roda há ... ciclos; o resto do console continua andando`: sozinha, não é defeito.
- `PS2: o tratador de ... não voltou em ... ciclos; gira em ... foi interrompido (vez 1 de 3)`: o `ps2-preso.txt` foi gravado.
- Se parar: `O jogo pediu para sair (código ...) no quadro ...` ou `O núcleo parou no quadro ...: ...`. "DIFERENÇA ENTRE TRADUTOR E
  INTERPRETADOR" só pode aparecer com `comparar=1`; fora disso, é defeito nosso.

### Novo na v0.4.4: PS2 saindo da tela preta (Prompt P1, D-625 a D-636)

O Budokai 3 ficava com a tela preta porque procurava, na memória do kernel, uma tabela que o RH-Emu não tinha. Agora ela existe. Uns 5
minutos:

- [ ] Abra o **Dragon Ball Z - Budokai 3** com **Desenho 3D** em **Placa de vídeo** e espere **30 segundos** sem fechar.
- [ ] Diga **o que aparece**: nada, um logotipo, um vídeo, o menu. Se aparecer imagem, siga até onde der e anote o FPS.
- [ ] Feche pela barra (**Voltar à biblioteca**) e, pelo **RH Transfer → 4. Pegar do console**, mande o `sdmc:/switch/rhemu/log.txt` e, **se
      existir**, o `sdmc:/switch/rhemu/ps2-preso.txt`. Na lista do RH Transfer ele aparece com o nome `comparacao-ps2-preso.txt` (é o
      mesmo texto). Se ele não estiver na lista, não foi criado: só o log basta.

No log, o esperado: `PS2: o jogo trocou a chamada do sistema 83 por ...` e `... 5a por ...`, e depois a partida normal. Se aparecer
`PS2: laço sem saída em ...` ou `PS2: 20 s sem imagem ...`, o `ps2-preso.txt` foi gravado, e é ele que diz o próximo conserto.

### Novo na v0.4.4: login das conquistas (Prompt R, D-645 a D-654)

O login do RetroAchievements confundia: o mesmo teclado para o usuário e a senha, a mensagem do site em inglês e o erro sumindo
logo. Agora há uma página de entrar, com os dois campos separados, mensagens em português que ficam na tela e a opção de digitar
pelo celular. O RH Setup (passo 5) e o RH Launcher (Ajustes → Conquistas do RH-Emu) abrem essa mesma página. O roteiro curto está
na parte 7.0n do `rhpack/docs/teste-final.md`; aqui, o que olhar em cada tela. Uns 15 minutos, com Wi-Fi.

- [ ] **Sair da conta:** **−** → **Conquistas**: "Conectado como <você>." e **Sair da conta** (era "Desligar esta conta"). Saia.
- [ ] **A página de entrar:** **Conquistas** → **Entrar**. No topo: "Use o nome de usuário e a senha da sua conta do
      retroachievements.org. O RH-Emu guarda só a autorização do site, nunca a senha." **Entrar** fica apagada e diz o que falta
      ("Falta o usuário." e "Falta a senha.").
- [ ] **O teclado:** **Usuário**: título "Usuário do RetroAchievements", subtexto "**Passo 1 de 2**: o nome da conta, não o e-mail",
      o campo numa linha só, com "Seu usuário" apagado dentro; no máximo 20 letras. **Senha**: "Senha do RetroAchievements",
      "**Passo 2 de 2**" (ou, no campo, "Passo 2 de 2: sua senha"), as letras escondidas. Depois, a linha Senha mostra "••••••".
      **B** no teclado não muda nada.
- [ ] **Um e-mail no usuário** (com `@`): **Entrar** diz "Isso é um e-mail. Use o nome de usuário da conta..." sem ir ao site.
- [ ] **Senha errada de propósito:** "O site não aceitou o usuário ou a senha. Confira o nome de usuário (não o e-mail) e a senha.",
      em amarelo, e **fica** na página. Feche a barra e abra de novo: o aviso sumiu, o usuário também. Na tentativa certa, corrija
      **só a senha**: "Entrando como <você>..." e "Conectado como <você>.".
- [ ] **Sem internet** (modo avião), tente entrar: "Sem conversa com o RetroAchievements. Confira a internet e tente de novo.", na
      página e no item **Conquistas** da barra.
- [ ] **Pelo celular:** **Digitar pelo celular**: o QR, `http://<ip do console>:8490/`, o código de 6 números e "Só funciona na
      mesma rede Wi-Fi. Fecha em 4:59." contando. No celular, a página em português (Usuário, Senha, Código, Entrar, e o aviso da
      mesma rede Wi-Fi). Código errado: o console diz "Código errado (1 de 3). Confira os 6 números."; 3 vezes fecha a tela
      ("...a tela do celular fechou. Abra de novo para ver outro código."). Com o certo, o celular diz "Recebido" e o console entra.
      Sem Wi-Fi, a linha fica apagada com "Sem rede: use o teclado do console.". **B** fecha a tela; sozinha, fecha em 5 minutos.
- [ ] **Pelo RH Launcher e pelo RH Setup:** **Ajustes → Conquistas do RH-Emu** e o passo **5 Conquistas** do RH Setup abrem o RH-Emu
      direto nesta página (sem a lista). Ao entrar: "Conectado como <você>. Voltando para o RH Launcher..." e volta sozinho; **B** ou
      **−** também voltam.
- [ ] No `log.txt`: `Conquistas: o site recusou o login (Invalid user/password ...)`, `celular: código errado.`, `celular: recebido.`
      e `Conquistas (--conquistas): voltando para ...`. O usuário aparece como `<usuário>`; **nem** o seu usuário, **nem** a senha,
      **nem** o token.

### Novo na v0.4.3: o jogo escolhido marcado e a cena de fundo (Prompt L, D-590 a D-594)

O jogo escolhido na lista fica numa faixa clara de ponta a ponta, e o fundo da tela inteira vira uma cena do jogo escolhido
(Named_Snaps da Libretro; sem ela, a tela de título), escura e desfocada. Uns 15 minutos, com o Wi-Fi, `capas=1`,
`fundo_jogo=cena` e `fundo_animado=1` (os de fábrica) e pelo menos 10 jogos de 3 consoles. Parte 7.0l do `rhpack/docs/teste-final.md`.

- [ ] **O destaque, no portátil:** a faixa vai da borda da esquerda à da direita, com borda clara e uma marquinha na cor do console à
      esquerda; o nome do escolhido é branco, forte e maior, e a capa dele é a maior; os outros jogos têm letra menor e cinza, e a
      capa mais apagada. Aperte **A**: abre o jogo da faixa.
- [ ] **Rolar devagar:** de um jogo para o outro, a lista anda por baixo da faixa numa passagem curta (uns 120 ms). A cena do jogo
      escolhido aparece no fundo em poucos segundos (a primeira vez baixa; depois vem do cartão) e, ao trocar de jogo, o fundo
      esmaece para a do outro (uns 200 ms). No `log.txt`: `Fundo da lista: a cena do jogo escolhido (Named_Snaps; sem ela, Named_Titles)`.
- [ ] **Rolar rápido:** segure **baixo** uns 3 segundos, depois **L** e **R** algumas vezes: a lista não trava nem perde fluidez, o
      fundo não pisca para o do console; parado, a cena do jogo da faixa aparece em 1 ou 2 segundos.
- [ ] **Na TV:** o mesmo no dock, olhando do sofá: a faixa deixa óbvio qual jogo o **A** abre, e o texto continua legível em cima da cena.
- [ ] **A tela de título de reserva e o sem nada:** um jogo sem cena na Libretro fica com a tela de título; um sem as duas (um
      homebrew, por exemplo) fica com o fundo do console, com as ondas. No cartão: `switch/rhemu/capas/<console>/cenas/baixadas-jogo/`,
      `baixadas-titulo/` e `prontas-1280x720/` (e `prontas-1920x1080/` depois da TV).
- [ ] **Escolher fundo:** **Y** num jogo → **Escolher fundo**: os nomes parecidos; escolha um e veja o fundo trocar. **Apagar fundo**:
      volta o do console.
- [ ] **A imagem do dono:** um PNG ou JPG seu em `capas/<console>/cenas/<nome do arquivo do jogo>.png` vence a da Libretro (o menu
      diz para trocar o arquivo); **Apagar fundo** não apaga o arquivo.
- [ ] **Sem internet** (modo avião): a lista abre igual; os jogos que já tinham cena continuam com ela (do cartão), os outros ficam com
      o fundo do console, e nada trava.
- [ ] **`fundo_animado=0`:** a lista troca de jogo e o fundo troca sem passagem nem esmaecer. **`fundo_jogo=titulo`:** as telas de
      título primeiro. **`fundo_jogo=console`:** o fundo de antes, sem cenas (no `log.txt`: `Fundo da lista: o do console`). Volte ao de fábrica.

### Novo na v0.4.2: a nuvem só com o QR (Prompt N, D-580 a D-585)

O RH-Emu passa a trazer o cliente do Google dentro dele (posto pelo GitHub Actions, dos secrets do repositório): **sem `nuvem.ini`**.
Os dois passos do dono estão feitos (os secrets gravados e o app do Google **"Em produção"**, P-21): o `rhemu.nro` da v0.4.2 é o
primeiro com o cliente (D42-24 do pack). Uns 15 minutos,
com o Wi-Fi, o celular e um jogo que grave save (SNES ou GBA servem).

- [ ] **Sem o `nuvem.ini`** no cartão (apague o seu, se tiver, ou renomeie): **−** na lista → **Nuvem**. O QR e o código aparecem na
      hora, sem outro botão. No celular: câmera no QR, digite o código, escolha a conta, **Permitir**. A tela do console fecha sozinha e
      mostra o menu da nuvem. No `log.txt`: `Nuvem: cliente do Google: o embutido no RH-Emu` (e nada do identificador nem do segredo).
- [ ] **Enviar um save:** jogue, salve dentro do jogo, **Voltar à biblioteca**. **−** → **Nuvem** → **Arquivos na nuvem**: o save
      do jogo aparece ("iguais", depois que subir sozinho). Escolha ele → **Enviar** termina com "enviado" ou "já está igual na nuvem".
- [ ] **Apagar do cartão:** no mesmo arquivo, **Apagar do cartão** → o item pede **A de novo** → A. Aparece "apagado do cartão" e a
      lista diz "só na nuvem".
- [ ] **Baixar de volta:** **Baixar para o cartão**: volta "iguais", e o jogo abre com o save.
- [ ] **Sair da conta:** **B** → **Sair da conta**. **−** → **Nuvem** mostra o QR de novo (não precisa entrar outra vez, é só B).
- [ ] Se aparecer **"Em produção"** numa mensagem: o app do Google ainda está em teste; é o passo do Google Cloud da P-21.
- [ ] Um save posto **à mão** no Drive (fora da pasta RH-Emu) **não** aparece em Arquivos: é regra do Google, não defeito.

### Novo na v0.4.2: dois jogadores, vibração, trapaças e patches (Prompt 4, D-500 a D-511)

Uns 25 minutos, com dois controles (dois Joy-Con soltos, ou um Pro Controller e um Joy-Con), um jogo de dois jogadores, um jogo de
PS1 com vibração (ou de N64 com Rumble Pak) e, para os patches, uma tradução de fã de um jogo seu (o RH-Emu não traz nenhuma).

- [ ] **Dois controles:** abra um jogo de dois jogadores (NES, SNES, Mega Drive, PS1...). Menu do jogo → **Controles** → **Trocar
      controles**: a tela do Switch pede no máximo 2. Com um Joy-Con de lado para cada pessoa, os dois jogam, cada um no seu
      personagem. No Joy-Con sozinho, deitado: os quatro botões redondos são A, B, X e Y do console, SL e SR são L e R, o + (ou o − no
      Joy-Con esquerdo) é Start e apertar o analógico é Select. **Jogador 2** na tela Controles troca só as teclas do segundo.
- [ ] **Vibração:** num jogo de PS1 com DualShock (ou N64 com **Acessório do controle: Rumble Pak** em Controles), uma explosão ou
      batida vibra o controle de quem jogou. **Controles → Vibração: Forte** vibra mais; **Desligada**, nada. Na pausa e no menu,
      para na hora.
- [ ] **Trapaças:** num jogo de SNES ou GBA, menu → **Trapaças** → **Baixar trapaças deste jogo** (com internet): aparece a lista,
      tudo **Desligada**. Ligue uma (vidas ou dinheiro): muda na hora no jogo; desligue: volta. A página diz que as conquistas desta
      partida não são enviadas. Feche e abra o jogo: a trapaça que ficou ligada volta ligada.
- [ ] **Patch de fã:** ponha a tradução em `switch/rhemu/patches/<console>/<nome do arquivo do jogo>/` (pelo RH Transfer ou com o
      cartão no PC). Menu → **Patches** → ligue o arquivo (**Ligado, 1º**) → **Voltar à biblioteca** e abra de novo: o jogo vem
      traduzido, com o aviso "Com patch". O save do jogo traduzido começa vazio (é separado); sem o patch, o save de antes continua lá.
      Um patch de outra versão do jogo mostra "Patch não entrou" e o jogo abre normal.
- [ ] No `log.txt`: `Controles: 2 ligado(s)`, `Patch ... aplicado na memória` e, se algum não entrou, o motivo.

### Novo na v0.4.2: otimizações de velocidade (Prompt O, D-475 a D-490)

Quanto cada modo ajuda num jogo de verdade **nunca foi medido no Switch**. Escolha **um jogo seu pesado** (de preferência de PS2; se não, de
Saturn, N64 ou PSP), um ponto sempre igual (um estado salvo ajuda) e ligue **Mostrar FPS**. Uns 20 minutos, no portátil.

- [ ] **−** e **+** → **Otimizações**. Com **Vale para** em **Este jogo**, ponha **Modo de velocidade** em **Exato**. No mesmo ponto, 1 minuto:
      anote FPS, "núcleo N ms" e, se aparecer, "placa Y ms".
- [ ] O mesmo em **Equilibrado**. O som tem de ficar tão bom quanto antes ou melhor. A imagem pode ficar menos lisa quando o jogo pesa.
- [ ] O mesmo em **Rápido**. Anote também o que saiu errado na imagem (reflexo, sombra, tela preta), se algo sair.
- [ ] Ainda no Rápido, se algo saiu errado: ponha em **Não**, um por vez, **Pular efeitos de buffer** e **Pular leituras da placa**, e a
      **Velocidade da CPU** em **Normal**. Anote qual consertou: é o que entra na lista por jogo.
- [ ] **Voltar ao padrão** (na mesma página): volta a dizer "Do console (Equilibrado)".
- [ ] Um jogo **leve** de um console 3D no Equilibrado: continua a 60 (ou 30) lisos, sem pular nada.
- [ ] Um jogo de SNES: a página mostra "Do console (Exato)" e só o **Pular quadros**.
- [ ] **Leitura de disco rápida** em **Sim** num jogo de PS1 ou PS2 com carregamento demorado: conte os segundos com Não e com Sim. Se um
      vídeo ou uma música falhar, anote o jogo.
- [ ] Se tiver Dreamcast: na **TV**, **Resolução interna** em **2x** (mais nítido; anote "placa Y ms"); tire da base: continua jogando, em 1x.
- [ ] Mande o `log.txt`: cada jogo escreve o modo e as opções que valeram, e quantos quadros pulou.

### Velocidade e som (Prompt 9B)

Rode **SNES**, **Game Boy** (ou GBC) e **Game Boy Advance** (o Rayman, se tiver), 3 minutos cada, no portátil, aberto
pelo forwarder ou pelo app fixo, com **Mostrar FPS: Sim** na barra lateral.

- [ ] Na tela: **"60.0 FPS · núcleo N ms · portátil · CPU 1785 MHz"** (59,x vale); o som sem chiado nem pulos.
- [ ] Na pausa o clock volta ao normal (o contador mostra o clock de antes ao voltar ao jogo por um segundo) e volta a
      1785 MHz no jogo.
- [ ] No log, ~2 s depois de cada abertura: **`CPU: pedido 1785 MHz, real 1785 MHz`**. Com o Horizon OC também
      **`clocks pedidos`**; sem ele, **`CPU: modo de impulso do sistema ligado (1785 MHz; a GPU cai para 76,8 MHz)`**.
- [ ] As linhas de 5 em 5 s trazem **`| CPU 1785 MHz`**, `faltas` (de som) parado ou quase e, se tiver aberto pelo
      Álbum, **`| APPLET`**.
- [ ] Ao fechar cada jogo: **`Neste jogo: N quadro(s) lento(s) (núcleo acima de 16,7 ms), M falta(s) de som; aberto
      como aplicativo (forwarder ou título).`** N e M perto de zero.
- [ ] No GBA, o `Status` (a cada 60 s no log) traz **`Invalidações do tradutor: N por segundo (pico P)`**. Anote os
      números do Rayman: muitas por segundo explicam o jogo lento.
- [ ] No SNES, a imagem igual à de antes (o desenho agora é por linha e a saída tem 256 de largura sem alta resolução).
- [ ] Voltar no tempo do SNES sem travadinha a cada meio segundo.

### Controles e filtros (Prompt U1, novo na v0.3)

Uns 15 minutos, com um jogo de SNES e, se tiver, um de Game Boy. Ligue **Mostrar FPS: Sim** antes.

- [ ] **Trocar o A e o B num jogo de SNES:** barra lateral → **Controles** → **Vale para: Este jogo** → **A** e aperte o
      **B** do Switch: aparece **"Confirmar a troca"** ("O B do Switch já faz B no console"); **Sim, trocar assim**. Depois
      **B** e aperte o **A**. Feche a barra: no jogo, o B do Switch faz o A do SNES e o A faz o B. Feche e abra o jogo de
      novo: a troca continua; outro jogo de SNES continua com os botões de fábrica.
- [ ] Na mesma tela, **Atalho: Abrir o menu** → **Y**: aparece **"Recusado: sem atalho não daria para abrir o menu"**.
- [ ] **Abrir o menu pelos 3 segundos de − e +:** ponha **Atalho: Abrir o menu** em **ZL e ZR** (A, depois os dois juntos).
      No jogo, − e + rápidos não abrem mais o menu; ZL e ZR abrem; e **segurar − e + por 3 segundos** abre sempre.
- [ ] **Voltar ao padrão** na tela Controles (com **Vale para: Este jogo** e depois **Este console**): os botões e o atalho
      voltam aos de fábrica (− e + juntos abrem o menu de novo).
- [ ] **Cada filtro com o contador de FPS ligado**, no SNES, no portátil e na TV: **Sem filtro**, **Nítido**, **Suave**,
      **FSR 1**, **Linhas de TV**, **TV de tubo** e **TV de tubo leve** (no Game Boy também **Tela de portátil**). Ao trocar,
      o jogo atrás da barra já mostra o filtro, sem escurecer. Com cada um, jogue uns 20 s: **60 FPS** e o tempo do núcleo
      igual ao do Nítido. **Intensidade do filtro** fraca, média e forte nos de TV. Anote qualquer filtro que tire FPS.
- [ ] **Filtro: voltar ao padrão** volta ao Nítido (no PlayStation, ao Suave).
- [ ] No `log.txt`: **`Ajuste botao.a = b (este jogo).`**, **`Ajuste filtro = tubo (...)`** e, se o vídeo for o OpenGL,
      **`Vídeo: filtros do OpenGL prontos (todos menos o FSR 1)`**.

### S7 parte 1: barra lateral, velocidade, vídeo, FSR, voltar no tempo e pré-converter

Vale para a **release v0.3 em diante**. Uns 15 minutos. Use um jogo de SNES (ou outro console 2D) e um de PlayStation.

- [ ] **−** e **+** juntos: a barra abre à **esquerda**, com o jogo parado e escurecido atrás. Abrir, fechar e abrir de novo umas
      dez vezes com música tocando: o som some e volta **sem estalo**.
- [ ] **Velocidade** 2×: o jogo e a música andam em dobro, sem picotar, e a tela continua lisa. **Máximo**: sem som. 1× volta ao
      normal. No PlayStation, "2× (chegou a 1,…×)" no contador é certo.
- [ ] **Os ajustes valem para** → **Este jogo**, mude a velocidade, abra outro jogo: ele está em 1×.
- [ ] `log.txt` diz **`Vídeo: deko3d, tela ...`** ao abrir. Se disser OpenGL, copie as linhas em volta. Se a tela ficar preta, feche e abra
      **segurando L e R**: o app usa o vídeo antigo; mande o log.
- [ ] No portátil e na TV, com o mesmo jogo: a imagem ocupa a tela certa ao pôr e tirar da base, sem fechar.
- [ ] **Filtro da tela**: **Nítido** (pixels iguais, sem tremer na rolagem), **Suave** e **FSR 1**. Trocar não trava o jogo. Anote o FPS com
      o FSR na TV, no PlayStation.
- [ ] **Voltar no tempo** 5 s, 10 s e 30 s: o jogo volta, sem travar, e o som recomeça sem estalo. Anote se o FPS mudou em
      relação à v0.2 (as fotos do jogo são tiradas o tempo todo).
- [ ] Jogue 1 minuto e use **Voltar à biblioteca**. Na lista aparece **continuar de onde parei**: **R** volta ao mesmo ponto.
- [ ] **Biblioteca** (X) → pré-converter um jogo de cada console, na base: a barra anda e termina em "pré pronto", ou a linha de
      baixo diz por que não. O jogo pré-convertido trava menos no começo.

### S7 parte 2: Google Drive e RetroAchievements

Precisa do Wi-Fi ligado. **Nem a nuvem nem as conquistas foram usadas com uma conta de verdade**: na nuvem do projeto elas só
conversaram com servidores de mentira. Uns 20 minutos.

**Google Drive.** (Da v0.4.2 em diante, o `nuvem.ini` é opcional e o menu mostra o QR direto: veja "Novo na v0.4.2: a nuvem só com o QR".) O `nuvem.ini` do dono (o cliente do projeto RhOS, na pasta RhOS do Drive dele) vai para o console pelo RH Transfer ou pelo RH Setup: passo a passo em `rhpack/docs/teste-final.md`, parte 7g (criar um cliente novo fica só como reserva, no fim de lá).

- [ ] Sem o `nuvem.ini` preenchido, **−** na lista mostra **"Nuvem desligada: falta configurar"**, e tudo o mais funciona.
- [ ] Com ele, **−** → **Nuvem** → **Entrar com o Google**: aparece o QR e um código. O celular lê o QR; depois de permitir, o
      console mostra a conta ligada sozinho. Anote os nomes de botão do Google que estavam diferentes do guia.
- [ ] Jogue, salve **dentro do jogo**, use **Voltar à biblioteca**: no alto da lista aparece "Nuvem: trabalhando" e depois **"Nuvem
      em dia"**. No Drive, pelo celular, existe a pasta **RH-Emu** com `saves`, `estados` e `ajustes`.
- [ ] Feche o RH-Emu, apague `saves/<console>/<jogo>.srm` e `estados/<console>/<jogo>.auto.state` do microSD, abra de novo: a
      lista ainda oferece **continuar de onde parei**, e o save volta.
- [ ] **Desfazer:** **−** → **Nuvem** → **Desfazer a última troca** (com esse jogo escolhido) termina sem erro.
- [ ] Modo avião: o jogo abre em poucos segundos e joga normal. Com o Wi-Fi de volta, o save sobe sozinho.
- [ ] **Conflito** (só com dois consoles, ou pulando este item): a tela mostra as duas datas, e o escolhido vale.
- [ ] Oito dias depois, a nuvem continua ligada. Se pedir para entrar de novo, faltou o passo **Publicar** do guia.

**RetroAchievements.** Precisa de uma conta grátis em `retroachievements.org` e de um jogo que tenha conquistas lá.

- [ ] **−** → **Conquistas** → **Entrar** → **Usuário** e **Senha** (o nome de usuário, não o e-mail) → **Entrar**. Aparece
      "Conectado como <você>." (novo na v0.4.4; a seção "Novo na v0.4.4: login das conquistas" testa com calma).
- [ ] Abra o jogo: um aviso diz o nome dele e quantas conquistas tem. Ganhe uma fácil: o aviso aparece, e ela está no seu perfil
      no site, em modo **casual** (softcore).
- [ ] Barra → **Conquistas** → **Ver as conquistas**: a lista, com as ganhas em verde.
- [ ] **Modo hardcore** está **apagado**, com o motivo. É o certo: o site só aceita de emulador aprovado. Um aviso "Unknown
      Emulator" na lista também é esperado.
- [ ] **Enviar ao site** → **Não**, feche e abra o jogo: os avisos dizem **"(sem envio)"** e nada novo aparece no perfil.
- [ ] Um jogo traduzido ou modificado: "não reconheceu este arquivo" → **Escolher o jogo à mão** → a lista do site. Fica sem envio.
- [ ] O FPS com as conquistas ligadas é o mesmo de antes (anote um de PlayStation).
- [ ] `log.txt` **não** tem a sua senha nem os textos de `nuvem.ini`, `nuvem/conta.txt` e `conquistas/conta.txt`. **Não mande esses
      três arquivos para ninguém.**
- **Não é defeito nesta versão:** sem as figuras das conquistas e sem placares.
- Conquistas ganhas **sem internet** (guardadas no microSD): o roteiro está em `rhpack/docs/teste-final.md`, parte 7h
  (com a quantidade no Relatório do teste antes e depois).

<!-- As próximas fases acrescentam a subseção delas aqui, no mesmo formato. -->

### Novo na v0.4.1: PS2 com imagem (passos 2 e 3 do roteiro do topo, com mais casos; parte 7.0 do `rhpack/docs/teste-final.md`)

Uns 15 minutos, no portátil, com o **Dragon Ball Z - Budokai 3** e **mais um jogo de PS2** seu. O jogo pode não abrir, e isso também é
resultado: o `log.txt` agora diz o motivo. Ligue **Mostrar FPS** na barra.

Com cada um dos dois jogos:

- [ ] **Pela placa:** abra o jogo e, na barra (**−** e **+** juntos), confira se **Desenho 3D** está em **Placa de vídeo** (se estiver em
      Processador, troque, feche o jogo e abra de novo). Espere **1 minuto** sem mexer. Anote se aparece imagem, até onde vai e o FPS.
- [ ] **Se a tela ficar preta:** não feche. Em 5 a 15 segundos aparece um aviso embaixo, e o RH-Emu tenta sozinho: primeiro o processador e
      depois o último desenho do jogo. **Tire uma foto da tela** com o aviso e outra depois de 1 minuto.
- [ ] **Feche o jogo pela barra** (Voltar à biblioteca) e **guarde o log já**, antes de abrir qualquer outro: RH Transfer → **4. Pegar do
      console** → `rhemu-log.txt`, com o nome do jogo e "placa". O log é reescrito a cada vez que o RH-Emu abre.
- [ ] **Pelo processador:** abra de novo, **Desenho 3D** → **Processador**, feche o jogo e abra outra vez. Espere 1 minuto, anote o mesmo e
      guarde o log com o nome do jogo e "processador". Depois volte para **Placa de vídeo**.

O que o log diz: `PS2 12 s: placa | mostrou a tela do jogo, 640x448, TODA PRETA (60 de 60 quadros pretos) | Tela: ligada, ... PMODE ...`,
uma linha por segundo até 30 s; `o desenho passou para o processador` e `este jogo fica nele` quando ele troca sozinho; e, com a tela preta,
`PS2: EE: ...` e `PS2: RPC: ... sem servidor: ...`, que mostram onde o jogo está parado.

- **Não é defeito:** um estado salvo de PS2 feito na v0.4 não carrega na v0.4.1 (os saves de dentro do jogo continuam valendo). Uma carga
  com a tela preta por mais de 5 segundos pode mostrar o aviso da troca; se a placa estiver boa, o jogo volta para ela sozinho.

### Novo na v0.4: Prompts 1, 2 e Correção (faça depois do novo na v0.4.1; parte 7.0 do `rhpack/docs/teste-final.md`)

Uns 90 minutos, nesta ordem, com `overclock=1` e `video3d=auto` (os de fábrica). **Se um jogo não abrir ou parar, isso também é
resultado:** anote o jogo, o ponto e o texto da tela e mande o `log.txt`. Nada daqui rodou com um jogo comercial antes. O Status
Monitor é o do Ultrahand (**L + baixo + R3** → Status Monitor). O `log.txt` recomeça a cada abertura do RH-Emu (o anterior vira
`log-anterior.txt`): baixe pelo RH Transfer quando o passo pedir.

**1. Teste de velocidade** (Prompt 1)
- [ ] **No portátil:** lista → **−** → **Teste de velocidade**. A tela mostra "Programa N de 9" (13 a partir da v0.4.2) com a barra andando e os resultados
      embaixo; leva uns 2 minutos e termina com **"Pronto: gravado em switch/rhemu/teste-velocidade.txt"**. **A** volta à lista.
- [ ] **Na TV:** ponha o Switch no dock e rode de novo. O arquivo guarda as duas rodadas (a mais nova no fim, depois de uma linha
      `==========`).
- [ ] **B cancela:** rode uma terceira vez e aperte **B** no meio: a tela diz **"Cancelado"** e o arquivo ganha a rodada com
      **"CANCELADO com o B"**.

**2. PS2: Dragon Ball Z - Budokai 3** (Correção)
- [ ] **Pela placa:** abra o `.iso` que fechava. Ele não fecha mais o app. Anote até onde vai, se a imagem aparece e o FPS. O log
      tem cada passo da abertura e do primeiro quadro (`Vídeo:`, `GS:`) e, se a placa falhar, uma linha que diz o erro e que o jogo
      segue pelo processador.
- [ ] **Se mesmo assim ele fechar:** abra o mesmo jogo de novo. Aparece **"Fechou com erro da última vez: 3D pelo processador (menu:
      Desenho 3D)"** e ele abre pelo processador. Na barra, **Desenho 3D** → **Placa de vídeo** volta para a placa.
- [ ] **Pelo processador** (barra → **Desenho 3D** → **Processador**): anote o FPS (era 9,7) e se há imagem. Se a tela continuar
      preta, deixe 1 minuto: o log traz os registradores da tela, que faltavam para achar a causa.
- [ ] Baixe já o `rhemu-log.txt` e o `rhemu-log-anterior.txt` (RH Transfer → **4. Pegar do console**) e guarde com "budokai" no nome.

**3. PSP: um `.cso` comercial** (Correção)
- [ ] O que dizia "o executável está criptografado": abre, passa do título e chega ao jogo. O log diz **`PSP: abrindo pelo EBOOT.BIN
      (descriptografado na memória)`** (ou pelo `BOOT.BIN`). Salve, feche, abra de novo: o save continua lá.

**4. PS1 sem a BIOS, e fechar pelo HOME** (Correção e Prompt 1)
- [ ] Tire a sua BIOS de `switch/rhemu/bios/` e abra um jogo. O `Status` diz **`BIOS: OpenBIOS (livre, dentro do app)`**. Chegue ao
      jogo e salve no cartão. Se um jogo falhar, ponha a sua BIOS de volta e anote se com ela funciona.
- [ ] Com o jogo aberto, o Status Monitor mostra a CPU a **1785 MHz**. Aperte **HOME** → **Fechar** (sem o menu do RH-Emu). No
      Status Monitor da tela inicial, a CPU voltou ao normal do perfil (1020 MHz no Original). Abra o RH-Emu de novo: o save está no
      jogo e **R** na lista ("continuar de onde parei") volta ao ponto. No `log-anterior.txt`: **`O sistema pediu para fechar o
      RH-Emu (HOME > Fechar ou desligar): fechando o jogo pelo caminho normal.`**, **`Onde parou: guardado.`** e **`Saindo (rc 0).`**.
- [ ] **HOME sem fechar** (num jogo de SNES): o som some sem estalo e o jogo para; uns 10 s na tela inicial e volte: continua de onde
      estava e o FPS volta a 60. No `log.txt`: **`Sem o foco (HOME ou outro applet por cima): jogo parado, save gravado, clock
      devolvido`** e **`De volta ao foco`**.
- [ ] **Sono:** botão de ligar no meio do jogo, acorde e volte: continua normal. No `log.txt`: **`De volta do sono: som do silêncio,
      ritmo do zero, clock pedido de novo`**.

**5. Discos e o que antes era recusado** (Correção)
- [ ] **Um jogo de dois discos** (PS1, PS2, Saturn ou Dreamcast), com os dois arquivos na mesma pasta e nomes iguais fora o "(Disc 1)"
      e "(Disc 2)". Ele aparece na lista e a barra tem **Trocar disco: disco 1 de 2**. Quando o jogo pedir, escolha o outro com a
      direita e aperte **A**: a tampa abre por 2 segundos e o jogo aceita o disco. Salve um estado no disco 2, feche, abra e carregue:
      ele põe o disco certo.
- [ ] **Um jogo de Windows CE no Dreamcast** (Sega Rally 2 é o mais conhecido): abre. Anote até onde vai.
- [ ] **N64:** GoldenEye 007, se tiver (usa a tradução de endereços que faltava). Anote até onde vai.
- [ ] **SNES com chip no cartucho:** Star Fox ou Yoshi's Island (SuperFX), Super Mario RPG ou Kirby Super Star (SA-1), Super Mario Kart
      (DSP-1), Star Ocean ou Street Fighter Alpha 2 (S-DD1). O `Status` traz **`Chip do cartucho: ...`**. Anote o FPS: a
      velocidade no Switch nunca foi medida (até a v0.4.1, o SuperFX e o SA-1 são interpretados; desde a v0.4.2, não).
- [ ] **NES fora dos seis circuitos de antes** (Castlevania III, Punch-Out!!, Batman: Return of the Joker, Gimmick!...): abre, com
      imagem certa e o som extra, se o cartucho tiver.
- [ ] **Um jogo em `.zip`** (de cartucho) e, se tiver, um `.7z`, um `.pbp` de PS1, um `.cdi` de Dreamcast ou um `.zso`: abrem.

**6. Mais leves: laços de espera e tradutor mais enxuto** (Prompt 2; GBA, DS, N64, Dreamcast, Saturn, PS1 e PSP)
- [ ] Um jogo de cada um desses consoles que você já conhece, 3 minutos: imagem, som e velocidade certos, sem travar em tela de
      carregamento, na troca de fase nem nos vídeos.
- [ ] Com **Mostrar FPS: Sim**, anote o **"núcleo N ms"** de cada jogo; nos 3D aparece também **"(placa Y ms)"**.
- [ ] No log, o `Status` traz **`Laços de espera: N achados; X ciclos pulados por segundo`**, uma linha por processador. N em zero num
      jogo lento diz que ele espera de outro jeito. Se um jogo travar ou ficar diferente, abra de novo com `comparar=1` no
      `rhemu.ini` (fica bem mais lento): comparando, nenhum laço é pulado.

**7. Voltar no tempo, Álbum e o `rhemu.ini`** (Correção)
- [ ] **Voltar no tempo** no PS2, no PSP e no Dreamcast: 5 s e 10 s. Anote se o jogo engasga a cada 4 segundos.
- [ ] **Um jogo 3D aberto como applet** (pelo Álbum): se a memória livre parecer pouca, o aviso **"pode faltar memória"** vem antes, com
      **Abrir assim mesmo** e **Voltar**. Abrir não fecha o app; se a memória acabar, ele volta para a lista com o motivo. Um jogo de
      SNES pelo Álbum abre e roda.
- [ ] **O seu `rhemu.ini` antigo:** depois de abrir o RH-Emu, os valores que você mudou continuam iguais e, no fim do arquivo, estão as
      chaves novas com o comentário. O log diz quais entraram.

**8. Guardar para o Claude ler**
- [ ] Pelo **RH Transfer** → **4. Pegar do console** → **Ver arquivos**: **`rhemu-teste-velocidade.txt`** (as rodadas do portátil e da
      TV), **`rhemu-medidas.txt`** (uma linha por jogo fechado: data, console, jogo, FPS e tempos; nada da sua conta) e
      **`rhemu-log.txt`**, mais os dois logs do Budokai 3 do passo 2.

- **Não é defeito nesta versão:** 3DS e jogos só de DSi (v0.5); vibração, mais de 2 jogadores, trapaças e patches (v0.5); no SNES, SD
  Gundam GX e dois jogos de shogi (chips DSP-3, ST-0011 e ST-0018) abrem com aviso e param; no DS, um arquivo com o começo ainda
  cifrado precisa da `bios7.bin`; pacote com senha.

### Novo na v0.4.1: som sem ruído (Prompt S; parte 7.0b do `rhpack/docs/teste-final.md`)

O ruído em todos os consoles vinha de o som do Switch ficar sem som para tocar de 7 a 11 vezes por segundo (D-535, D-536). Foi
corrigido e medido só na nuvem, com uma imitação do serviço de som: **este é o primeiro teste num Switch**. Uns 15 minutos.

- [ ] **Teste de som, uma vez:** lista → **−** → **Teste de som**. O apito de 5 s tem de sair liso, sem chiado nem estalo; depois, 5 s
      de uma musiquinha no NES. Se der, ouça com fone. A tela mostra os números.
- [ ] **Um jogo de NES, um de SNES e um de GBA**, 3 minutos cada, **no portátil** (alto-falante e fone) e **na TV**: o ruído sumiu? Anote
      por jogo: "limpo", "chiado" (constante) ou "estalo" (de vez em quando).
- [ ] No mesmo jogo de SNES: pausa e volta, **2×** e de volta a 1×, **voltar no tempo**, HOME e volta, sono e volta. O som some e volta
      sem estalo.
- [ ] **Um jogo que não chega a 60 FPS** (3D pesado): o som fica mais grave ou mais lento, mas não picota.
- [ ] Se tiver, **um jogo europeu** (PAL) de SNES ou NES: anda na velocidade dele (50 FPS), não acelerado.
- [ ] No `log.txt`: **`Som: audren 48 kHz, 4 buffers de 480 amostras, repostos a cada 5 ms por uma thread`** ao abrir (se disser **`a thread do som
      não abriu`**, mande o log) e, a cada 5 s, **`som: fila 60% (de 48% a 72%), faltas 0, emendas 0, ajuste de ...`**. **Faltas** não sobe com o jogo a 60 FPS.
- [ ] **Guardar para o Claude ler** (RH Transfer → **4. Pegar do console**): **`rhemu-log.txt`**, **`rhemu-teste-som.txt`** e
      **`rhemu-teste-som.wav`**. Se o ruído continuar, estes três dizem se ele nasce antes ou depois do RH-Emu: o `.wav` é o que foi
      mandado ao Switch.

## 7. O `rhemu.ini`

Fica em `sdmc:/switch/rhemu/rhemu.ini`. Se ele não existir, o RH-Emu cria um com estes valores e com
comentários em português:

| Chave | Valores | Padrão | O que faz |
|---|---|---|---|
| `comparar` | `0` ou `1` | `0` | Liga o modo de comparação, em todos os consoles, desde o primeiro quadro |
| `cpu` | `tradutor`, `ir` ou `interpretador` | `tradutor` | CPU de todos os consoles: o gerador ARM64, a IR interpretada ou o interpretador instrução por instrução |
| `segundos` | número inteiro | `0` | Fecha o RH-Emu sozinho depois de tantos segundos de jogo (`0` = nunca) |
| `cache` | `0` ou `1` | `1` | Guarda o código traduzido de cada jogo, sem limite de tamanho (D-377). Só com menos de 300 MB livres no cartão saem os caches dos jogos parados há mais tempo, com aviso (`0` = sem cache). O `cache_mb` da v0.3 não limita mais nada |
| `video3d` | `auto` ou `processador` | `auto` | Quem desenha o 3D do PSP e o vídeo do PS2: a placa de vídeo, se ela passar na conferência da abertura, ou o processador |
| `so_dock_ou_carregando` | `0` ou `1` | `0` | Pré-converter e Otimizar só com o Switch no dock ou carregando (`0` = sempre; padrão desde o Prompt 9B) |
| `overclock` | `0` ou `1` | `1` | Durante o jogo, pede ao Horizon OC (ou ao sys-clk) a CPU a 1785 MHz (no PS2, os clocks do perfil do jogo) e devolve na pausa, na lista e ao sair; sem os dois, o modo rápido do sistema nos consoles 2D sem FSR (padrão `1` desde o Prompt 9B) |
| `ritmo` | `som` ou `tela` | `som` | Num tranco, `som` roda um quadro a mais (se couber) para a música não atrasar; `tela` roda sempre um por quadro da tela e o som se estica (D-538) |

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
| "Este cartucho usa um circuito (mapper N) que o RH-Emu não conhece" ao abrir o NES | O jogo abre assim mesmo, mas pode travar ou aparecer errado. Anote o jogo e o número |
| SNES com FPS baixo e "núcleo" acima de 16,7 ms | Se o `Status` diz `Chip do cartucho: SuperFX` ou `SA-1`, é o chip (interpretado até a v0.4.1; traduzido desde a v0.4.2). Anote o jogo e o número |
| "Este jogo usa o chip ..., que o RH-Emu não tem" | O jogo abre assim mesmo e deve parar logo. Anote o nome |
| "Fechou com erro da última vez: 3D pelo processador" | O jogo tinha fechado com a placa de vídeo. Volte em **Desenho 3D**; mande o `log-anterior.txt` |
| O RH-Emu fecha ou trava | O `log.txt` é gravado linha a linha e vai até onde o app chegou |
| Imagem ou som estranhos no NES, sem diferença na comparação | A CPU está certa; o problema é da PPU ou da APU, que ficam fora da comparação. Anote o jogo e o trecho |
| A tela do Álbum não apareceu (seção 3) | Mande o `log-anterior.txt` |
| `Aviso do cache: ... descartado` | O cache desse jogo era de outra versão do RH-Emu ou estava cortado; foi jogado fora e refeito. Normal depois de atualizar o RH-Emu |
| `thread: núcleo 2 RECUSADO` ou `prioridade ... RECUSADA` | O sistema não deixou a thread de tradução no 3º núcleo ou com prioridade baixa. O jogo funciona igual; anote em qual abertura apareceu |
| Na base, a biblioteca continua em **"Em pausa: o Switch não está no dock nem carregando"** | O RH-Emu não viu o dock. Anote se o log tem `Aviso: psm ... não abriu`. Dá para seguir com `so_dock_ou_carregando=0` no `rhemu.ini` |
| Barra **vermelha** com "pré erro" | A linha embaixo da lista (jogo selecionado) e o `log.txt` dizem o erro. Anote o texto |
| `PAROU NO LIMITE` na linha `Descoberta:` | O jogo tem código demais para a varredura; o que faltou é traduzido ao vivo. Anote o jogo |
| `sessão 1` também na 2ª abertura do NES | O cache não foi gravado ao voltar à lista. Confira se a pasta `cache/` existe no microSD e se o cartão tem espaço |

## 9. O que mandar de volta

- `log.txt` e `log-anterior.txt`;
- `comparacao-<jogo>.txt`, se existir;
- o nome dos dois jogos e a marcação da seção 6 (o que passou e o que não passou);
- o `teste-velocidade.txt`, o `medidas.txt` e os logs do Budokai 3 (seção "Novo na v0.4");
- o `teste-som.txt` e o `teste-som.wav` (seção "Novo na v0.4.1").
- o `log.txt` da seção "Novo na v0.4.3: a nuvem com um login só" (as linhas do `--nuvem` e da volta).

## Controles

| Switch | NES | SNES |
|---|---|---|
| A, B, X, Y | A (A ou X), B (B ou Y) | A, B, X, Y (mesma posição) |
| L, R | — | L, R |
| + / − | Start / Select | Start / Select |
| Direcional ou analógico esquerdo | Direcional | Direcional |
| **− e + juntos** | Barra lateral | Barra lateral |

- **Lista (v0.4.2):** A joga, ZR continua de onde parou, Y abre as opções do jogo (com a lista vazia, lê a pasta de novo), esquerda e
  direita trocam o console, L e R pulam de letra, X abre a biblioteca, − abre os ajustes, + sai.
- **Barra lateral:** cima e baixo andam, esquerda e direita mudam o valor, A escolhe, B volta.
- **Fim do teste:** A volta ao jogo, + sai do RH-Emu.
