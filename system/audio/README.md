# Áudio da trilha B (kernel linux-nx)

| Arquivo | Vai para | O que faz |
|---|---|---|
| `ucm2/conf.d/tegra-ape/Nintendo Switch.conf` | `/usr/share/alsa/ucm2/conf.d/tegra-ape/` | casa a placa do kernel novo (driver `tegra-ape`, nome "Nintendo Switch") |
| `ucm2/Tegra/nintendo-switch/HiFi.conf` | `/usr/share/alsa/ucm2/Tegra/nintendo-switch/` | rotas do AHUB (ADMAIF1 ↔ I2S1) e do codec ALC5639: alto-falante, fone e microfone do fone |
| `wireplumber/90-rhos-audio.conf` | `/usr/share/wireplumber/wireplumber.conf.d/` | 48 kHz no alto-falante; som da TV com prioridade no dock |

No kernel novo, o AHUB do mainline começa **sem rotas**: sem este UCM, o console fica mudo. O UCM do L4S não serve como está: ✅ 7 controles dele não existem no mainline (`tools/audio/verificar-ucm.sh` mostra quais).

**Kernel** (`kernel/patches/nx/0001-fric-audio-hda-e-deteccao-de-fone.patch`, só no DT do OLED):
- liga o **HDA** (som pela TV no dock), que estava desligado no Mariko;
- adiciona `hp-det-gpios` (PV6, ativo em nível baixo, como no DT do L4S 4.9). Isso cria o controle `Headphones Jack`, e o som troca sozinho entre alto-falante e fone.

**Conferido na nuvem:**
- ✅ os 27 controles existem no código do linux-nx;
- ✅ o `alsaucm` lê o UCM inteiro;
- ✅ o DTB compila com o patch.

**No aparelho:** ❓ som no alto-falante, no fone, no microfone do fone, na TV e a troca automática ao plugar o fone (pendência 3.13).

**Rollback:** apagar os arquivos acima. O patch de DT sai do `kernel/patches/nx/`.
