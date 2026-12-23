# SkyEmu (origem do vídeo, do som, da DMA e dos timers do GBA)

- Página original: https://github.com/skylersaleh/SkyEmu
- Commit consultado: `c40cef7797143a37ae57dc771cd32899e02191f9`, arquivo `src/gba.h`.
- Licença: MIT, `LICENSE` copiado sem mudança.
- Nenhum arquivo do SkyEmu está aqui: ele anda todos os chips a cada ciclo e a CPU dele chama os chips. No RH-Emu as
  regras foram **reescritas por eventos**, para andar junto com o ARM7 traduzido:

| No RH-Emu | De onde saiu |
|---|---|
| `src/core/gba/ppu.*` | `gba_tick_ppu` |
| `src/core/gba/apu.*` | `sb_process_audio` e `gba_audio_*` |
| DMA, timers, esperas da memória, saves e mapa em `src/core/nucleo_gba.cpp` | `gba_tick_dma`, `gba_compute_timers`, `gba_recompute_waitstate_table`, `gba_process_flash_state_machine`, `gba_process_rtc_state_machine`, `gba_dword_lookup` |
