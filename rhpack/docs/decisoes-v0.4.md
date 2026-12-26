# RH Pack v0.4 — decisões

Continuação de `decisoes-v0.3.md`. Numeração D4-1, D4-2...; cada prompt da v0.4 acrescenta a sua parte, na sua seção. O
que é só do RH-Emu fica em `rhemu/docs/decisoes.md` (D-230 em diante). Até o Prompt 6 nada foi publicado; o Prompt 7
publica a v0.4 (RH-Emu 0.4.0), que é a Parte 1 (D4-40).

## Prompt 1: RH-Emu sem perder nada ao fechar, e medidas do teste no console (25/12/2026)

- **D4-1 — O "Pegar do console" do RH Transfer leva os dois arquivos novos do RH-Emu.** A lista fixa
  (`rhpack/apps/rhtransfer/source/pegar.c`) ganhou `switch/rhemu/medidas.txt` (uma linha por partida, D-236) e
  `switch/rhemu/teste-velocidade.txt` (o Teste de velocidade, D-237). Os dois só têm números do jogo e do console (data,
  console, nome do arquivo do jogo, modo, clock, FPS e tempos), nada de conta, token nem dado do Google ou das
  conquistas, então entram na lista como os logs; o download leva o prefixo de sempre (`rhemu-medidas.txt`,
  `rhemu-teste-velocidade.txt`). O bloqueio (`pegar_proibido`) não mudou. Teste: `testes/servidor-pc.sh` confere que os
  dois aparecem na lista e que o download de `medidas.txt` sai com o nome `rhemu-medidas.txt` (168 conferências, todas
  ok). A versão do RH Transfer não muda (0.2.0) até o Prompt 7.
- **D4-2 — LEIA-ME, parte 12 (RH-Emu).** Três itens novos: pelo Álbum os consoles 2D abrem e um console maior que não
  cabe na memória que sobrou não abre, com o motivo (D-234); fechar pelo HOME (ou desligar) no meio do jogo salva como
  sair pelo menu, e com o HOME aberto o jogo fica parado (D-230 a D-232); o Teste de velocidade no menu da lista, com
  onde ficam o `teste-velocidade.txt` e o `medidas.txt` e como mandar (D-236, D-237). O "Mostrar FPS" cita a espera da
  placa nos 3D (D-238). A parte 11 (RH Transfer) cita os dois arquivos no "Pegar do console".
- **D4-3 — `docs/teste-final.md`, parte 9b (novo na v0.4).** Fechar pelo HOME no meio de um jogo de PlayStation e conferir
  o save e o "continuar"; conferir no Status Monitor que a CPU voltou ao normal; o Teste de velocidade uma vez no portátil
  e uma na TV (as rodadas se acumulam no mesmo arquivo, a mais nova no fim, D-237); baixar os dois arquivos pelo RH
  Transfer e guardar para o Claude ler (também na parte 10). Os detalhes e as linhas do log ficam na seção nova do
  `rhemu/docs/teste-final.md`.

## Prompt Correção RH-Emu

- **D4-75 — O RH-Emu segue a GPL 3.0, e a licença vai nos dois zips.** O `build.py` grava
  `rhpack/licencas/RH-Emu-GPL-3.0.txt` a partir do `rhemu/LICENSE` (fonte única, como a D3-20 fez com o FFmpeg), com um
  cabeçalho: o que é, a licença, onde está o código e que quem recebe o pack sem acesso ao repositório pode pedir o
  código, porque a GPL dá esse direito. O `conferir.py` exige o arquivo nos dois zips, com o texto igual ao `LICENSE`, e o
  LEIA-ME (parte 17) e o `CREDITOS.txt` citam. O `RH-Emu-avisos.txt` ganhou os avisos que faltavam (libchdr, zstd, miniz,
  edge264, rcheevos, parallel-rdp, FSR) e perdeu o do SoftFloat, que saiu do app. O motivo está na D-374 do RH-Emu.
- **D4-76 — O `rhemu.ini` do pack vem do RH-Emu.** A fonte é `rhemu/config/rhemu.ini`; o `build.py` copia para
  `sd-overlay/switch/rhemu/rhemu.ini` a cada build, e essa cópia saiu do git. O `conferir.py` exige que o do zip seja igual à
  fonte, que o `rhemu.nro` leve o mesmo texto dentro e, como antes (D3-50, D3-51), `cpu=tradutor`,
  `so_dock_ou_carregando=0` e `overclock=1`; o `cache_mb=128` virou `cache=1` (D-377 do RH-Emu).
- **D4-77 — Formatos novos e o "(em breve)" da v0.5.** O LEIA-ME e o RH Transfer leem os formatos do `rhemu/consoles.json`:
  entraram `.zip`, `.7z`, `.m3u`, `.pbp`, `.zso` e `.cdi` (D-381 e D-387 do RH-Emu); uma linha só diz que todos abrem em `.zip` e
  `.7z`. O Nintendo 3DS passou para a v0.5, e o texto "Chegam na ..." nunca promete antes dela (`MINIMA_EM_BREVE` no
  `consoles.py`). A parte 12 do LEIA-ME diz o que agora abre, a troca de disco, o aviso do applet e a volta sozinha para o processador;
  o `teste-final.md` ganhou a parte 9c. O `RH-Emu-avisos.txt` ganhou o PPSSPP, o FAAD2, a OpenBIOS e o bsnes.
