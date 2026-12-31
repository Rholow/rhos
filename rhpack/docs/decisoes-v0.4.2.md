# RH Pack v0.4.2 — decisões

Continuação de `decisoes-v0.4.1.md`. Numeração D42-1, D42-2...; cada prompt da v0.4.2 acrescenta a sua parte, na sua seção. O
que é só do RH-Emu fica em `rhemu/docs/decisoes.md`. A versão do pack continua 0.4.1 até a publicação; nada foi publicado.

## Prompt V: visual novo do RH-Emu, letra lisa e capas dos jogos (31/12/2026)

- **D42-1 — A pasta `switch/rhemu/capas/` vai nos dois zips só com um `LEIA-ME.txt`.** O texto
  (`rhpack/sd-overlay/switch/rhemu/capas/LEIA-ME.txt`) diz como pôr a sua imagem (PNG ou JPG com o nome do arquivo do
  jogo, na pasta do console), que a sua vale mais que a baixada, onde escolher outra (Y no jogo) e como desligar
  (`capas=0`). Nenhuma capa de jogo entra em zip nenhum: a lista "nunca no zip" do `build.py` ganhou a categoria
  "capas de jogos" (`switch/rhemu/capas/*/*` e qualquer `.png`/`.jpg` numa pasta `capas/`), e o `meus-arquivos` recusa
  qualquer arquivo em `switch/rhemu/capas/` que não seja o LEIA-ME. O `conferir.py` ganhou o item "Capas do RH-Emu e a
  licença da fonte (dois zips)": `capas/` só com o LEIA-ME e nenhuma imagem de capa. Testes em
  `tools/testes/conferir_teste.py` (quatro caminhos de capa recusados, o LEIA-ME aceito, o mesmo no meus-arquivos).
- **D42-2 — A licença da letra (Inter 4.1, SIL OFL 1.1) nos dois zips e no CREDITOS.txt.** Como a do FFmpeg, o texto
  tem uma fonte só, `rhemu/third_party/inter/OFL.txt`, e sai como `rhpack/licencas/Inter-OFL-1.1.txt` com um cabeçalho
  (o que é, de onde veio). O CREDITOS.txt cita a Inter (rsms/inter) e o stb (nothings/stb, domínio público ou MIT); o
  `RH-Emu-avisos.txt` ganhou a Inter e pôs o stb na linha dos que não pedem aviso. O `OFL-1.1-InterUI.txt` que já
  existia é o da Inter UI 2.5 dos acentos do RH Boot e continua. O `conferir.py` confere a licença nos dois zips, no
  CREDITOS.txt e nos avisos.
- **D42-3 — O RH Updater e o RH Transfer não apagam `capas/`.** No RH Updater, `switch/rhemu/capas/*` entrou nos
  arquivos do dono (`regras_do_dono`, como o `nuvem.ini` e as contas): nenhum componente apaga, troca nem cria nada
  lá (o teste `updater-pc.py`, passo 13, confere que a capa do dono fica igual e que uma capa de fora não entra; 130
  ok). O RH Transfer nunca mexeu fora das pastas de destino, e agora o `gravar_apagar` recusa qualquer caminho em
  `switch/rhemu/capas/` (no console e no teste do PC).
- D42-4 a D42-9 ficaram sem uso.

## Prompt N: nuvem do RH-Emu só com o QR Code, sem nuvem.ini (31/12/2026)

- **D42-55 — Os dois secrets do cliente do Google só nos passos que compilam o `rhemu.nro`.** `RHEMU_GOOGLE_ID` e
  `RHEMU_GOOGLE_SEGREDO` vão como variáveis de ambiente no passo "RH-Emu" do job Apps (`build.yml`) e no "Compilar" do job
  Switch (`rhemu.yml`), e nos passos que calculam a chave do cache (`tools/chaves-cache.sh`: o "O que fazer" do `build.yml`,
  o "O que já está compilado" do `rhemu.yml` e o "Caches" do `limpeza.yml`). Nenhum outro job os recebe (testes, montagem,
  conferência, publicação). O GitHub mascara os dois em todo log, e o `conferir.py --logs-run` continua procurando
  credenciais do Google nos logs. A chave `rhpack-rhemu-*` ganhou `-g<resumo>` (`-g0` sem os secrets), para que pôr ou trocar
  os secrets compile de novo (D-580). O comentário do topo do `build.yml` deixou de dizer "nenhum segredo é usado".
- **D42-56 — A regra "cliente do Google nunca no zip" continua igual.** O `rhemu.nro` leva o cliente embaralhado (D-580), que
  não bate com a `GOOGLE_CREDENCIAL` do `build.py` (conferido com um cliente de formato real). Nenhuma exceção foi aberta: se
  um dia o embaralhamento falhar, a conferência para o build, que é o certo. O `nuvem.ini` continua fora de qualquer zip e
  do `meus-arquivos`.
- **D42-57 — O `nuvem.ini` virou opcional nos textos.** LEIA-ME, parte 12 ("é só escanear o QR Code", a página Arquivos na
  nuvem, a regra do Google sobre os arquivos de fora, "Sair da conta") e parte 9, tela 4 do RH Setup (opcional, para usar
  outro cliente). O RH Setup e o RH Transfer continuam gravando o `nuvem.ini` (destino "Nuvem do RH-Emu") sem mudança de
  código: o arquivo, quando existe, vale primeiro (D-581). `teste-final.md`: parte **7.0g** (novo na v0.4.2: entrar pelo
  QR, enviar um save, apagar do cartão, baixar de volta, sair da conta), a linha dela na parte 10 e a nota na 7g.
- **D42-58 — Os secrets ficaram para o dono.** Esta sessão não grava secrets (o proxy recusa os caminhos de secrets do
  Actions), então o `nuvem.ini` do Drive não foi lido. Os passos estão na P-21 de `rhemu/docs/pendencias.md`, com o outro
  passo único do dono: publicar o app do Google ("Em produção"). Até lá, o pack sai como hoje (a nuvem pede o `nuvem.ini`).
- D42-59 a D42-64 ficaram sem uso.
