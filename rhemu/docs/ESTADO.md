# RH-Emu — estado atual (resumo)

**Este arquivo é o resumo.** Os detalhes ficam em `decisoes.md` (até a D-138, mais D-170 a D-174, do Prompt 5B, D-175 a D-190, do Prompt 9B, e D-195 a D-204, do Prompt U1, D-230 a D-241, da v0.4 (Prompt 1), e D-245 a D-258, da v0.4 (Prompt 2), e D-370 a D-395, do Prompt Correção, e D-330 a D-332, do Prompt 7 (a publicação), e D-535 a D-542, do Prompt S (o som; D-543 a D-549 sem uso); D-400 a D-407, do Prompt 5 (vídeo dos consoles 3D noutra thread); D-415 a D-425, do Prompt 6 (N64, GBC e chips do SNES; D-426 a D-434 sem uso); D-435 a D-440, do Prompt PS2 Correção; D-441 a D-448, do Prompt PS2 (velocidade; D-449 a D-454 sem uso); D-455 a D-463, do Prompt V (o visual novo e as capas; D-464 a D-474 sem uso); D-475 a D-490, do Prompt O (otimizações de velocidade; D-491 a D-499 sem uso); D-580 a D-585, do Prompt N (a nuvem só com o QR; D-586 a D-589 sem uso); D-590 a D-594, do Prompt L (o jogo escolhido marcado e a cena de fundo; D-595 a D-604 sem uso); D-515, do Prompt F1 (RH-Emu 0.4.1; D-516 a D-524 sem uso); D-550 a D-553, do Prompt F2 (RH-Emu 0.4.2; D-554 a D-559 sem uso); D-605 a D-608, do Prompt U (o `--nuvem`; D-609 a D-614 sem uso); D-615 a D-617, do Prompt F3 (RH-Emu 0.4.3; D-618 a D-624 sem uso); D-625 a D-636, do Prompt P1 (PS2 sem imagem; D-637 a D-644 sem uso); D-645 a D-654, do Prompt R (o login das conquistas; D-655 a D-664 sem uso); D-665 a D-667, do Prompt F4 (RH-Emu 0.4.4; D-668 a D-674 sem uso); as D-191 a D-194 e D-205 a D-224 ficaram sem uso, e a D-259 também), `PLANO.md`
(visão, fases, versões) e `pendencias.md`. Decisões antigas: procure com `grep` (ex.: `grep -n "D-79" rhemu/docs/decisoes.md`),
sem ler o arquivo inteiro. O RH Pack tem o seu em `rhpack/docs/ESTADO.md`. Última atualização: 02/01/2027 (Prompt P2: o PS2 parando no quadro 1, D-675 a D-685; antes, o Prompt F4: o RH-Emu 0.4.4 publicado no RH Pack v0.4.4, D-665 a D-667; antes, o Prompt R: o login das conquistas, D-645 a D-654).

## Prompt P2 (02/01/2027): PS2 parando no quadro 1 (D-675 a D-685; D-686 a D-694 sem uso)

No `main`, para a v0.4.5; a versão continua 0.4.4. **Nada rodou num Switch nem com o jogo.**

- **O que o log da v0.4.4 mostrou:** o Budokai 3 passa da busca no kernel (P1) e para no quadro 1, com o título errado de "diferença".
- **Provado, com programas nossos que falham no código de antes:**
  - o nosso kernel respondia 0 no lugar da função que o jogo pôs na chamada 0x5B, e o remendo da TLB guardava endereços errados. Agora
    toda chamada trocada vai para a função do jogo, menos uma lista fechada (D-675 a D-677);
  - a função do jogo voltava para o lugar errado e pulava o resto do código. Agora volta para EPC + 4, com os registradores de antes (D-678);
  - um tratador que esperava uma DMA ou um relógio fechava o jogo. Agora o resto do console anda com ele, e um que não volta nunca é
    interrompido, sem fechar (D-679 a D-681);
  - as chamadas 1 (`ResetEE`) e 0 não existiam (D-682).
- **Só o jogo diz:** quem chama a 1 e a 0, qual tratador não voltava e o que ele espera, e se há imagem depois disso.
- **O próximo log explica:** o título certo de cada parada (D-683) e o `ps2-preso.txt` em toda parada e em todo tratador interrompido (D-684).
  As linhas novas estão em `diagnostico.md`.
