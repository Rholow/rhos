# SameBoy (Core: chips do Game Boy e do Game Boy Color)

- Página original: https://github.com/LIJI32/SameBoy
- Commit copiado: `ea667ad79aa28409f034b1fd6da7304e1844750d` (02/11/2026), só a pasta `Core/`.
- Licença: Expat (MIT), `LICENSE` copiado sem mudança. As pastas `iOS` e `HexFiend` do projeto (com condições
  próprias) não vieram. As ROMs de boot (`BootROMs/`) também não: o núcleo começa no estado de depois do boot.
- Arquivos que não vieram: `cheats.c`, `cheat_search.c`, `debugger.c`, `rewind.c`, `sm83_disassembler.c` e
  `symbol_hash.c` (desligados por `GB_DISABLE_*` no CMake).
- Mudanças do RH-Emu nos arquivos: **nenhuma**. O acesso às funções internas da CPU (conflitos de escrita, HALT,
  STOP e entrada de interrupção) é feito por `src/core/gb/sameboy_ponte.c`, que inclui o `sm83_cpu.c`.
