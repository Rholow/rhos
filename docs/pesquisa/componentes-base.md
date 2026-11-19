# RhOS: os melhores componentes-base, camada por camada

> Objetivo: o RhOS como **sistema próprio** (não um LineageOS modificado), montado sobre os melhores repositórios abertos de cada camada, com cada um otimizado para o Switch OLED (HEG-001, Tegra X1+ / T210B01, codinome `fric`/`aula`).
> A lista exata, com commit fixado e licença, está em [`manifest/components.yaml`](../../manifest/components.yaml). As fontes se baixam com `tools/fetch-sources.sh`.
> Pesquisa de 2026-11-19. ✅ confirmado · 🟡 hipótese · ❓ a medir no aparelho.

## Visão geral

```
 Hekate (intocado) ─► U-Boot (switch-uboot) ─► kernel RhOS + initramfs ─► userspace RhOS
                                                │
          A2: L4S 4.9 + nvgpu + BSP NVIDIA r32.7.6   |   B: linux-nx 7.4 + nouveau + Mesa NVK
                                                │
   systemd · PipeWire · BlueZ · NetworkManager/iwd · joycond · Runtime Manager (Rust)
                                                │
          UI RhOS (abas, painel Y)  ·  Waydroid (Android)  ·  Steam Services + Steam Runtime
```

## Camadas

