# Auditoria: drivers, firmwares e componentes do RhOS (Switch OLED)

> Feita em 2026-11-19 sobre as configs **compiladas** dos dois kernels (`.config` do L4S 4.9 + PSI e do linux-nx 7.4 + `rhos-nx.config`) e o código do repositório.
> ✅ presente e conferido · 🟡 presente, mas recente, não comprovado ou depende de decisão · ❌ falta · ❓ só o aparelho responde.
> "A2" = trilha principal (L4S 4.9 + driver NVIDIA). "B" = trilha nova (linux-nx 7.4 + nouveau).

## 1. Hardware do OLED → driver no kernel

| Peça | A2 (L4S 4.9) | B (linux-nx 7.4) | Observação |
|---|---|---|---|
| Tela OLED (DSI, painel Samsung) | ✅ `TEGRA_DC` + DT `fric` | ✅ `DRM_TEGRA` + `nintendo,nx-dsi` | orientação no Wayland/EGLStream do A2: correção do MithraUI ainda não portada (pendência 4.3) |
| GPU GM20B | ✅ nvgpu (r32.5) | ✅ nouveau (devfreq gk20a) | |
| Dock: USB-PD (BM92T) + DisplayPort alt mode | ✅ `BM92TXX` | 🟡 `TYPEC_BM92TXX` + `TYPEC_DP_ALTMODE` (commits de nov/2026) | ❓ dock na B |
| HDMI-CEC (TV no dock) | 🟡 via BSP (v4l-utils) | ✅ `CEC_CORE` | |
| Toque | ✅ `TOUCHSCREEN_FTM4` (STM) | ✅ `TOUCHSCREEN_STMFTS` | |
| Joy-Con nos trilhos (UART) | ✅ `JOYSTICK_JOYCON_SERDEV` (m) | ✅ (y) | |
| Joy-Con/Pro Controller por Bluetooth | ✅ `HID_NINTENDO` | ✅ (ligado pelo RhOS) | |
| Vibração (HD Rumble) | ✅ `NINTENDO_FF`, `JOYCON_SERDEV_FF` | ✅ | |
| Bluetooth BCM4356 (UART) | ✅ `BT_HCIUART_BCM` (ligado pelo RhOS) | ✅ | firmware: ver seção 2 |
| Wi-Fi BCM4356A3 (PCIe) | ✅ `BRCMFMAC_PCIE` | ✅ | firmware: ver seção 2 |
| Áudio (codec RT5640/ALC5639, AHUB) | ✅ `SND_SOC_RT5640`, `SND_SOC_TEGRA_ALT` + UCM do L4S | ✅ `SND_SOC_TEGRA210_AHUB` + `TEGRA_MACHINE_DRV`; UCM próprio (`system/audio/`) | ✅ UCM com os 27 controles conferidos no código; ✅ patch de DT: HDA (som na TV) estava desligado no OLED e faltava a detecção de fone; ❓ som no aparelho |
| Bateria (MAX17050) | ✅ `BATTERY_MAX17042` | ✅ | |
| Carregador (BQ24193) | ✅ `CHARGER_BQ2419X` | ✅ `CHARGER_BQ24190` | |
| PMIC / reguladores (MAX77620, MAX77812) | ✅ | ✅ | |
| Ventoinha | ✅ `PWM_FAN` | ✅ `SENSORS_PWM_FAN` | curva própria: pendência 4.4 |
| Sensores térmicos | ✅ `TEGRA_SOCTHERM` | ✅ `TEGRA_SOCTHERM` + `SENSORS_LM90` | |
| IMU (giroscópio/acelerômetro) | ✅ `INV_ICM42607X` + `IIO_ST_LSM6DSX` | ✅ `INV_ICM42607` (m) + `LSM6DSX` | o chip varia por revisão |
| Sensor de luz (brilho adaptativo) | ✅ `BH1730` | ✅ | uso pelo RhOS: pendência 4.4 |
| Botões (volume, power) | ✅ `KEYBOARD_GPIO` | ✅ | |
| Brilho da tela | ✅ `BACKLIGHT_PWM` | ✅ | |
| USB (XHCI Tegra) | ✅ + firmware xusb do BSP | ✅ | |
| microSD (SDHCI Tegra) | ✅ | ✅ | |
| Escala dinâmica da RAM (EMC/ACTMON) | ✅ (nvgpu/BSP) | 🟡 `ARM_TEGRA_DEVFREQ` + ACTMON (nov/2026) | controle de teto: ❓ (pendência 3.5) |
| Suspend (SC7) | ✅ (usado há anos no L4S) | ❓ | |
| Decodificação de vídeo por hardware (NVDEC) | ✅ via BSP NVIDIA (`chromium-nvdec`, gstreamer) | ❌ o kernel tem o driver `tegra-drm/nvdec` (compilado, compatível `nvidia,tegra210-nvdec`), mas o nó está `disabled` no DT do Switch, falta o firmware `nvidia/tegra210/nvdec.bin` e não existe programa no Linux que use esse motor (sem VA-API nem V4L2 para ele): vídeo em software | o NVDEC é um motor do host1x, separado da GPU. Plano para ter vídeo por hardware: `docs/pesquisa/video.md` |

**Resultado:** nenhum driver de hardware do OLED falta nas duas trilhas. Na B, o que falta é **maturidade** (dock, EMC, suspend, NVDEC), não driver.

## 2. Firmwares

