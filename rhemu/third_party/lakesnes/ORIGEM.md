# LakeSnes (núcleo de SNES, interpretador)

- Página original: https://github.com/dinkc64/LakeSnes (fork ativo de https://github.com/angelo-wf/LakeSnes,
  que está arquivado; o próprio autor original indica este fork no README).
- Commit copiado: `048a0d72568668f74e0cdf371dcd9e8efd614965` (11/04/2025).
- Licença: MIT (`LICENSE.txt`, copiado sem mudança).
- Copiado: só a pasta `snes/` (a emulação). O front-end SDL2 (`main.c`), o `zip/` e o `tracing.c` não vieram.
- Mudanças do RH-Emu nos arquivos: uma linha em `snes.c` (`free_accesstime` zera o ponteiro depois do
  `free`, marcada com "RH-Emu"); sem ela, fechar o núcleo e abrir outro jogo dá *double free*. Na S4, o aviso
  `rhEscritaRam` (campos no fim do `struct Snes` e quatro linhas em `snes.c`, todas marcadas "RH-Emu"): a
  DMA e a porta `$2180` escrevem na WRAM por fora da CPU, e o tradutor 65816 precisa saber para descartar o
  código traduzido dali. O adaptador
  fica em `src/core/nucleo_snes.cpp`.
- D-393: em `cart.c` e `cart.h`, os ganchos dos chips especiais (`rhChip`, `rhLer`, `rhEsc`, `rhReset`, `rhEstado`): o
  cartucho pergunta ao chip antes do mapa dele. Em `snes_other.c`, o tamanho da ROM e da RAM do cabeçalho tem limite (um
  byte estragado dava um deslocamento sem sentido). Tudo marcado "RH-Emu".
- D-476: em `ppu.c` e `ppu.h`, `ppu_setSkip` (um campo e um desvio na linha pintada): com o pulo de quadros, a linha não é
  pintada, e o resto do PPU (sprites demais na linha, contadores, interrupções) anda igual. Marcado "RH-Emu".
- Limite que fica: a tabela de tempos de acesso (`access_time`) é global no LakeSnes, então só pode haver
  **um núcleo de SNES aberto por vez** (o app nunca abre dois; o teste também não).