- **D4-78 — Conferência do LEIA-ME.** O `medidas.txt` e o `teste-velocidade.txt` (Prompt 1) entram na lista dos arquivos que o
  RH-Emu cria no cartão (`CRIADOS_DEPOIS` do `conferir.py`): o LEIA-ME cita os dois e a montagem do pack parava aí. Não tinha
  aparecido porque os runs verdes do `build.yml` desde então tinham pulado a montagem.
- D4-79 a D4-89 ficaram sem uso.

## Prompt 7: RH Pack v0.4 (Parte 1), textos e publicação (26/12/2026)

- **D4-40 — A v0.4 é a Parte 1.** Entram os Prompts 1, 2 e Correção RH-Emu, conferidos no `git log` do `main` pelas marcas
  "[fim do Prompt 1]" (`a9ae58e`), "[fim do Prompt 2]" (`a10964f`) e "[fim do Prompt Correção RH-Emu]" (`f2ca1e2`). Os Prompts O
  e 4 (otimizações; até 4 jogadores, vibração, trapaças e patches) e os Prompts 3, 5 e 6 passam para a **v0.5**: o dono pode
  rodá-los depois sem limite de uso, e a v0.4 não espera "[fim do Prompt O]" nem "[fim do Prompt 4]". Tudo o que dependia deles
  sai do roteiro do teste no console.
- **D4-41 — Versões.** Pack **0.4** (`rhpack/packages.json` e `rhpack/version.json`, lido pelo RH Boot, pelo Relatório do RH
  Launcher e pelo RH Updater; zips `RH-Pack-v0.4.zip` e `RH-Pack-v0.4-microSD.zip`; o LEIA-ME pega do `@VERSAO@`) e **RH-Emu
  0.4.0** (D-330). Dos outros apps, só o **RH Transfer** mudou de código desde a tag `v0.3` (`pegar.c`, `destinos.c` e
  `pagina.html`: os dois arquivos de medida, D4-1, e os formatos novos, D4-77): **0.2.0 → 0.2.1**. RH Launcher 0.3.2, RH Setup
  0.3.0, RH Boot (o `payload.bin` e o `nyx.bin` saem iguais aos da v0.3) e o `rh-uv-ok` não mudaram de código e ficam como estão.
  O código-fonte do RH Boot vai como `RH-Boot-src-v0.4.zip`, com o LEIA-ME-FONTE dizendo que ele não mudou na v0.4.

- **D4-42 — LEIA-ME: "Novo na v0.4" no topo.** Sete linhas curtas, sem termos técnicos, antes do índice: nenhum jogo recusado,
  PSP comercial (também `.cso`) e saves iguais aos do PSP, PlayStation sem BIOS, os formatos novos, voltar no tempo em todos e
  trocar disco, o PS2 que não fecha mais (Budokai 3), fechar pelo HOME e o Teste de velocidade. O detalhe continua na parte 12.
- **D4-43 — Um roteiro só do que é novo na v0.4, no começo do RH-Emu.** As partes 9b e 9c do `teste-final.md` viraram a **parte
  7.0**, feita logo ao abrir o RH-Emu, antes do teste principal da v0.3 (7a em diante), nesta ordem: Teste de velocidade
  (portátil e TV), Budokai 3 pela placa e pelo processador (com os dois logs baixados na hora, porque o `log.txt` recomeça a cada
  abertura), `.cso` de PSP, PS1 sem BIOS com o fechar pelo HOME no mesmo jogo, discos e o que antes era recusado, os consoles
  mais leves do Prompt 2, voltar no tempo, Álbum e o `rhemu.ini` antigo; no fim, guardar `rhemu-teste-velocidade.txt`,
  `rhemu-medidas.txt` e `rhemu-log.txt`. A parte 10 pede os mesmos. O `rhemu/docs/teste-final.md` juntou as três seções do
  Prompt 1, do Prompt 2 e da Correção numa ("Novo na v0.4"), com as linhas do log; o passo do Álbum do Prompt 1 ("Pouca memória",
  B volta) saiu, porque a D-377 trocou a recusa pelo aviso. Saiu também a seção 10 dele (forwarders), que não vale desde a D3-64.
  Nada do roteiro dependia dos Prompts O e 4 (eles não rodaram); o "Não é defeito" cita vibração, mais de 2 jogadores, trapaças e
  patches para a v0.5. O cabeçalho diz release v0.4, `RH-Boot-src-v0.4.zip`, `RH-Emu-GPL-3.0.txt`, RH Transfer 0.2.1 e RH-Emu 0.4.0.
