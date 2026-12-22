# Como medir o FPS do PS2 no RhOS como ele está (antes do RH-Emu)

> **Opcional, só consulta.** Nada roda no PC do dono: aqui o computador (ou o celular com leitor) serve só para
> abrir um arquivo de texto do cartão. Nenhuma fase do RH-Emu espera por estes números.

Objetivo: ter o número de **hoje** do God of War e de mais dois jogos de PS2 no RhOS, **sem mudar nada
no RhOS**. Esses números são a régua para comparar com o RH-Emu depois.

Tudo aqui usa o que o RhOS já grava sozinho (o registro de cada partida e a coleta no cartão), mais o
que você vê na tela. Nenhuma opção do emulador, do ARMSX2 ou do sistema precisa ser mudada.

## Antes de começar

1. Use o RhOS que já está no cartão, sem atualizar e sem reinstalar. Anote a versão. O nome do pacote
   aparece no registro de cada partida, na linha `versao=` (a última testada foi
   `3.0-v27alfa-20261211-4f4f032`).
2. Escolha os três jogos:
   - **God of War II (USA)**: é a referência que você já usava. Se for o God of War I, anote qual.
   - **Mais dois jogos de PS2 seus**, de preferência diferentes do GoW II:
     - um 3D pesado (por exemplo, o Crash of the Titans que já esteve no cartão);
     - um mais leve (um jogo de luta, corrida ou 2D).

     O nome de cada arquivo tem que ser o mesmo nas três rodadas.
3. Para as três partidas serem comparáveis, jogue sempre:
   - no **modo portátil**;
   - com a bateria **acima de 50%** e **fora da tomada** (ou sempre na tomada; anote qual);
   - com o **perfil de energia que já estiver escolhido**. Não troque; só anote qual é (aparece na barra,
     seção Desempenho);
   - sem nenhum outro jogo aberto.
4. Não mexa em: Vídeo e tela, resolução, ampliação/FSR, limite de FPS, trapaças, velocidade e nuvem. Se a
   nuvem estiver conectada, deixe como está. Ela só roda antes e depois do jogo.

## Para cada jogo (faça 2 vezes cada)

1. Abra o jogo pela aba Emuladores e espere chegar à parte jogável. Pule vídeos e menus.
2. **Primeiro minuto:** só jogue, sem anotar. É quando o ARMSX2 compila os sombreadores e o jogo trava
   mais. Isso aparece separado no registro (`travadas_sombreador`).
3. **Escolha um trecho fixo** e use sempre o mesmo:
   - no GoW II, o começo da primeira fase depois do vídeo de abertura;
   - nos outros, a primeira área jogável.
4. **Jogue 3 minutos** nesse trecho.
5. **Opcional, para ver o número na hora:** abra a barra (HOME), seção Desempenho, e ligue o **Contador de
   FPS**. Volte ao jogo com B.
   - Anote o FPS mostrado aos 1, 2 e 3 minutos e o menor número que aparecer.
   - O contador é só uma exibição e não muda o jogo. Se ele estava desligado antes, desligue de novo no fim.
6. **Saia do jogo pelo caminho normal:** HOME → **Sair do jogo**. Não feche segurando o HOME nem desligue o
   console com o jogo aberto. É na saída que o RhOS grava o registro da partida (no journal aparece
   `rhos-runtime: medida da partida em medidas/<número>-emu-..._ps2_<jogo>.txt`).
7. Espere uns 10 s no Início antes de abrir o próximo jogo.

## Pegar os números no PC

1. Depois do último jogo, fique **2 minutos no Início** e desligue o console pelo menu.
   - A coleta é gravada sozinha na pasta `rhos/logs` do cartão. No RESUMO de 03/12 ela aparece aos 1:11 e
     aos 3:18 do boot.
   - Não achei nos documentos do Drive o que dispara cada coleta. Se a última partida não aparecer no
     RESUMO, ligue o console de novo, espere 2 minutos no Início e desligue.
2. Ponha o cartão no PC e abra `rhos\logs` (da outra vez ficou em `D:\rhos\logs`). Abra a **coleta mais
   nova** e, dentro dela, o `RESUMO.txt`.
3. No `RESUMO.txt`, procure três seções:
   - **"== Partidas"**: uma linha por partida, por exemplo `God of War II · 4:43 jogado · perfil … · FSR … ·
     25.9 FPS (1% pior 14.2) · CPU 1782 MHz`;
   - **"== Medidas por partida"**: para cada partida, `quadros: FPS … · mediana … ms · 1% pior até … ·
     N travadas (… com sombreador novo …)` e `emulador: ARMSX2 … · núcleo por quadro … · xruns …`;
   - **"== FPS por partida"**: os logs de 5 min do MangoHud, quando existirem (`média … FPS · 1% pior …`).
4. Se quiser o arquivo de cada partida, ele fica nas medidas da coleta, com o nome
   `<número>-emu-_var_home_rhos_.local_share_rhos_emu_roms_ps2_<jogo>.txt`. As linhas que importam são:
   `fps_media`, `mediana_ms`, `p99_ms`, `travadas`, `travadas_sombreador`, `piores_travadas_ms`,
   `emu_nucleo_mediana_ms`, `emu_nucleo_acima_pct`, `emu_xruns`, `cpu_jogo_pct`, `versao` e `inicio`/`fim`.

## Tabela para preencher

Copie uma linha por partida (6 no total: 3 jogos × 2 vezes):

| Jogo | Vez | Versão do RhOS | Perfil | Bateria/tomada | FPS no contador (1/2/3 min) | Menor FPS visto | `fps_media` | 1% pior | `travadas` (das quais sombreador) | `emu_xruns` | CPU MHz |
|---|---|---|---|---|---|---|---|---|---|---|---|
| God of War II | 1 | | | | | | | | | | |
| God of War II | 2 | | | | | | | | | | |
| (jogo 2) | 1 | | | | | | | | | | |
| (jogo 2) | 2 | | | | | | | | | | |
| (jogo 3) | 1 | | | | | | | | | | |
| (jogo 3) | 2 | | | | | | | | | | |

Para cada jogo, guarde a **média das duas vezes** do `fps_media` e do "1% pior". Se as duas vezes
diferirem em mais de 3 FPS, faça uma terceira.

## O que já se sabe (para conferir se o número faz sentido)

Esses são os números que o RhOS já tinha gravado do God of War II, sempre com o ARMSX2 e o Vulkan:

| Data / versão | FPS médio | 1% pior | Travadas | Observação |
|---|---|---|---|---|
| 03/12, v25 | 25,9 | 14,2 FPS | 1.596 em 5 min | perfil automático, CPU 1,78 GHz |
| 03/12, v25 | 27,4 | 15,1 FPS | — | log do MangoHud |
| 12/12, alfa 27 | 21,8 | p99 > 250 ms | 576 em 2 min (168 por sombreador) | 304 xruns, núcleo em ~1 GHz |

Um número muito acima disso costuma ser um trecho de menu ou de vídeo. Um muito abaixo pode ser o
primeiro minuto (sombreadores) contado junto.

## Depois

Mande a tabela preenchida (ou a pasta da coleta). Os números entram em `docs/PLANO.md` como "antes", e o
RH-Emu é medido do mesmo jeito: os mesmos jogos e trechos, 3 minutos, e as mesmas chaves no registro.
