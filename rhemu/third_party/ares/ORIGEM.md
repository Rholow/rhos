# ares (origem do VDP do Mega Drive, do VDP do Master System/Game Gear, do SN76489 e dos chips do PS1)

- Página original: https://github.com/ares-emulator/ares
- Commit consultado: `99a40a48677075c4b6b120ef69c656fe48fbed98`. Do VDP do Mega Drive foi consultada também a versão
  por linha da tag `v139` (`ares/md/vdp-performance`).
- Licença: ISC, `LICENSE` copiado sem mudança.
- Nenhum arquivo do ares está aqui: o código dele depende da biblioteca e das threads cooperativas do projeto. O que
  está no RH-Emu foi **reescrito a partir dele**, por eventos:

| No RH-Emu | De onde saiu |
|---|---|
| `src/core/sega/vdp_md.*` | `ares/md/vdp/` |
| `src/core/sega/vdp_ms.*` | `ares/ms/vdp/` |
| `src/core/sega/psg.hpp` | `ares/component/audio/sn76489/` |
| controles e mapa em `src/core/nucleo_md.cpp` | `ares/md/controller/`, `ares/md/apu/bus.cpp` |
| portas e mapeadores em `src/core/nucleo_sms.cpp` | `ares/ms/cpu/memory.cpp`, `ares/ms/cartridge/board/` |
| `src/core/ps1/gpu.*`, `src/core/ps1/desenho.*` | `ares/ps1/gpu/` |
| `src/core/ps1/spu.*` | `ares/ps1/spu/` |
| `src/core/ps1/mdec.*` | `ares/ps1/mdec/` |
| `src/core/ps1/cdrom.*` | `ares/ps1/disc/` |
| `src/core/ps1/tempos.*`, `src/core/ps1/irq.hpp` | `ares/ps1/timer/`, `ares/ps1/interrupt/` |
| `src/core/ps1/sio.*` | `ares/ps1/peripheral/` |
| `src/core/n64/rsp.*`, `src/core/n64/cartucho.*` | `ares/n64/rsp/`, `ares/n64/cartridge/`, `ares/n64/pif/`, `ares/n64/controller/` |
| `src/core/n64/saves.inc` | `mia/medium/nintendo-64.cpp` |
| DMA e mapa em `src/core/nucleo_ps1.cpp` | `ares/ps1/dma/`, `ares/ps1/memory/` |
| `src/core/snes/superfx.cpp` | `ares/component/processor/gsu/`, `ares/sfc/coprocessor/superfx/` |
| `src/core/snes/sa1.cpp` | `ares/sfc/coprocessor/sa1/` |
| S-DD1, SPC7110, OBC1, S-RTC e relógio da Epson em `src/core/snes/chips.cpp` | `ares/sfc/coprocessor/{sdd1,spc7110,obc1,sharprtc,epsonrtc}/` |
