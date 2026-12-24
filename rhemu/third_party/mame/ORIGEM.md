# MAME (origem do som do Dreamcast e base dos registradores do Dreamcast)

- Página original: https://github.com/mamedev/mame
- Commit: `a9ce991`.
- Licença: **BSD-3-Clause**, conferida no cabeçalho de cada arquivo usado (o MAME inteiro é GPL-2.0+; os arquivos abaixo, não).
  `LICENSE` é o modelo do próprio MAME (`docs/legal/BSD-3-Clause`); os donos estão na tabela.
- Nenhum arquivo do MAME está aqui: o que saiu dele foi reescrito para o RH-Emu, sem o resto da biblioteca dele.
- **Não usados, por serem LGPL:** `dccons.cpp`, `dc.cpp` e `saturn.cpp`.

| No RH-Emu | De onde saiu | Donos |
|---|---|---|
| `src/core/dc/aica.*` | `src/devices/sound/aica.cpp`, `aicadsp.cpp` | ElSemi, Deunan Knute, R. Belmont (agradecimento a kingshriek) |
| registradores em `src/core/dc/pvr.*` | `src/mame/sega/powervr2.cpp` | Olivier Galibert |
| respostas em `src/core/dc/maple.*` | `src/mame/sega/mapledev.cpp`, `dc-ctrl.cpp`, `maple-dc.cpp` | Olivier Galibert |
| registradores do leitor de GD em `src/core/nucleo_dc.cpp` | `src/devices/bus/ata/gdrom.cpp` | smf, Angelo Salese |
