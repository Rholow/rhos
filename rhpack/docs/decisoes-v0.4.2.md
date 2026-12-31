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