- **Testes:** `ps2-remendo`, nove programas, com e sem a thread da VU1 (D-685). Hashes de antes iguais; custo de +0,0024%. A bateria inteira está rodando no Actions ([53319168153](https://github.com/Rholow/rhos/actions/runs/53319168153), `5cf0365`).
- **Falta:** publicar a v0.4.5 e o dono fazer "Novo na v0.4.5: PS2 passando do quadro 1" (`teste-final.md`; parte 7.0o do pack).

## RH-Emu 0.4.4 publicado (Prompt F4, 02/01/2027), no RH Pack v0.4.4 (D-665 a D-667; D-668 a D-674 sem uso)

- **Release:** [v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4), tag `v0.4.4` no commit `18a5541`
  ([build 53294719908](https://github.com/Rholow/rhos/actions/runs/53294719908), conferência 24/24; por fora, 107 certas e 0 falhas).
  - A bateria inteira ficou verde no [run 53274498576](https://github.com/Rholow/rhos/actions/runs/53274498576) (`959a831`, o mesmo
    código): PC e Windows, ARM64 pelo qemu, ASan e UBSan e o `rhemu.nro`.
  - A chave do cache do `rhemu.nro` terminou em `-g837e650b96ed` (não `-g0`), e o `.nro` da release tem o cliente do Google embutido,
    com NACP 0.4.4, igual nos dois zips, em `switch/MeusApps/` e solto na release (D-667). A v0.4.3 foi apagada.
- **Entraram:** o Prompt **P1** (o PS2 saindo da tela preta: a tabela de chamadas do kernel, o detector de laço e o `ps2-preso.txt`) e
  o Prompt **R** (o login das conquistas mais claro e o `--conquistas --voltar`, que o RH Setup e o RH Launcher usam) (D-665). Nada ficou
  de fora; para a v0.5 ficam o Nintendo 3DS, os jogos só de DSi e o resto de `pendencias.md`.
- **Teste no console:** a seção "Primeiro: o roteiro da v0.4.4", no topo do `teste-final.md` (D-666): o login das conquistas (sair, o
  teclado, a senha errada, o celular e o RH Launcher → Ajustes), o Budokai 3 pela placa por 30 s e o God of War: Ghost of Sparta, com as
  linhas do log de cada passo. Mandar o `sdmc:/switch/rhemu/log.txt` de cada passo e, se existir, o `sdmc:/switch/rhemu/ps2-preso.txt`.

## Prompt R (02/01/2027): login do RetroAchievements mais claro e uma conta só (D-645 a D-654; D-655 a D-664 sem uso)

Na release v0.4.4 (RH-Emu 0.4.4). **Nada rodou num Switch.**

- **Causa:** o login usava o mesmo teclado, sem título, para o usuário e para a senha; não dizia "o nome de usuário, não o e-mail"; a
  recusa do site aparecia em inglês e sumia no quadro seguinte. O site (RAWeb, lido no GitHub) só acha a conta pelo nome de usuário,
  nunca pelo e-mail, e o `access_denied` é de e-mail não confirmado (D-652).
- **O que mudou:**
  - o teclado do Switch com título, subtexto ("Passo 1 de 2"/"Passo 2 de 2"), guia e máximo, numa linha quando cabe (D-645);
  - a página "Entrar no RetroAchievements": Usuário, Senha, Entrar e "Digitar pelo celular", um campo corrigível sem o outro, B apaga a
    senha, e nada vai ao cartão antes de o site aceitar (D-649);
  - as mensagens em português, que ficam até tentar de novo ou fechar a barra (D-646, D-648); "Conectado como X" e "Sair da conta";
  - o usuário fora do log, como `<usuário>` (D-647);
  - "Digitar pelo celular": QR, `http://IP:8490/` e um código de 6 números; servidor só com a tela aberta, só da rede local, 3 códigos
    errados fecham, 5 minutos no máximo (`src/app/celular.cpp`, D-650, D-651);
  - `--conquistas --voltar rhsetup|rhlauncher`: abre direto na página e volta para quem chamou (D-653). O RH Setup 0.4.1 (passo 5) e o
    RH Launcher 0.3.5 (Ajustes → Conquistas do RH-Emu) usam isso, sem login próprio (D44-1 a D44-4).
- **Testes:** `app-conquistas` e `conquistas` (D-654), com um cliente HTTP de verdade para o celular. O `rhemu.nro` só compila no Actions.
- **Actions:** bateria do RH-Emu verde no [53250307798](https://github.com/Rholow/rhos/actions/runs/53250307798) (`fab8dcc`: PC e Windows, ARM64, ASan/UBSan; o `rhemu.nro` do mesmo código compilou no [53237963328](https://github.com/Rholow/rhos/actions/runs/53237963328)); o `build` do pack verde no [53267104580](https://github.com/Rholow/rhos/actions/runs/53267104580) (`bafbc11`, conferência 24/24, a pré-release `rhpack-teste` atualizada). Antes, duas falhas minhas, corrigidas: o `teste_app_conquistas.cpp` não compilava no Windows (D-654) e o `build` não achava "--nuvem --voltar" no `rhsetup.nro` e esperava 23 telas do RH Launcher (D44-5).
- **Falta:** o dono fazer "Novo na v0.4.4: login das conquistas" (`teste-final.md`; parte 7.0n do pack).

## Prompt P1 (02/01/2027): PS2 sem imagem, a causa da tela preta do Budokai 3 (D-625 a D-636; D-637 a D-644 sem uso)

Na release v0.4.4 (RH-Emu 0.4.4). **Nada rodou num Switch nem com o jogo.**

- **Causa (D-625):** o jogo troca duas chamadas do sistema (`SetSyscall` 0x83 e 0x5A) e procura os endereços das funções dele na memória do
  kernel para achar a tabela de chamadas. O nosso kernel recusava a 0x83 e não tinha tabela nenhuma: o laço não acabava.
  **Provado** num programa nosso, que para no código antigo com o mesmo retrato do log e liga a tela no novo. **Só o jogo diz** se ele
  segue até a imagem depois disso. O `Deci2Call` (D-566) não era a causa.
- **Correção (D-626):** tabela de 256 chamadas em `0x80011F80`, trechos nossos, `SetSyscall` que escreve nela e `FindAddress`. Estados
  salvos antigos abrem. Junto, quatro erros do que o jogo lê na partida (ROM, endereço de chip, `GetCop0` e os relógios 2 e 3 parados, D-634).
- **Se ele parar de novo (D-627 a D-632):** um detector prova o laço instrução por instrução e grava `ps2-preso.txt` (também como
  `comparacao-ps2-preso.txt`, que o RH Transfer baixa); uma busca no kernel que nunca acha nada sai por uma página reservada; aos 20 s
  sem imagem o arquivo sai mesmo sem laço.
- **Não feito:** a busca estática no ELF e a isca com oráculo (D-633), porque partiam de uma leitura do log que não se confirmou.
- **Testes:** `ps2-busca` (D-636), oito programas com e sem a thread da VU1; passa no PC e no ARM64 (qemu).
  Nos dois, `ps2.iso` e `ps2-jogo.iso` dão os hashes de antes; o `ps2-jogo.iso` custa +0,0007% de instruções. No PC, os 190 testes passam (o `http` é pulado).
  No Actions: PC e Windows inteiros na [execução 53233873455](https://github.com/Rholow/rhos/actions/runs/53233873455) (`202230c`); ARM64
  inteiro (151 testes) e ASan/UBSan (95 de 95 na parte do PS2) na [53235988896](https://github.com/Rholow/rhos/actions/runs/53235988896)
  (`f4e6770`, o mesmo código do PS2 com o Prompt R por cima). Na primeira, 4 testes do ASan foram cortados pelo tempo e 24 não rodaram.
- **Resolvido pelo Prompt R:** a partir do `f4e6770` o Windows não compilava no Actions (`teste_app_conquistas.cpp` incluía
  `arpa/inet.h`); corrigido no `fab8dcc` (D-654), com a bateria verde no [53250307798](https://github.com/Rholow/rhos/actions/runs/53250307798).
- **Falta:** o dono fazer "Novo na v0.4.4: PS2 saindo da tela preta" (`teste-final.md`; parte 7.0m do pack).

## RH-Emu 0.4.3 publicado (Prompt F3, 01/01/2027), no RH Pack v0.4.3 (D-615 a D-617; D-618 a D-624 sem uso)

- **Release:** [v0.4.3](https://github.com/Rholow/rhos/releases/tag/v0.4.3), tag `v0.4.3` no commit `ed173a7`
  ([build 53197312571](https://github.com/Rholow/rhos/actions/runs/53197312571), conferência 24/24; por fora, 72 certas e 0 falhas).
  - A bateria inteira ficou verde no [run 53182210600](https://github.com/Rholow/rhos/actions/runs/53182210600) (`512a548`, o mesmo
    código): PC e Windows, ARM64 pelo qemu, ASan e UBSan e o `rhemu.nro`.
  - A chave do cache do `rhemu.nro` terminou em `-g837e650b96ed` (não `-g0`), e o `.nro` da release tem o cliente do Google embutido,
    com NACP 0.4.3 (D-617). A v0.4.2 foi apagada.
- **Entraram:** o Prompt **U** (o `--nuvem --voltar`: o RH Setup e o RH Launcher abrem o QR do RH-Emu, e ele volta para quem chamou) e o
  Prompt **L** (o jogo escolhido numa faixa clara e a cena do jogo de fundo) (D-615).
- **Teste no console:** a seção "Primeiro: o roteiro da v0.4.3", no topo do `teste-final.md` (D-616): o Budokai 3 pela placa e pelo
  processador, o God of War: Ghost of Sparta, a lista nova e a nuvem com um login só, com as linhas do log de cada passo.

## Prompt L (01/01/2027): o jogo escolhido bem marcado e uma cena do jogo de fundo (D-590 a D-594; D-595 a D-604 sem uso)

Na release v0.4.3 (RH-Emu 0.4.3). **Nada rodou num Switch**: o roteiro está em
`teste-final.md`, "Novo na v0.4.3: o jogo escolhido marcado e a cena de fundo" (parte 7.0l do pack).

- **Destaque (D-590):** o escolhido fica parado numa **faixa clara de ponta a ponta**, com borda e uma marca na cor do console, o nome
  em letra forte de 17 pontos e a capa de 50; os outros em cinza e com a capa a 65%. A lista anda por baixo da faixa em **120 ms**
  pelo relógio (`Passagem`), emendando quando se rola rápido.
- **Fundo do jogo (D-591):** uma segunda instância de `capas::Capas` (`Opcoes`: `cenas/`, tipos `jogo` e `titulo`, `fundo`), com a mesma
  fonte e a mesma busca de nome das capas: **Named_Snaps**; sem ela, **Named_Titles**; sem as duas, o fundo do console de antes. A
  imagem do dono em `capas/<console>/cenas/<nome>.png` vem primeiro e nunca é apagada. Desfocada e escurecida (`preparar_fundo`, só
  inteiros), com **esmaecer de 200 ms** (`Tela::cobrir`, NEON no Switch). Baixa sozinha com `capas=1`; sem internet, tenta depois.
- **Desempenho (D-592):** o fundo pronto fica no cartão no tamanho da tela (`cenas/prontas-1280x720/`, `prontas-1920x1080/`, com a
  marca da imagem de origem; ler leva 24 ms no PC, fazer mais gravar 190 ms); na memória só o escolhido, os dois vizinhos e o que está
  na tela (`perto`); tudo sai ao abrir um jogo. Na TV, a lista com 300 jogos trocando de jogo a cada 8 quadros (sempre esmaecendo) foi de
  1,9 para 3,9 a 4,2 ms por quadro no PC; parado, é uma cópia da tela, como as ondas. Com `fundo_animado=0`, sem passagem nem esmaecer.
  A medida no ARM64 pelo plugin do qemu não foi feita (o qemu desta sessão não tem o plugin): conta por cima, o esmaecer de 1080p em
  NEON dá uns 6 milhões de instruções por quadro (uns 6 ms a 1020 MHz) só durante os 200 ms da troca.
- **`rhemu.ini` e menu (D-593):** `fundo_jogo=cena|titulo|console` (fábrica `cena`); no menu do jogo (Y), **Escolher fundo** (os nomes
  parecidos da lista de cenas) e **Apagar fundo**; "Baixar capas de todos" baixa também as cenas.
- **Testes (D-594):** `capas` ganhou as cenas (a do dono, a cena, o título de reserva, nada, sem internet, rolar com no máximo 3 na
  memória, o pronto do cartão sem refazer, outro tamanho, o dono trocando a imagem, Escolher fundo, `fundo_jogo=titulo`, `capas=0`) e o
  desenho da lista com o escolhido destacado (a faixa nas duas pontas, a borda, o nome forte e maior e os outros apagados, no portátil e
  na TV). Hashes novos da lista, iguais no PC e no ARM64 (qemu, nesta sessão).
- **Bateria nesta sessão:** o PC inteiro 187 de 187 (menos o `cache` e o `preconverter`, que não foram mexidos), sem aviso de compilação; o `capas` também no ARM64 pelo qemu, com os mesmos hashes; no GitHub, o `rhemu.nro` do Switch do `c07e989` compilou verde ([run 53179322458](https://github.com/Rholow/rhos/actions/runs/53179322458)); o resto daquele run (PC e Windows, ARM64, ASan e UBSan) ainda rodava no fim da sessão.
- **Falta:** o dono fazer a parte 7.0l do `rhpack/docs/teste-final.md` no portátil e na TV.

## Prompt U (01/01/2027): a nuvem aberta pelo RH Setup e pelo RH Launcher, `--nuvem` (D-605 a D-608; D-609 a D-614 sem uso)

Na release v0.4.3 (RH-Emu 0.4.3). Um login só para o pack inteiro: o QR do Google do RH-Emu (D-584).

- **`--nuvem --voltar rhsetup|rhlauncher`** (D-605): o RH-Emu abre direto na tela do QR, sem a lista e sem jogo; com a conta já
  ligada, abre a barra na página Nuvem ("Sair da conta", "Arquivos na nuvem"). Os argumentos são lidos por `ler_argumentos`
  (`app.cpp`), o mesmo no PC e no Switch; um `--voltar` desconhecido vira `rhlauncher`.
- **A volta** (D-606): ao entrar ("Conta do Google ligada. Voltando para o RH Setup..."), ao apertar B no QR ou ao fechar a barra,
  o RH-Emu sai e o `main.cpp` faz `envSetNextLoad` para `switch/rhsetup/rhsetup.nro --voltou-da-nuvem` (ou `hbmenu.nro`, o RH
  Launcher, com o mesmo argumento; sem o RH Setup no cartão, vai para o RH Launcher). `volta_da_nuvem` escolhe o caminho.
- **Sem o aviso do Álbum** com `--nuvem` (D-607): a tela da nuvem não precisa da memória de um jogo.
- **Testes** (D-608): `app-nuvem` ganhou os argumentos, a volta, o QR direto e o B, o login que volta sozinho e a página Nuvem com
  a conta e o "Sair da conta". `main.cpp` e `app.cpp` compilaram para o Switch sem aviso.
- **Falta:** a parte 7.0k do `rhpack/docs/teste-final.md` no console (seção "Novo na v0.4.3" do `teste-final.md` do RH-Emu).

## RH-Emu 0.4.2 publicado (Prompt F2, 01/01/2027), no RH Pack v0.4.2 (apagado no Prompt F3; D-550 a D-553)

- **Release:** [v0.4.2](https://github.com/Rholow/rhos/releases/tag/v0.4.2), tag `v0.4.2` no commit `cb832db`
  ([build 53151045499](https://github.com/Rholow/rhos/actions/runs/53151045499), conferência 24/24).
  - A bateria inteira ficou verde no [run 53132778848](https://github.com/Rholow/rhos/actions/runs/53132778848) (`7c46bcc`, o mesmo
    código): PC e Windows, ARM64 pelo qemu, ASan e UBSan e o `rhemu.nro`.
  - O `rhemu.nro` dos dois zips, a cópia em `switch/MeusApps/RH-Emu.nro` e o solto da release são iguais e têm o NACP 0.4.2.
  - O `rhemu.ini` é igual ao `config/rhemu.ini`, com as 19 chaves novas. A GPL 3.0 e a licença da Inter vão junto (D42-25 do pack).
- **Os secrets do Google chegaram (D-551).** A chave do cache do `rhemu.nro` passou de `-g0` a `-g837e650b96ed`.
  - O `.nro` da release traz o cliente embutido, conferido sem ler os valores.
  - O zip não leva `nuvem.ini`.
  - Os dois passos do dono da P-21 estão feitos.
- **Entraram todos os prompts depois da v0.4.1:** 5, 6, PS2, V, Correção PS2 e PSP, N, O e 4 (D-550). As seções de cada um estão logo abaixo.
  Nenhum prompt pronto ficou de fora.
- **Para a v0.5:** Nintendo 3DS, jogos só de DSi e o resto de `pendencias.md` (Transfer Pak, Wi-Fi e microfone do DS, o Prompt 3, o pulo medido
  no PS1, no N64 e no Dreamcast, e a lista do que o Rápido quebra).
- **Velocidade (D-552):** a tabela v0.4.1 → v0.4.2 por console, em Exato, Equilibrado e Rápido, está em `desempenho.md`
  ([run 53125806525](https://github.com/Rholow/rhos/actions/runs/53125806525)). Os números são ms por quadro a 1785 MHz, pelo processador.

  | Console | Exato | Equilibrado | Rápido | Na v0.4.1 |
  |---|---|---|---|---|
  | Game Boy Color | 2,6 | 2,2 | 2,2 | 12,4 |
  | SNES com SuperFX | 9,3 | 9,2 | 9,2 | 16,1 |
  | PlayStation | 9,0 | 9,0 | 6,0 | 8,9 |
  | PS2, o do Teste de velocidade | 6,0 | 6,0 | 6,0 | 30,6 |
  | PS2, carga de jogo | 39,0 | 10,4 | 10,4 | 277,8 |
  | PSP | 11,4 | 3,0 | 3,0 | 20,5 |
  | N64 | 22,0 | 22,0 | 21,9 | 29,5 |
  | DS | 7,8 | 7,6 | 5,4 | 11,9 |
  | Dreamcast | 3,3 | 3,3 | 3,3 | 3,5 |
  | Saturn | 45,7 | 11,7 | 11,9 | 49,8 |

  Os 2D ficam de 0,7 a 8,4 ms.
- **Teste:** a seção "Primeiro: o roteiro da v0.4.2" do `teste-final.md` (e a do pack), nesta ordem:
  1. o Teste de velocidade;
  2. o Budokai 3, pela placa e pelo processador;
  3. o God of War: Ghost of Sparta;
  4. a lista nova com capas;
  5. o som;
  6. os outros consoles;
  7. as Otimizações;
  8. dois jogadores, vibração, trapaças e patches;
  9. a nuvem pelo QR.

  Guardar o `log.txt`, o `medidas.txt` e o `teste-velocidade.txt`, mais o `teste-som.txt` e o `.wav` e os relatórios do `crash_reports`.

## Prompt 4 (01/01/2027): 2 jogadores, vibração, trapaças e patches de fã — na release v0.4.2 (D-500 a D-511)

**Nada rodou num Switch, com dois controles de verdade nem com um patch de fã de verdade**: o roteiro está em `teste-final.md`,
"Novo na v0.4.2: dois jogadores, vibração, trapaças e patches" (parte 7.0i do pack). No máximo 2 jogadores, pedido do dono: nada de
multitap nem de 3 ou 4 controles.

- **Dois jogadores (D-500 a D-502):** `Core::portas()` (no máximo `kMaxPortas` = 2): NES, SNES, Mega Drive, Master System, PS1, PS2, N64,
  Dreamcast e Saturn com 2; os portáteis e o Game Gear com 1. O app lê até 2 controles (o terceiro nunca), com "Jogador 1" e
  "Jogador 2" na tela Controles (`botao.*` e `botao2.*`, nas camadas de sempre) e "Trocar controles" (o applet do Switch, até 2). No
  Switch: Joy-Con sozinho de lado (os quatro botões redondos são A/B/X/Y, SL/SR são L/R, + ou − é Start, o clique do analógico é
  Select; `joycon_lado=girar`), o par ou o Pro Controller.
- **Vibração (D-503, D-504):** `Core::vibracao(jogador)`; PS1 e PS2 (DualShock e DualShock 2, também pela padman), N64 (Rumble Pak no
  lugar do Controller Pak: Controles → "Acessório do controle"), Dreamcast (Puru Puru no encaixe 2) e GBA (Drill Dozer e WarioWare:
  Twisted!). `vibracao` Desligada/Fraca/Normal/Forte; para na pausa, na barra e ao sair; HD Rumble no Switch.
- **Trapaças (D-505 a D-507):** página "Trapaças" com o `cheats/<console>/<jogo>.cht` (formato da Libretro, também o avançado), tudo
  desligado de fábrica, a escolha guardada no jogo, "Baixar trapaças deste jogo" (só o arquivo do jogo, da libretro-database, CC BY-SA
  4.0). Memória direta em todos; Game Genie (NES, SNES, MD, GB, SMS/GG), Pro Action Replay (SNES, Saturn), GameShark (GB, GBA, N64,
  PS1), Action Replay e CodeBreaker (GBA, DS), CWCheat (PSP), `.pnach` (PS2). "Não aceito" na tela; trapaça ligada corta o envio das
  conquistas da partida, com aviso.
- **Patches de fã (D-508 a D-510):** página "Patches" com `patches/<console>/<jogo>/`: IPS, BPS, UPS, xdelta e PPF nos cartuchos, xdelta
  e PPF nos discos (também .chd, .pbp, .cdi, CSO e ZSO), na ordem escolhida, valendo na próxima abertura, só na memória. CRC de origem
  conferido (BPS, UPS), Adler-32 do xdelta e bloco do PPF: o que não bate avisa e o jogo abre sem ele. Save e estados separados
  ("<jogo> + <patch>"); capa igual; conquistas pelo hash com patch, desligadas com aviso se o site não conhece.
- **Nuvem (D-511):** os ajustes novos sobem nos `.conf` de sempre; `.cht` e patches nunca.
- **Testes novos:** `app-jogadores` (1, 2 e 3 controles, GB com 1, vibração que chega e para, trapaças na RAM e na ROM, download pela
  lista da pasta, patches IPS e BPS feitos aqui conferidos pelo CRC, ordem errada avisando, estado separado, hash das conquistas),
  `vibracao` (PS1, PS2, N64, DC e GBA pelos programas), `remendos` (os cinco formatos, discos aos pedaços e, onde há xdelta3, patches
  dele), `core` (decodificação de cada tipo de código) e `nuvem` ("ajustes do Prompt 4"). Hashes de imagem e som dos testes antigos
  iguais (com um jogador, tudo igual).
- **Bateria:** `tools/testar-ci.sh tudo` na sessão: PC 187/187 e ARM64 (qemu) 148/148, Windows e Switch sem aviso. No GitHub,
  o `rhemu.yml` do `1290ee5` ficou verde ([run 53111517145](https://github.com/Rholow/rhos/actions/runs/53111517145): PC e Windows,
  ASan e UBSan nas duas metades, ARM64 em 2 h 02 min com a folga da D-490; o Switch veio do que já estava compilado). No meio, o
  `app-jogadores` falhou uma vez no CI (o download das trapaças numa máquina carregada passava dos 30 quadros): agora espera o
  download acabar (`1290ee5`). Os hashes de imagem e som dos testes antigos continuam iguais.
- **Falta:** o dono fazer a parte 7.0i do `rhpack/docs/teste-final.md`. D-512 a D-514 ficaram sem uso.

## Prompt O (01/01/2027): otimizações de velocidade em todos os consoles — na release v0.4.2 (D-475 a D-490)

**Nada rodou num Switch nem com um jogo comercial**: o roteiro está em `teste-final.md`, "Novo na v0.4.2: otimizações de velocidade" (parte
7.0j do pack). O que cada opção faz, de onde veio, os riscos e o que o 3DS vai precisar: `otimizacoes.md`.

| Opção | Onde existe |
|---|---|
| Pular quadros (Desligado, 1, 2, 3, Automático) | todos os consoles |
| Velocidade da CPU do console | PS1, PS2, PSP, N64, DS, Dreamcast, Saturn ("Mais rápida" só PS2, PSP e N64) |
| Pular efeitos de buffer | PSP, PS2, N64, Dreamcast |
| Pular leituras da placa | PSP, PS2, N64, DS, Dreamcast, Saturn |
| Leitura de disco rápida | PS1, PS2, PSP, Saturn, Dreamcast e o cartão do DS |
| Pular quadros repetidos | PSP, PS2 |
| Cache de texturas preguiçoso | PSP |
| Resolução interna (0,5x, 1x, 2x só na TV) | Dreamcast |

- **Modos (D-484):** Exato (fábrica nos 2D), Equilibrado (fábrica nos 3D: pulo automático e o que não muda a imagem) e Rápido (tudo; pode quebrar
  jogos). Cada item pode ser mudado à parte, por jogo, console ou todos. No Exato, os hashes de imagem e de som são os de antes.
- **Página Otimizações** na barra lateral (D-486) e nove chaves novas no `config/rhemu.ini`.
- **Lista por jogo (D-485):** `config/otimizacoes-jogos.txt`, com 1.300 códigos de PSP e PS2 tirados do PPSSPP e do PCSX2, e uma do dono no cartão. Nenhum
  desses jogos foi testado aqui.
- **Código:** `src/core/otimiza.hpp` (núcleos), `src/core/otimizacoes.*` (modos e lista), `Atraso` em `src/app/ritmo.hpp`.
- **Testes novos:** `otimizacoes-perfis` e `otimizacoes-<console>` (cada opção ligada e desligada, som idêntico com o pulo, o Exato igual), e a
  página e as camadas no `app`.
- **Medida (ms por quadro no Switch a 1785 MHz, estimativa; pulo no máximo, 3 de cada 4; tabela inteira e como ler em `desempenho.md`):**

  | Console (programa mais pesado) | Exato | Equilibrado | Rápido |
  |---|---|---|---|
  | NES / Game Boy / GBC / GBA | 3,4 / 1,7 / 2,6 / 2,4 | 2,4 / 1,4 / 2,2 / 0,8 | 2,4 / 1,4 / 2,2 / 0,8 |
  | Mega Drive / Master System / SNES | 3,2 / 1,6 / 9,3 | 2,7 / 0,7 / 9,2 | 2,7 / 0,7 / 9,2 |
  | PlayStation | 9,0 | 9,0 | 6,0 |
  | PSP | 11,4 | 3,0 | 3,0 |
  | PlayStation 2 | 39,0 | 10,4 | 10,4 |
  | Nintendo 64 | 51,2 | 51,2 | 39,1 |
  | Nintendo DS | 7,8 | 7,6 | 5,4 |
  | Dreamcast | 3,3 | 3,3 | 3,3 |
  | Saturn | 45,7 | 11,7 | 11,9 |

  Os programas de PS1, N64 e Dreamcast têm um buffer só: neles o pulo não age, e o ganho dele nesses consoles não foi medido.
- **Bateria:** inteira verde no `1290ee5` ([run 53111517145](https://github.com/Rholow/rhos/actions/runs/53111517145)): PC e Windows 187 de 187 mais 2; ARM64 148 de 148 mais 2;
  ASan e UBSan 95 + 93, sem achado e sem corte. O `http` é pulado (compilado sem a libcurl). O `rhemu.nro` compilou no `f322306` (o código é o mesmo).
- **Falta:** o dono fazer a parte 7.0j e dizer que jogos quebram no Rápido e com qual opção: isso entra nas seções nossas da lista.

## Prompt Correção PS2 e PSP (31/12/2026): jogos abrindo e com imagem — na release v0.4.2 (D-560 a D-570)

Partiu dos logs do dono (v0.4.1): Budokai 3 (PS2) fechando o RH-Emu e God of War: Ghost of Sparta (PSP) com a tela preta. **Nada rodou num
Switch nem com os jogos**; os passos estão em `teste-final.md`, "Novo na v0.4.2: PS2 e PSP abrindo e com imagem" (parte 7.0h do pack).

| O que o log mostrou | Causa | Situação |
|---|---|---|
| PS2: a placa leu o endereço 0x17b0000 | O compilador de sombreadores (UAM) libera a troca de um registrador um ciclo cedo demais, e a placa lê com meio endereço | **Provada** e corrigida (D-561) |
| PS2: nenhum módulo do IOP, nenhum RPC, tela desligada | O `scePrintf` da Sony gira até o console de depuração (`Deci2Call`) devolver o pacote, e o nosso kernel nunca devolvia | **Não era** a do Budokai 3 (D-625): o laço é o da chamada 0x83. O conserto do `Deci2Call` (D-566) continua valendo |
| PS2: o RH-Emu fecha | O log acaba antes. Fechados os caminhos suspeitos: lote ruim, troca com a placa trabalhando (D-562) | **Não provada**: o próximo log traz o lugar (D-560) |
| PSP: tela preta com a CPU rodando | Uma espera que nunca acabava: fila e sinais do GE (D-563) ou leitura de arquivo interrompida por callback (D-564) | **Provável**: defeitos provados contra a saída de um PSP de verdade |

- **Log na hora e relatório do Atmosphère** (D-560): cada linha vai para o cartão ao ser escrita; ao abrir depois de um fechamento, o
  `log.txt` recebe o motivo, o PC, o LR e 10 linhas da pilha, como deslocamento no `rhemu.nro`.
- **PSP:** `scePower_469989AD` (D-565), `sceDisplayWaitVblankStartMulti` contando da última espera (D-569: jogos de 30 quadros perdiam
  tempo), 12 programas a mais do pspautotests iguais ao PSP.
- **Rede de segurança do PS2 também no PSP** (`src/core/rede_imagem.hpp`, D-568): "PSP 1 s" a "PSP 30 s", troca para o processador com 5 s de
  preto e, por thread, onde a CPU espera.
- **Testes novos:** `fechamento`, `psp-imagem` e, no `ps2-disco`, a partida pelo disco com módulo e RPC (D-567).
- **Bateria:** `rhemu.yml` verde no main no `0cbe8de`: PC, Windows, ASan e UBSan (163 de 163) e ARM64 (130 de 130), no
  [run 53072139252](https://github.com/Rholow/rhos/actions/runs/53072139252); o `rhemu.nro` do mesmo código saiu no
  [run 53055052518](https://github.com/Rholow/rhos/actions/runs/53055052518). Hashes dos outros consoles iguais (D-569). O teste `conquistas` deixou
  de depender da velocidade da máquina (D-570).
- **Falta:** o dono fazer a parte 7.0h do `rhpack/docs/teste-final.md` com a v0.4.2 e mandar os logs. D-571 a D-579 ficaram sem uso.

## Prompt N (31/12/2026): a nuvem só com o QR Code, sem nuvem.ini — na release v0.4.2 (D-580 a D-585)

**Nada rodou num Switch nem com o Google de verdade**: o roteiro está em `teste-final.md`, "Novo na v0.4.2: a nuvem só com o QR" (parte
7.0g do pack). **Os dois passos do dono foram feitos em 01/01/2027** (P-21 em `pendencias.md`, D-551): os secrets estão gravados, o app do
Google está "Em produção", e o `rhemu.nro` da v0.4.2 é o primeiro com o cliente embutido (chave do cache `-g837e…`, não `-g0`).

- **Cliente embutido (D-580):** o build lê os secrets `RHEMU_GOOGLE_ID` e `RHEMU_GOOGLE_SEGREDO` e põe os dois embaralhados no
  `rhemu.nro` (`cmake/cliente_google.cmake`, `src/nuvem/embutido.cpp`), fora de qualquer `strings` e da regra do pack que procura
  credenciais nos binários. Só os passos que compilam o `.nro` e os que calculam a chave do cache recebem os secrets; o GitHub os
  mascara nos logs. A chave do cache do `rhemu.nro` muda quando os secrets mudam (`-g<resumo>`, `-g0` sem eles). Sem os secrets, o
  build passa e nada muda.
- **Ordem (D-581):** o `nuvem.ini` do cartão, se existir e estiver certo (troca o cliente); senão o embutido; sem os dois, "falta
  configurar". O log diz qual foi usado, sem os valores.
- **Entrar (D-584):** sem conta, o item **Nuvem** já mostra o QR e o código; a tela fecha sozinha depois do "Permitir" no celular; A
  tenta de novo se o pedido falhar. O código ainda é digitado no celular (o Google não dá um endereço com ele dentro). **"Sair da
  conta"** (era "Desligar esta conta") apaga o token. Mensagens de recusa dizem que o app do Google precisa estar **"Em produção"** e
  onde (D-582).
- **Arquivos na nuvem (D-583):** saves, estados e cartões de memória (PS2 e PSP), com "iguais", "diferentes", "só na nuvem" ou "só no
  cartão": enviar, baixar, trocar e apagar (da nuvem vai para a lixeira do Drive; do cartão fica uma cópia para o Desfazer). Por regra
  do Google (escopo `drive.file`, o único de arquivos do login pelo QR), só aparecem a pasta "RH-Emu" e o que o RH-Emu criou.
- **Secrets (D-585, D-551):** a sessão não pôde gravar (o proxy recusa os secrets do Actions), então o `nuvem.ini` do Drive não foi lido. O
  dono gravou os dois em 01/01/2027, e o run 53132778848 (Prompt F2) compilou o `rhemu.nro` com eles.
- **Testes:** `nuvem` (cliente embutido e a volta do embaralhamento, a ordem, as mensagens, a página Arquivos inteira) e `app-nuvem`
  (o QR na hora, a página Arquivos pelo robô, Sair da conta). **Bateria inteira verde no main**, no `93e4da6`
  ([run 53049795462](https://github.com/Rholow/rhos/actions/runs/53049795462)): PC e Windows, ARM64 pelo qemu, ASan e UBSan, e o
  `rhemu.nro` do Switch (ainda sem os secrets: chave do cache com `-g0`).

## Prompt V (31/12/2026): visual novo, letra lisa e capas — na release v0.4.2 (D-455 a D-463)

**Nada rodou num Switch**: o roteiro está em `teste-final.md`, "Novo na v0.4.2: a lista nova, a letra lisa e as capas" (parte 7.0f do pack).

- **Letra lisa:** a **Inter 4.1** (rsms/inter, SIL OFL 1.1; Regular e SemiBold, com todos os acentos e as setas dos botões),
  desenhada pelo **stb_truetype** (nothings/stb, domínio público ou MIT), com suavização e cache das letras. A Noto Sans ficou de fora:
  arquivos maiores, e a Inter já era a dos acentos do RH Boot (D-455). A fonte 8x8 só fica de reserva, se a Inter não abrir.
- **A Tela do app no tamanho da tela** (1280×720 no portátil, 1920×1080 na TV), com o layout em pontos de 640×360; toda letra é
  desenhada nesse tamanho, sem ampliar (D-456). O PSP continua com a tela dele.
- **A lista no estilo do menu do PSP** (D-457): os consoles numa linha em cima, com um ícone nosso (formas simples) e a quantidade; os
  jogos numa coluna, com a capa, o nome grande e uma linha menor (última vez jogado, tempo, save na nuvem, "onde parou"); ondas
  suaves no fundo (`fundo_animado`). **Botões que mudaram:** ZR continua de onde parou (era o R), L e R pulam de letra, Y abre as
  opções do jogo. **Desenho da lista na TV: 3,72 milhões de instruções ARM64 por quadro, 3,4 ms a 1020 MHz** (meta: 4 ms).
- **Tudo dentro da tela** (D-458): texto posto pela largura medida, que diminui e depois quebra a linha, nunca corta. O teste
  `app-telas` passa por todas as telas no portátil e na TV e falha se um texto sair da área segura ou ficar por cima de outro.
  A barra lateral, os avisos, o FPS e os testes usam o mesmo estilo (D-459).
- **Capas** (D-460 a D-462): ficam em `capas/<console>/`. A ordem é: a imagem do dono; a escolha guardada; o nome oficial pelo
  CRC ou pelo código do disco (o `.dat` do libretro-database, baixado uma vez); o nome do arquivo; o nome sem as etiquetas. A
  imagem é a Named_Boxarts da libretro-thumbnails, baixada numa thread, uma por vez, e reduzida para 160 px. Sem internet, aparece o
  quadro do console e nada trava. No menu do jogo: "Escolher capa" (10 parecidos), "Buscar pelo nome" (swkbd) e "Apagar capa";
  no menu da lista, "Baixar capas de todos". Chaves novas: `capas`, `tipo_capa`, `fundo_animado` e `tamanho_letra` (D-461).
- **Testes** (D-463): `capas`, com a Libretro de mentira, mais o hash da lista com e sem capas, o mesmo no PC e no ARM64; e o
  `app-telas`. Os dois são obrigatórios no `testar-ci.sh`.
- **Conferido na nuvem:** `testar-ci.sh` no PC (161 de 161), no ARM64 (127 de 128 da primeira vez: o `conquistas`, que mede o tempo
  do envio, perdeu o prazo com a máquina cheia e passou 3 vezes seguidas sozinho; ele não foi mexido) e no Switch (sem avisos); no
  GitHub, o RH-Emu inteiro verde no [run 53022487275](https://github.com/Rholow/rhos/actions/runs/53022487275) (`1d82f0b`) e no
  [run 53032268699](https://github.com/Rholow/rhos/actions/runs/53032268699) (`42e286e`, junto com o fim do Prompt PS2), e o
  build com "Montar e conferir o pack" de verdade, 23 de 23, no [run 53042358551](https://github.com/Rholow/rhos/actions/runs/53042358551).
- **Falta:** o dono conferir no console (a lista no portátil e na TV, a barra de baixo inteira, as capas com internet, "Escolher
  capa"). O 3DS fica sem capa (não há repositório na lista).

## Prompt PS2 (31/12/2026): PlayStation 2 mais rápido — na release v0.4.2 (D-441 a D-448)

Estimativa a 1785 MHz (instruções ARM64 no qemu), por quadro; tabelas em `desempenho.md`. **Nada rodou num Switch.**

| Cena | Antes | Depois |
|---|---|---|
| `ps2.iso`, pelo processador | 30,9 ms | 5,9 ms (núcleo 0) e 2,4 ms (núcleo 1) |
| `ps2-jogo.iso` (nosso, umas 17 telas pintadas por quadro), pelo processador | 277,8 ms | 7,1 ms (núcleo 0) e 43,6 ms (núcleos 1 e 2) |
| `ps2-jogo.iso`, pela placa | — | 8,3 ms (núcleo 0) e 7,2 ms (núcleo 1), sem contar o tempo da placa, que só o Switch mede |

- **O que mudou:** desenho pelo processador refeito com vetores e textura aberta uma vez (D-442); GS noutra thread (`gs_fila.*`, D-443) e, sem a placa, em duas
  metades (D-446); laços de espera na RAM pulados (D-444); VIF em vetores e placa sem espera à toa (D-445). Imagem e som iguais nos 55 programas do
  ps2autotests e nos dois discos nossos.
- **EFU da VU1 igual à do console, bit a bit** (`conta_ps2.hpp`, D-447): a lista de diferenças foi de 7 para 6 programas.
- **Budokai 3: a causa da lentidão não está provada.** O log da v0.4.1 não chegou. As suspeitas corrigidas: a CPU esperava a placa em todo quadro, e o jogo
  rodava de verdade as voltas de espera. O número a bater é 17,6 FPS e 56,4 ms.
- **Bateria:** `rhemu.yml` verde no main no `d310e68`, com PC e Windows, ASan e UBSan, ARM64 (qemu) e Switch ([run 53017721801](https://github.com/Rholow/rhos/actions/runs/53017721801)).
- **Falta:** o dono medir o Budokai 3 pela placa e pelo processador (`teste-final.md`, "Novo na v0.4.2: PlayStation 2 mais rápido"; parte 7.0e do pack). Pelo
  processador, uma cena cheia de transparência ainda passa de 33 ms.

## Prompt 6 (31/12/2026): N64 com o RSP traduzido, Game Boy Color mais leve e chips do SNES — na release v0.4.2

Estimativa a 1785 MHz (instruções ARM64 no qemu), por quadro; tabela em `desempenho.md`. **Nada rodou num Switch.**

| O quê | Antes | Depois | Decisão |
|---|---|---|---|
| N64, cubo | 29,4 ms numa thread | CPU 3,5 + RDP 22,0 em paralelo, pelo processador | D-423, D-424 |
| N64, RSPTrans3DRectangle | 8,3 | 2,6 | D-424 |
| N64, `rsp.z64` (nosso, RSP sem descanso) | 106,4 | 49,3 | D-416, D-417 |
| Game Boy, gb240p | 5,5 | 1,7 | D-418 |
| Game Boy Color, ucity | 12,4 | 2,5 (a meta era 8) | D-418 |
| SNES, SA-1 sem descanso | 12,9 | 8,7 | D-419, D-420 |
| SNES, SuperFX sem descanso | 16,1 | 10,8 | D-421 |

- **N64:** o RSP (escalar e vetorial) está no tradutor universal, com o microcódigo guardado por conteúdo; o RDP pinta no núcleo 1
  (`src/core/n64/rdp_fila.*`, `video_thread`) e a CPU só espera quando lê um endereço ainda não pintado.
- **O cubo ainda passa de 16,7 ms pelo processador** (perto de 45 FPS). No Switch o padrão é a placa, que a estimativa não conta. O que
  falta, em ordem de ganho: D-425.
- **PlotPixel 256x192:** não faltavam duas linhas; a imagem do autor é de uma versão mais velha do programa (D-422). Nenhum hash mudou.
- **Testes novos:** programas de RSP e de GSU sorteados no modo de comparação; `video-thread-n64`, `video-thread-placa-n64`, `n64-t0`,
  `n64-programas-t0` e `n64-placa-t0`.
- **Bateria inteira verde no main** ([run 52990607665](https://github.com/Rholow/rhos/actions/runs/52990607665), no `2ada835`): PC, Windows, PC com ASan e UBSan, ARM64 e Switch.
- **Falta:** o dono medir um jogo de N64, um de GBC e um de SA-1 ou SuperFX (`teste-final.md`, "Novo na v0.4.2"; parte 7.0d do pack).

## Prompt S (30/12/2026): som sem ruído — na release v0.4.1 (RH-Emu 0.4.1)

- **A causa, em todos os consoles desde sempre:** o serviço de som do Switch só conhece 4 buffers por voz, e o app só os repunha uma vez
  por quadro. Ele secava de 7 a 11 vezes por segundo com a fila do app cheia, sem contar falta. Somavam-se o ajuste de taxa em degraus, um
  reamostrador grosso e, no SNES, uma subida de 32 para 48 kHz repetindo amostras (D-535, D-536, D-537, D-539).
- **Agora:** uma thread só do som repõe a cada 5 ms (`src/switch/som_audren.hpp`, `src/app/fila_som.hpp`); reamostrador de 96 coeficientes;
  `AjusteTaxa` (`audio.hpp`); `Ritmo` (`src/app/ritmo.hpp`, chave `ritmo=som|tela`, `som` de fábrica); jogo pesado estica o som em vez
  de picotar; jogos europeus andam a 50 (rodavam a 60) (D-538).
- **Números no teste (seno de 1 kHz, quadros normais):** 10 dB → 94 a 95 dB; de 100 a 154 buracos em 14 s → nenhum; maior salto
  29.000 → 3.817, o do próprio som. Núcleos contra emuladores de referência: nenhum ruído a mais (D-535, D-539).
- **Diagnóstico:** linha do som no `log.txt` a cada 5 s (D-540) e **Teste de som** no menu da lista (`teste-som.txt` e `teste-som.wav`, D-541).
- **Testes novos `som` e `som-caminho`**, obrigatórios no PC e no ARM64 (D-542). **Limite:** tudo foi medido com uma imitação do serviço de som; nada
  rodou num Switch (P-24; `teste-final.md`, "Novo na v0.4.1"). Bateria inteira verde no `ca513e0` ([run 52792328099](https://github.com/Rholow/rhos/actions/runs/52792328099)); o build do
  Switch passou no `fb25e2b`, com o mesmo código.

## Prompt 5 (31/12/2026): vídeo dos consoles 3D noutra thread — na release v0.4.2 (D-400 a D-407; D-408 a D-414 sem uso)

- **Estimativa a 1785 MHz, desenho pelo processador:** Saturn 49,8 → 45,7 ms (CPU 4,1, vídeo 45,7), Dreamcast 3,5 → 3,3 ms (CPU 3,3, vídeo 0,2), DS 11,9 → 7,8 ms (CPU 7,8, vídeo 4,6) e PSP celshading 20,5 → 11,4 ms (CPU 9,4, vídeo 11,4) ([run 52944870790](https://github.com/Rholow/rhos/actions/runs/52944870790); `desempenho.md`).
- **Segunda thread de vídeo** (`src/core/g3d/fila_video.*`), no núcleo 1 do Switch: VDP1 e VDP2 do Saturn, PowerVR2 do Dreamcast, 3D e 2D do DS e
  GE do PSP. Desenha de cópias das memórias de vídeo. `video_thread=0` no `rhemu.ini` desliga (D-401 a D-406).
- **Placa sem espera no meio do quadro** (D-400): o trabalho fica em voo até alguém precisar dele ou até o fim do quadro seguinte. Se a placa falha
  ali, aquele quadro é refeito pelo processador, com as mesmas entradas.
- **Quadro, som e estado salvo iguais** com a thread ligada e desligada, no PC, na placa (OpenGL do Mesa) e no ARM64 (`teste_video_thread` e os `*-t0`, D-407).
- **Estado salvo do DS** corrigido: levava um quadro errado logo depois de carregar. Os antigos abrem.
- **SH-2 escravo** do Saturn continua na thread do mestre: 1,1 ms de ganho no máximo (D-402).
- O job do Actions virou dois ("PC e Windows" e "ARM64 (qemu)"). **Falta:** medir num Switch (P-25; `teste-final.md`, "Novo na v0.4.2").
- **Bateria inteira verde no main** ([run 52976532705](https://github.com/Rholow/rhos/actions/runs/52976532705), no `e0f86d7`): PC, Windows, ARM64 e Switch. O job do ASan, que só aponta,
  parou por tempo (o `app` nos 1800 s e quatro testes do RSP do N64 na hora de parar), sem nenhum erro de memória; o `08e6ebf` já subiu o limite do `app`.

## Versão publicada

- **RH-Emu 0.4.4** (`CMakeLists.txt`), dentro do **RH Pack v0.4.4**, publicado no Prompt F4 em 02/01/2027:
  [release v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4), tag `v0.4.4` no commit `18a5541`. Resumo na seção do topo (D-667).
- Antes: **RH-Emu 0.4.3**, dentro do **RH Pack v0.4.3** (apagado no Prompt F4), publicado no Prompt F3 em 01/01/2027, com a tag `v0.4.3` no
  commit `ed173a7` (D-617).
- Antes: **RH-Emu 0.4.2**, dentro do **RH Pack v0.4.2** (apagado no Prompt F3), publicado no Prompt F2 em 01/01/2027, com a tag `v0.4.2` no
  commit `cb832db` (D-553).
- Antes: **RH-Emu 0.4.1**, dentro do **RH Pack v0.4.1** (apagado no Prompt F2), publicado no Prompt F1 em 30/12/2026, com a tag `v0.4.1` no
  commit `b82cc3b`. Só levou correções: o Prompt S (o som) e o PS2 Correção (a imagem).
- Antes: **RH-Emu 0.4.0**, dentro do **RH Pack v0.4** (apagado no Prompt F1), publicado no Prompt 7 em 26/12/2026:
  [release v0.4](https://github.com/Rholow/rhos/releases/tag/v0.4), tag `v0.4` no commit `3139ba5`
  ([build 51955216329](https://github.com/Rholow/rhos/actions/runs/51955216329), que também rodou a bateria do RH-Emu, verde). O
  `rhemu.nro` (13,4 MB, com LTO) vai nos dois zips (`switch/rhemu/rhemu.nro` e a cópia igual `switch/MeusApps/RH-Emu.nro`) e solto
  na release para o RH Updater; o `rhemu.ini` do pack é o `config/rhemu.ini`, e a `LICENSE` (GPL 3.0) vai como
  `rhpack/licencas/RH-Emu-GPL-3.0.txt` (D-330 a D-332; conferência no D4-44 do pack). A v0.3 foi apagada.
- **O que entrou:** o Prompt 1 (fechar pelo HOME, clock, foco e sono, gravação segura, `medidas.txt`, Teste de velocidade), o
  Prompt 2 (laços de espera e gerador ARM64) e a Correção (sem travas, PS2, PSP, PS1 sem BIOS, formatos, discos, voltar no tempo em
  todos, chips do SNES, mappers do NES...). As seções de cada um estão abaixo. **Medição v0.3 → v0.4** em `desempenho.md`: Dreamcast
  16,1 → 3,5 ms, N64 54,7 → 29,5, PS2 pelo processador 129,6 → 30,6, DS 13,2 → 11,9, Saturn 52,1 → 49,8; 2D e PSP iguais.
- **Depois da v0.4:** os Prompts 5, 6, O, 4 e V (layout novo e capas) entraram na 0.4.2; o 3, o 3DS e o DSi ficam para a v0.5.
- Não há mais forwarder no pack (D3-64 do pack): o RH-Emu abre pelo app fixo ou segurando R.

## O que a v0.3 trouxe (tudo conferido só na nuvem: PC e ARM64 pelo qemu; Windows e Switch compilam)

- **Barra lateral** no lugar do menu de pausa, som sem estalo, **velocidade** 1×, 2×, 3× e Máximo, ajustes por jogo, console ou todos,
  "continuar de onde parei" (D-108 a D-110).
- **Voltar no tempo** até 60 s (nos consoles 2D e no PS1), **vídeo em deko3d**, filtros nítido, suave e **FSR 1** (D-111 a D-113).
- **Pré-converter** nos 15 consoles que rodam (D-114).
- **Google Drive**: saves, estados e ajustes (D-115), com o `nuvem.ini` que o dono já tem (pasta RhOS do Drive dele).
- **PS2**: vídeos pela IPU (D-118), estado salvo (D-119), overclock pelo **Horizon OC** com o sys-clk de reserva, `overclock=0` por
  padrão (D-117).
- **PSP**: som MP3, ATRAC3 e ATRAC3+ e vídeos PMF (D-121); a licença LGPL 2.1 do FFmpeg vai nos dois zips
  (`rhpack/licencas/FFmpeg-LGPL-2.1.txt`, D3-20).
- **Nintendo 64**, **Nintendo DS**, **Dreamcast** e **Saturn** completos (D-123 a D-138); Dreamcast e Saturn com BIOS livre nossa ou a
  do dono.
- **`.chd` e `.cso`** no PS1, PS2 e PSP (D-120).
- **RetroAchievements** em modo normal; hardcore e placares desligados até o site aprovar o emulador (D-116).
- **Conquistas sem internet**: a fila em `conquistas/fila.json` sobe quando a internet volta, com a hora certa (D-170 a D-174); o
  Relatório do RH Launcher 0.3.1 mostra só a quantidade e se há login (D3-19).

## Prompt 9B: velocidade e som (25/12/2026; números em `desempenho.md`)

Estimativa no Switch a 1785 MHz, pior programa de teste de cada console, antes → depois: **SNES 36,5 → 8,4 ms**
(PPU por linha e numa segunda thread, D-177 e D-188), **Game Boy 25,6 → 5,5** e **Game Boy Color 58,2 → 12,4** (o
mapa só muda com o banco, D-176), **GBA 3,6 → 2,4** (D-179). NES, MD, SMS, PS1 e PS2 já estavam abaixo de 5 ms; DS 13,2
e Dreamcast 16,1 no limite; N64 (cubo) 54,7, Saturn 52,1 e PSP celshading 19,7 longe dos 60 (caminhos para o dono
escolher na D-189).

- **CPU a 1785 MHz** nos jogos 2D sem FSR (Horizon OC ou sys-clk; sem eles, o impulso do sistema); o log diz o pedido e o
  real (D-178). `overclock=1` agora é o padrão.
- **Som** sem estalo: tira só o excesso com emenda, silêncio suave quando atrasa, ajuste de ±0,5% mantido (D-180).
- **Voltar no tempo**: a foto acima de 1 ms três vezes passa a ser a cada 60 quadros (D-181); a do SNES caiu de 1,37 para 0,03 ms.
- **Log** gravado a cada 5 s, ao sair e ao travar (D-182). **LTO** no Release do Switch e nos testes do ARM64 (D-183).
- **Pré-converter** visível na barra lateral e no rodapé, também no portátil (`so_dock_ou_carregando=0`, D-184).
- O log diz se abriu **como aplicativo ou como applet**, com os quadros lentos e as faltas de som do jogo (D-185);
  o **Mostrar FPS** traz o FPS, os ms do núcleo e o clock da CPU (D-186).
- **PSP**: o `cube.pbp` saía de tela preta; agora o cubo gira (D-187, teste `headless-psp-cubo`).

## Prompt U1: botões e filtros (25/12/2026; ainda não está na release: quem republica a v0.3 é o Prompt U3)

- **Controles** na barra lateral (D-195 a D-199): cada botão do console com o nome dele (A, B, Start, ×, ○...) e a tecla do
  Switch ligada; A e o próximo botão troca, Y deixa sem; o analógico vale como direcional. **Atalhos** do RH-Emu com até 2
  botões: abrir o menu, salvar e carregar estado, avanço rápido (3×) e voltar no tempo. Chaves `botao.*` e `atalho.*` nas
  camadas de sempre ("Vale para"), "Voltar ao padrão" por nível. O menu nunca fica sem atalho e **segurar − e + por 3 s abre
  sempre**; uma tecla com duas funções pede confirmação. Código em `src/app/controles.*`.
- **Filtros** (D-200 a D-204): Sem filtro, Nítido, Suave, FSR 1, Linhas de TV, TV de tubo, TV de tubo leve e Tela de portátil
  (GB, GBC, GBA e DS), com intensidade em 3 níveis, num passo só do `jogo.frag` (`src/video/tv.glsl`, escrito aqui). O OpenGL
  de reserva tem os mesmos, menos o FSR 1 (que lá vira Nítido, com aviso). Prévia na barra e "Filtro: voltar ao padrão".
  Estimativa no Tegra X1 (`tools/medir-filtros.sh`, `desempenho.md`): os novos de 0,4 a 1,6 ms no portátil; o FSR 1 passou
  de 6,6 para 3,4 ms (o EASU desenha no máximo 409.600 pontos no portátil e um passo suave estica).
- O RhOS antigo só tinha FSR 1, pixel nítido e suave (D-200).
- Conferido na nuvem: bateria completa do PC (100 de 100) e o RH-Emu do `main` verde no `ee86bb4`
  ([run 51822408804](https://github.com/Rholow/rhos/actions/runs/51822408804): PC, ARM64, Windows e Switch).

## v0.4, Prompt 1: sem perder nada ao fechar, e medidas no console (25/12/2026; na release v0.4)

- **Fechar pelo HOME salva** (D-230): `appletLockExit` na abertura; o pedido de saída fecha o jogo pelo caminho normal (save,
  "onde parou", conquistas, clock devolvido, log) e só então `appletUnlockExit`.
- **Clock sempre devolvido** (D-231): marca em `cache/clock-forcado.txt`, desfeita na abertura seguinte; o tratador de
  exceção tenta devolver por uma thread de socorro, sem travar.
- **Foco e sono** (D-232): sem o foco o jogo para como na pausa (som descendo, save, clock devolvido); na volta, som do
  silêncio, ritmo do zero e clock de novo.
- **Gravação no Switch** (D-233): `fsync` também no Switch e, na leitura, o `.tmp` inteiro quando o final sumiu.
- **Applet com limite por console** (D-234): pico de memória medido por núcleo; no Álbum, um console que não cabe não abre e
  explica o "segure R"; os 2D abrem sempre.
- **Raiz do RSP** sem o laço de 1 em 1 (D-235); **testes sem `tests/externos` pulam com 77** (D-239).
- **`medidas.txt`** com uma linha por partida (D-236), **Teste de velocidade** no menu da lista com o `teste-velocidade.txt`
  (D-237; estimativas novas: PS1 8,8 ms, PS2 `ps2.iso` 129,6 ms, GBA 0,5 ms) e a **espera da placa** no "Mostrar FPS" (D-238).
  O RH Transfer pega os dois arquivos (D4-1).
- **Job "PC com ASan e UBSan"** no `rhemu.yml` (D-240, `tools/compilar.sh asan`), sem segurar o build do pack; achados em
  D-241 e seguintes.

## v0.4, Prompt 2: tradutor sem gastar tempo em laço de espera (25/12/2026; na release v0.4)

- **Laços de espera pulados** (D-245 a D-248 e D-258; `src/core/jit/espera.*`) no GBA, DS (duas CPUs), N64, Dreamcast, Saturn
  (dois SH-2), PS1 e PSP: o bloco, ou o laço de 2 ou 3 blocos, que só espera anda um número inteiro de voltas até o próximo
  evento. Registradores, ciclos, imagem e som ficam iguais aos de antes (nenhum hash mudou). Cada núcleo diz em
  `Mapa::fixas` quais leituras de chip não têm efeito; de fábrica, nenhuma. `laco_espera=0` desliga; o modo de comparação
  roda todas as voltas. O PS2 segue com o `ocioso_` dele.
- **Status:** "Laços de espera: N achados; X ciclos pulados por segundo", por processador.
- **Gerador ARM64** (D-249 a D-257): nos nossos programas, −27% de instruções no ARM9 do DS, −5% no SH-4 e −5,5% no SH-2, fora
  a saída com destino conhecido (−9% no ARM9). `conta_arm64=1` conta as instruções por operação da IR (só no PC).
- **Estimativa no Switch a 1785 MHz, antes → depois** (`desempenho.md`): Dreamcast 16,1 → 3,5 ms, N64 (cubo) 54,7 → 29,4, DS
  13,2 → 11,9, Saturn 52,1 → 50,9; GBA, PS1 e PSP iguais (os programas de teste livres deles quase não esperam em laço).
- **Testes novos:** `espera-cpu` e `espera-{gba,nds,n64,dc,saturn,ps1,psp}`, e 12.000 blocos sorteados no `jit`, no PC e no ARM64.

## Prompt Correção: sem travas, PS2, PSP e correções gerais (26/12/2026; na release v0.4)

**Regra nova:** nenhum núcleo recusa abrir um jogo por escolha nossa; onde falta algo, abre, avisa (`avisar_dono`) e grava o motivo no
log (`anotar`). A lista de cada trava e o que foi feito dela está na **D-370**.

- **Licença:** o RH-Emu segue a **GPL 3.0** (`LICENSE`, nos dois zips); código de emuladores GPL pode entrar (D-374).
- **PS2 que fechava na placa** (Budokai 3): a libdeko3d de release termina o processo em qualquer erro da placa; agora o erro é visto antes
  e o desenho segue pelo processador, com os limites conferidos antes de cada lote (D-371). Se o app fechar mesmo assim, uma marca no
  cartão faz o jogo abrir pelo processador (D-372). Pelo processador, os 9,7 FPS foram explicados e corrigidos; a causa da tela sem
  imagem **não foi achada** sem o jogo, e o log passou a dizer os registradores dela (D-373).
- **PSP:** `EBOOT.BIN`, módulos e saves criptografados (D-375, D-376); AAC, `sceMp4` e `sceVideocodec` (D-390).
- **Abrem agora:** PS1 sem BIOS, pela OpenBIOS (D-380); `.pbp`, `.cdi`, CSO 2, ZSO, `.cue` com WAVE, `.zip` e `.7z` (D-381); 166 mappers
  do NES (D-386) e ROM cortada (D-394); os chips do SNES: SuperFX, SA-1, DSP, S-DD1, SPC7110... (D-393); Windows CE no Dreamcast, com a
  MMU e o disco pelos registradores (D-383, D-384); exceções de TLB e de endereço no N64 (D-385); cartuchos de ROM do Saturn (D-388).
  O DS com o começo cifrado abre, mas só decifra com a `bios7.bin` do dono (D-382).
- **App:** applet sem limite, com aviso, e memória que acaba sem fechar; cache sem limite (D-377); voltar no tempo em todos (D-378);
  `rhemu.ini` numa fonte só, com as chaves novas acrescentadas (D-379); troca de disco e `.m3u` (D-387).
- **Correções:** P-22, um defeito do GCC com o UBSan (D-389); soma da VU e espera entre blocos no PS2 (D-391); espera das memórias lentas
  no Saturn (D-392).
- **Bateria (26/12):** PC 123 testes e ARM64 pelo qemu 100, todos verdes (o `http` é pulado no ARM64 e no Actions, que não têm a libcurl); Windows e Switch compilam sem
  avisos. O job do ASan e UBSan cabe inteiro e está verde: a falha dele em `8041643` e `9df0416` era só o tempo do job (D-395). O
  resultado de cada run no `main` está no `rhemu.yml`.
- **Nada disso rodou com um jogo comercial nem no Switch:** os passos estão em `teste-final.md`, "Sem travas: o que agora abre".

## Prompt PS2 Correção: jogos de PS2 com imagem (30/12/2026; na release v0.4.1, RH-Emu 0.4.1)

O dono testou a v0.4 em 26/12: o jogo de PS2 abre, não fecha e fica com a tela toda preta. O log não chegou.
- **A causa mais provável** (achada na revisão, **não provada com o jogo**): a partida do jogo. Havia vários pontos da conversa com o IOP em
  que um jogo comercial gira para sempre antes de ligar a tela, igual pela placa e pelo processador. **Corrigidos** (D-435): procura de
  arquivo com o pedido de 0x128 bytes, versão do IOP tirada da imagem `IOPRP*.IMG`, FILEIO 2.1 e 2.2 em diante, reinício do IOP, aviso de
  desligar, multitap, módulos pelo nome interno, respostas adiadas do CDVD. O **chip dos controles** (`src/core/ps2/sio2.cpp`, D-436) agora
  existe, e os módulos `sio2d` e `dbcman` rodam de verdade. Kernel e GS: SMODE2 pelo `SetGsCrt`, fim de linha, `SifDmaStat` e outros (D-437).
- O caminho do quadro (registradores da tela, formatos, os dois circuitos, `src/video`, deko3d) foi conferido contra o PCSX2: fora os dois
  pontos da D-437 (SMODE2 e fim de linha), nada diferente que apagasse a imagem.
- **Rede de segurança** (`src/core/rede_imagem.hpp`, D-438): 5 s de preto pela placa → processador; se só ele dá imagem, fica gravado no ajuste do
  jogo; preto nos dois → aparece o desenho mais novo do jogo, com aviso.
- **Log** (D-439): uma linha por segundo nos primeiros 30 s com o que o jogo mandou para a tela; com ela preta, onde ele está parado.
- Teste: `ps2-disco` com `tests/dados/ps2-carga.c` e `ps2-sio2.c`, que falham no código da v0.4 e passam agora. Um estado salvo de PS2 da
  v0.4 não carrega mais.
- **Conferido:** bateria inteira na nuvem (PC 122 de 122; ARM64 sem falhas, com o `http` pulado; Windows compila) e o `rhemu.yml` verde
  no `ca513e0` (run 52792328099). Os hashes de imagem do PS2 são os mesmos da v0.4 (D-440). Nada rodou num Switch nem com jogo comercial.

## O que existe e onde fica

| O quê | Onde |
|---|---|
| Interface dos núcleos (`rhemu::Core`) | `rhemu/include/rhemu/` |
| Núcleos e chips por console | `rhemu/src/core/` (`nucleo_*.cpp`, pastas `nes`, `gb`, `gba`, `sega`, `ps1`, `ps2`, `psp`, `g3d`...) |
| Tradutor universal (IR, otimizador, geradores ARM64 e x86-64, cache em disco) | `rhemu/src/core/jit`, tradutores de entrada em `src/core/{cpu6502,w65816,m68k,z80,sm83,arm,mips,sh}` |
| Lista de consoles (fonte única) | `rhemu/src/core/sistemas.cpp` → `rhemu/consoles.json` (gerado; o pack lê só ele, C10-1) |
| App do Switch (menu, vídeo, som, controle) | `rhemu/src/switch`, `rhemu/src/app` |
| Nuvem, conquistas e internet | `rhemu/src/nuvem`, `rhemu/src/conquistas`, `rhemu/src/rede`; servidores de mentira em `tests/google_falso.hpp` e `tests/site_falso.hpp`; a fila sem internet em `src/conquistas/fila.*` e a ponte para o rcheevos em `src/conquistas/gancho_rc.c` |
| Filtros de vídeo (sombreadores do `uam`) | `rhemu/src/video`, `rhemu/src/switch/video_deko.cpp` |
| Front-end de teste | `rhemu/src/headless` |
| Tradutor antigo da Fase 1 (sai na P2, D-56) | `rhemu/src/tradutor`, `rhemu/src/cpu` |
| Terceiros (licença conferida, origem em `docs/origem.md`) | `rhemu/third_party` (ares, bsnes-chips, chips, cult-of-gba, edge264, faad2, ffmpeg-atrac, font8x8, fsr, lakesnes, libchdr, libretro, minimp3, musashi, openbios, ppsspp-crypto, qrcodegen, rcheevos, sameboy, skyemu, xxhash, ymfm) |
| Testes | `rhemu/tests` (um `teste_*.cpp` por parte; programas livres baixados por `tests/baixar-externos.sh`) |
| Compilar e testar | `rhemu/tools/testar-ci.sh`, `rhemu/tools/compilar.sh`, `tools/testar-rhemu.sh` (raiz) |
| Workflow | `.github/workflows/rhemu.yml`: PC, ARM64 (qemu), Windows (MinGW) e Switch (`rhemu.nro`, guardado no cache para o build do pack). Verde no `main`, chama o build do pack, que sai **uma vez** por commit, depois do RH-Emu do código mais novo (D3-6 do `rhpack/docs/decisoes-v0.3.md`) |
| Teste no console | roteiro único `rhpack/docs/teste-final.md`, parte 7 (detalhe e linhas do log em `rhemu/docs/teste-final.md`) |

## Consoles (do `rhemu/consoles.json`)

Todos abrem também o jogo dentro de um `.zip` ou `.7z`.

| Pronto | Console | Pasta | Formatos |
|---|---|---|---|
| sim | NES | `nes` | `.nes` |
| sim | Super Nintendo | `snes` | `.sfc`, `.smc` |
| sim | Game Boy | `gb` | `.gb` |
| sim | Game Boy Color | `gbc` | `.gbc`, `.cgb` |
| sim | Game Boy Advance | `gba` | `.gba` |
| sim | Master System | `sms` | `.sms` |
| sim | Game Gear | `gg` | `.gg` |
| sim | Mega Drive | `md` | `.md`, `.gen`, `.smd` |
| sim | PlayStation | `ps1` | `.cue`, `.chd`, `.pbp`, `.cso`, `.zso`, `.cdi`, `.iso`, `.img`, `.m3u` |
| sim | PlayStation 2 | `ps2` | `.iso`, `.chd`, `.cso`, `.zso`, `.m3u` |
| sim | PSP | `psp` | `.iso`, `.cso`, `.zso`, `.chd`, `.pbp` |
| sim | Nintendo 64 | `n64` | `.z64`, `.n64`, `.v64` |
| sim | Nintendo DS | `nds` | `.nds` |
| sim | Dreamcast | `dc` | `.gdi`, `.chd`, `.cdi`, `.cue`, `.iso`, `.m3u` |
| sim | Saturn | `saturn` | `.cue`, `.chd`, `.iso`, `.m3u` |
| em breve (v0.5) | Nintendo 3DS | — | — |

## Pendências abertas (`pendencias.md`)

- **P-1** — Código Rust do rhos-emu inacessível; recursos reescritos pelas descrições (só conferir se aparecer).
- **P-5** — FPS "antes" do PS2 no RhOS antigo (depende do dono).
- **P-6** — Conferências do diagnóstico que dependem do código antigo.
- **P-7** — Windows com Visual Studio: sem executor Windows no Actions (D-58).
- **P-8** — God of War com o medidor no PC (sem dono, D-58).
- **P-9** — `rhemu.nro` a 60 FPS no Switch de verdade: no teste final.
- **P-10** — Retirar o tradutor antigo da Fase 1: decidido (D-56), na P2.
- **P-11**, **P-13**, **P-15** — S2, cache (S3) e Pré-converter/Otimizar (S3b) no Switch: no teste final.
- **P-16** — fechada (D-381): `.pbp`, `.cdi`, CSO 2, ZSO, WAVE, `.zip` e `.7z` abrem.
- **P-17** — fechada (D-375): o `EBOOT.BIN` criptografado do PSP abre.
- **P-18** — PSP: eco do SAS, fontes, rede; velocidade no Switch não medida.
- **P-19** — Chips de vídeo e som: N64, DS, Dreamcast e Saturn feitos (falta medir no Switch); 3DS e DSi na v0.5.
- **P-20** — PS2: nenhum jogo comercial testado, só o Budokai 3 medido (v0.4, 17,6 FPS), 6 diferenças do ps2autotests; a tela
  preta do Budokai 3 (causa provável corrigida nas D-435 a D-437; falta o log da v0.4.1).
- **P-21** — Nuvem e conquistas nunca usadas com conta de verdade: no teste final (`rhpack/docs/teste-final.md`, 7.0g, 7g e 7h). Os dois
  passos do dono no navegador (gravar os secrets `RHEMU_GOOGLE_ID` e `RHEMU_GOOGLE_SEGREDO` e publicar o app do Google) **foram feitos em
  01/01/2027** (D-551): a v0.4.2 leva o cliente embutido.
- **P-22** — fechada (D-389): era o GCC 13 com o UBSan.
- **P-24** — som sem ruído: falta ouvir num Switch.
- **P-23** — SNES: DSP-3, ST-0011 e ST-0018 (três jogos); SuperFX e SA-1 traduzidos (Prompt 6), velocidade no Switch não medida.
- **Otimizações no Switch** — nenhum jogo comercial testado: falta a parte 7.0j e saber que jogos o Rápido quebra (Prompt O). O pulo não age no
  programa que pinta direto na tela visível (D-476), e a resolução interna só existe no Dreamcast (D-482).
- **v0.5** — Nintendo 3DS e jogos só de DSi; Transfer Pak no N64 (multitap, não: o dono não quer); Prompt 3; Wi-Fi e microfone no DS.
  (RH Steam: pasta `rhsteam`.)
- Fechadas em 23/12/2026: P-2, P-3, P-4 e P-14.

## Regras que valem sempre

- Nada roda no PC do dono e nada é testado no Switch entre fases: um teste só, depois da release (`teste-final.md`);
  cada fase acrescenta a sua seção nele.
- Nunca jogos, BIOS, firmware, `prod.keys` ou outra chave no repositório, nos logs, no cache ou no zip; só programas
  de teste livres (`tests/baixar-externos.sh`). Nada de loja de jogos comerciais.
- Terceiros só da página original no GitHub, com licença conferida e origem em `docs/origem.md`.
- Decisões sem perguntar vão para `decisoes.md` (D-175 em diante; do pack, `rhpack/docs/decisoes-v0.4.md`); o que
  falta, para `pendencias.md`. Ao fim de cada item: `git pull --rebase`, commit e push no `main`.
- O cache de tradução é pessoal e nunca vai para a nuvem nem para o pacote.

## Próximo passo

O **RH-Emu 0.4.4 está publicado** no RH Pack v0.4.4, com a tag no `18a5541` e o cliente do Google embutido. O dono faz o **roteiro da v0.4.4**,
no topo do `teste-final.md`: o login das conquistas (sair da conta, o teclado, a senha errada, o celular e o RH Launcher → Ajustes), o Budokai 3
pela placa por 30 segundos e o God of War: Ghost of Sparta, pela placa e pelo processador. Ele manda pelo RH Transfer o `sdmc:/switch/rhemu/log.txt`
de cada passo (`conquistas`, `ps2-placa`, `psp-placa` e `psp-processador`), o `sdmc:/switch/rhemu/ps2-preso.txt` se existir (chega como
`rhemu-comparacao-ps2-preso.txt`) e os relatórios do `crash_reports`. Os primeiros para olhar:
- o log do Budokai 3 (`PS2: o jogo trocou a chamada do sistema 83 por ...`, as linhas `PS2 N s` e, se parou, o `ps2-preso.txt`, que diz o
  próximo conserto);
- o log do God of War;
- o log das conquistas (`o site recusou o login`, `celular: ...` e `Conquistas (--conquistas): ...`, sem o usuário).

Depois vem a **v0.5**: Nintendo 3DS, jogos só de DSi e o resto de `pendencias.md`.