| Firmware | Origem | Status |
|---|---|---|
| BT `brcm/BCM4356A3.hcd` | árvore do kernel L4S 4.9 (`firmware/brcm`) | ✅ **corrigido nesta rodada:** `kernel/build.sh` não rodava `firmware_install` (o Bluetooth e o Wi-Fi ficariam sem firmware); agora roda e confere |
| Wi-Fi `brcm/brcmfmac4356A3-pcie.bin` | idem | ✅ idem |
| Wi-Fi NVRAM `brcmfmac4356A3-pcie.txt` | `switch-l4t-configs` (L4S) | ✅ vem no pacote de configs do L4S |
| USB `tegra210b01_xusb_firmware`, `tegra21x/nvhost_tsec.fw` | BSP NVIDIA / configs do L4S | ✅ via pacotes do L4S (proprietário: nunca no Git) |
| Firmwares na trilha B (mainline) | `firmware/rhos-firmware-b.sh`: BT, Wi-Fi e NVRAM do L4S com os nomes que o mainline pede (`*.nvidia,fric.*`), USB `tegra210b01/xusb.bin` | ✅ 21 arquivos baixados das fontes fixadas, hashes conferidos; ❓ `dmesg` e MAC no aparelho |
| GPU nouveau (GM20B), VIC, NVDEC | `linux-firmware` `20261019` | ✅ no `rhos-firmware-b.sh`, com hash |

## 3. Gráficos

| Componente | A2 | B |
|---|---|---|
| OpenGL/GLES/EGL | ✅ BSP NVIDIA r32.7.6 (proprietário) | ✅ **Mesa 26.2.6 + 47 patches do L4S, compilada aqui para A57** (`graphics/mesa/build-mesa-nx.sh`) |
| Vulkan | ✅ ICD NVIDIA 1.2.131 | ✅ **NVK compilado aqui; carrega no A57 emulado** (anuncia Vulkan 1.4.354) |
| DX9-11 | ✅ DXVK-Sarek 1.14.1 (aplicado com hash) | ✅ Sarek ou DXVK do Proton |
| DX12 | ✅ VKD3D-Proton 2.3.1 (aplicado com hash) | 🟡 VKD3D atual (NVK não conformante no Tegra) |
| Compositor da interface console | ❌ **decisão pendente** (1.3): X11 kiosk × Wayland | ❌ idem (Wayland com GBM é o natural) |

## 4. Android (Waydroid)

| Componente | A2 | B |
|---|---|---|
| binder | ✅ nós clássicos | ✅ binder em Rust + binderfs |
| GPU no Android | ❌ software (SwiftShader), explícito pelo `rhos-waydroid-gpu`; caminhos P1/P2 em `android-gpu.md` | ✅ **GLES na GPU com a imagem oficial do Waydroid** (gallium nouveau + minigbm), com `drm_device` fixado no nouveau pelo `rhos-waydroid-gpu`; Vulkan = lavapipe até existir o overlay NVK para Android (pendência 2.4) |
| Imagem Android | ❌ **decisão pendente** (1.4): LineageOS do Waydroid × AOSP | idem |
| Play Store (GApps) | 🟡 imagem GAPPS do Waydroid, baixada no aparelho (proprietária) | idem |
| Loja: F-Droid, Play, Aurora | ✅ `rhos-loja` (instalar/abrir/buscar) | idem |

## 5. Steam e jogos

| Componente | Status |
|---|---|
| Proton 11 ARM64 para A57 | ✅ publicado e **verificado aqui** (849 binários, 0 LSE sem guarda); recompilação: pendência 2.3 |
| VKD3D 2.3.1 / DXVK-Sarek | ✅ `rhos-proton-camadas` (SHA-256, backup, restauração bit a bit) |
| Box64 (TEGRAX1) | ✅ compilado e validado no A57 emulado |
| FEX | ❌ pendência 2.2 (precisa de ARM64) |
| LSE-Emu | ✅ modo trap; modo patch ❓ (teste 0002) |
| Cliente Steam fixado (build 1776387948) | ❌ **script de download ainda não escrito** (pendência 4.1) |
| Steam Services (login QR, biblioteca, Cloud) | ✅ `rhos-steam` (18 testes); ❓ conta real |
| Mapeamento dos saves do Cloud para o prefixo do Proton | ❌ pendência 4.2 |

## 6. Sistema

| Componente | Status |
|---|---|
| Energia/OC seguro com travas | ✅ `rhos-power`, `oc-validate.sh` |
| Memória (zram, swap, THP, MGLRU, oomd/earlyoom) | ✅ `rhos-memory`; systemd-oomd ✅ com o PSI do kernel RhOS |
| Runtime Manager (Android/Steam sob demanda, modo jogo, camadas, GPU do Waydroid) | ✅ `rhos-runtime` |
| E/S, rede, logs | ✅ `system/perf` |
| Imagem bootc do RhOS | ❌ pendência 2.1 |
| Aba Atualizações (bootc upgrade/rollback) | ❌ pendência 4.5 |
| Entrada no Hekate / instalação no cartão | ❌ escreve fora da pasta do RhOS: **só com confirmação sua** |
| Interface console (UI) | ❌ está no PC (pendência 1.1) |

## O que falta, em uma frase

**Nenhum driver de hardware falta.** Faltam: **duas decisões suas** (compositor da UI e imagem Android), a **imagem bootc**, o **FEX**, o **Mesa para Android** (NDK), o **download do cliente Steam fixado**, o **mapeamento dos saves** e a **interface do PC**. Tudo isso está listado com o motivo em `docs/pendente-pc-local.md`.