| Camada | Melhor base encontrada | Alternativa | Por quê | O que o RhOS precisa fazer |
|---|---|---|---|---|
| **Boot** | Hekate (sem modificação) → `switchroot/bootstack/switch-uboot` → `l4t-community/kernel/l4t-initramfs` | — | É a cadeia usada por L4S, Switchroot e Android; roda do microSD | Uma entrada Hekate própria `RhOS` (e `RhOS-B` para a trilha mainline). Nada fora da partição do RhOS |
| **Kernel** | **A2:** `l4t-community/kernel/l4t-kernel-4.9` (`fedora-dev`) | **B:** `l4t-community/kernel/linux-nx` (`nx/v7.4`) | A2: 20,5/24 requisitos medidos (sem binderfs; PSI via backport do RhOS); B: 16/24 hoje, 21/24 com mudanças de config. Ver [`kernel-A-vs-B.md`](kernel-A-vs-B.md) | defconfig `rhos_defconfig`: ligar PSI, ntsync (B), hid-nintendo (B), Rust binder (B); teto de clocks de fábrica; remover os 2 módulos próprios |
| **Device tree (OLED)** | A2: `switch-l4t-platform-t210-nx` · B: `tegra210b01-fric.dts` | — | ✅ ambos descrevem o OLED | Conferir no DT: EMC ≤ 1600 MHz (o B lista OPP de 2133 MHz), painel Samsung, toque, ventoinha |
| **Driver de GPU** | A2: nvgpu (linha r32) | B: nouveau (devfreq gk20a/gm20b) | A2: driver NVIDIA completo, casado com o BSP; B: aberto | Fixar o par kernel↔userspace (hipótese nº 1 do erro de GPU) |
| **Userspace gráfico** | A2: **NVIDIA L4T BSP r32.7.6** (proprietário, baixado com hash) | B: **Mesa 26.2.6 + 47 patches L4S** | r32.7.6 é a última versão do L4T para T210; os patches de Mesa do L4S cobrem NVK/NAK em Maxwell | Script de fetch com SHA-256; nunca no Git |
| **Display / compositor** | UI própria do RhOS; referência **MithraUI** (Qt/QML, Wayland experimental + X11) | X11 (padrão do L4S) | ✅ O MithraUI documentou e corrigiu o corte 720×720 e a imagem invertida no Wayland/EGLStream do BSP 32.7.6 | Portar a correção de `tegra_dc_ext_set_windowattr()` e o adaptador de modo NVDC se a UI do RhOS usa Wayland |
| **GL 32 bits** | `theofficialgman/gpu-bridge` (MIT) | — | GL para processos armhf sobre NVIDIA | Só se houver jogos/apps de 32 bits |
| **Entrada** | kernel `joycon-serdev` + `hid-nintendo`; `DanielOgorchock/joycond` | fork Switchroot | ✅ presentes nos 3 kernels | Painel Y, mapeamento LR/A/B, toque `stmfts` |
| **Áudio** | **PipeWire 1.6.11** + WirePlumber + ALSA UCM de `switch-l4t-configs` | — | É o que o L4S usa (pipewire-alsa/pulseaudio) | Perfil de dock (HDMI/DP), BT A2DP |
| **Bluetooth** | **BlueZ 5.88** + `hci_uart` BCM no kernel | — | ✅ DT: `brcm,bcm43438-bt` na UART; o A2 e o B já trazem `BT_HCIUART_BCM` | Firmware `.hcd` do BCM4356A3 com hash; reconexão após suspend |
| **Wi-Fi** | `brcmfmac` (PCIe) + firmware `brcmfmac4356-pcie` + NVRAM do OLED | `bcmdhd` (atual) | ✅ DT: `brcm,bcm4356-fmac` em PCIe | Origem e licença do NVRAM do OLED ❓; NetworkManager ou iwd (a decidir pela medição de RAM ❓) |
| **Memória** | zram (lz4/zstd) + MGLRU (A2 tem backport) + PSI | — | 4 GB exigem MGLRU e zram bem ajustados | Runtime Manager congela/encerra Android e Steam; tamanhos de zram **a medir** |
| **Contêiner Android** | **Waydroid 1.6.3** | ATL (experimental) | Padrão de mercado; no A2 usa os nós clássicos de binder (o L4S não tem binderfs) | Imagem: LineageOS (padrão do Waydroid) ou AOSP próprio. **Decisão sua**. GPU: ver [`android-gpu.md`](android-gpu.md) |
| **Loja** | Play (no contêiner) + **F-Droid** + **Aurora Store 4.8.4** | — | Fontes em camadas, como pede a Fase 5 | Busca unificada mostrando a origem de cada app |
| **Steam (cliente)** | cliente ARM64 **build 1776387948** fixado | + **LSE-Emu** só no processo; cliente x86 via FEX | ✅ última build sem LSE (issue #13288) | Script de fetch da CDN Valve com hash; bloquear autoatualização |
| **Steam (jogos)** | **Proton 11 ARM64 recompilado para A57** + **Box64 v0.4.4** + **FEX-2611.1** + **DXVK-Sarek v1.14.1** | B: DXVK 3.1.1 + VKD3D-Proton 3.1 | Vulkan 1.2 no A2 limita a D3D8-11 | Rotas nativo → Box64/FEX → Proton. Ver [`steam-arm64-a57.md`](steam-arm64-a57.md) |
| **Steam Services** | **SteamKit2** (LGPL-2.1) + **DepotDownloader 3.4.0** (GPL-2.0) | GameNative (só referência) | Biblioteca, downloads e Cloud sem o cliente | Serviço .NET separado; o resto em Rust (Fase 4) |
| **Base / build da imagem** | **`switch-bootc`** (Fedora 44 imutável, rollback atômico) | `l4s-debian` (Debian trixie); referências `l4s-pipeline`, `jet-factory` | Ver [`base-do-sistema.md`](base-do-sistema.md) | Containerfile do RhOS como camada própria sobre a COPR L4S |

## Perguntas que dependem de você

1. **Kernel:** A2 como base e B como trilha experimental (minha recomendação), ou outra combinação?
2. **Base do userspace:** o RhOS hoje é montado sobre qual distribuição (Ubuntu, Fedora, Debian, algo próprio)? O L4S oferece Fedora 44 (`l4s-bsp`, COPR) e Debian (`l4s-debian`). Para "do zero", a opção mais controlável é uma imagem própria (estilo `jet-factory`/bootc) sobre Fedora ou Debian.
3. **Android sem LineageOS:** aceitar a imagem LineageOS **só dentro do contêiner**, ou compilar AOSP com os patches do Waydroid (bem mais trabalho)?
4. **Blobs proprietários** (BSP NVIDIA, firmware Broadcom, cliente Steam, blobs Shield): confirma o modelo "script de fetch com hash, nunca no Git"?
