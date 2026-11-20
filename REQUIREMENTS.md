# RhOS: requisitos, do kernel ao driver

Matriz única, pedida na Fase 1. Foco: **trilha B** (ADR 0004). A trilha A é a entrada de compatibilidade.
Detalhes e fontes: `docs/pesquisa/kernel-A-vs-B.md` (matriz do kernel, com estatística), `docs/auditoria-componentes.md` (hardware → driver → firmware → userspace) e `docs/revisao-geral.md` (tudo o que foi pedido × estado).

✅ ok (conferido no código ou no build) · 🟡 presente, a confirmar · ❌ falta · ❓ só o aparelho responde

| Componente | Exigido para | Trilha B (linux-nx 7.4) | Trilha A (L4S 4.9) | Status B | Onde no repo |
|---|---|---|---|---|---|
| binder + binderfs | Android (Waydroid) | binder em Rust + binderfs | binder clássico | ✅ compila | `kernel/rhos-nx.config` |
| ashmem/memfd, namespaces, cgroups v2, overlayfs, veth, netfilter | Android | presentes | presentes | ✅ | `kernel-A-vs-B.md` §3 |
| binfmt_misc | Box64/FEX | sim | sim (ligado pelo RhOS) | ✅ | configs |
| futex_waitv (fsync) / ntsync | Proton | ambos | só fsync (backport do L4S) | ✅ | `system/platform` (detecção) |
| PSI | systemd-oomd | nativo | backport do RhOS (13 patches) | ✅ | `kernel/patches/psi/` |
| MGLRU, zram, zswap | memória (4 GB) | sim | sim | ✅ | `system/memory` |
| BFQ / Kyber | E/S do microSD | sim (BFQ escolhido) | não (deadline) | ✅ | `system/rhos/src/io.rs` |
| sched_ext | escalonador de jogo | sim | não | 🟡 falta o pacote `scx` | pendência |
| hid-nintendo, Joy-Con nos trilhos, uinput, evdev, toque | entrada | sim | sim | ✅ ❓ | `auditoria` §1 |
| Bluetooth BCM4356A3 (UART) + firmware | controles BT, áudio BT | `hci_uart` BCM + `BCM4356A3.nvidia,fric.hcd` | idem (nome antigo) | ✅ ❓ | `firmware/` |
| Wi-Fi BCM4356A3 (PCIe) + firmware + NVRAM | rede | `brcmfmac` + `*.nvidia,fric.bin/.txt` | idem | ✅ ❓ (MAC) | `firmware/` |
| USB (XHCI B01) | dock, USB | `nvidia/tegra210b01/xusb.bin` | firmware do BSP | ✅ ❓ | `firmware/` |
| cpufreq, devfreq da GPU, EMC, thermal | OC seguro, travas | cpufreq, nouveau devfreq, tegra210-emc | cpufreq, nvgpu devfreq, EMC ❓ | ✅ ❓ | `system/power` |
| suspend (SC7) | Energia | ❓ | ✅ (anos de uso) | ❓ | pendência 3.4 |
| GPU (3D) | interface, jogos | nouveau + Mesa 26.2.6 (NVK, Vulkan 1.3) | nvgpu + BSP NVIDIA (Vulkan 1.2) | ✅ ❓ | `graphics/mesa`, `system/platform` |
| Firmware da GPU | nouveau | `nvidia/gm20b/*` | do BSP | ✅ | `firmware/` |
| Tela OLED (DSI), dock (DP alt mode), HDMI-CEC | tela | tegra-drm, BM92T, CEC | tegra-dc | ✅ ❓ | `auditoria` §1 |
| Áudio (AHUB + ALC5639) | som | UCM próprio + patch de DT (fone) | UCM do L4S | ✅ ❓ | `system/audio`, `kernel/patches/nx` |
| Som pela TV (HDA) | dock | patch de DT liga o HDA | BSP | ✅ ❓ | `kernel/patches/nx` |
| Vídeo por hardware (NVDEC) | YouTube | driver ✅, firmware ✅, falta userspace | BSP | 🟡 plano V1 | `docs/pesquisa/video.md` |
| Vulkan para DXVK/VKD3D | jogos DX9-12 | NVK 1.3 (DXVK/VKD3D do Proton, ARM64X) | 1.2 (Sarek + VKD3D 2.3.1) | ✅ ❓ | `docs/pesquisa/dx12.md` |
| Box64 / FEX | jogos x86 | Box64 ✅ / FEX ❌ | idem | 🟡 | `tools/build-a57` |
| Proton A57, GE-Proton | jogos Windows | ✅ (hash) | ✅ | ✅ | `services/steam-runtime` |
| Cliente Steam ARM64 (sem LSE) | Steam, conquistas, Cloud | build 1776387948 fixada | idem | ✅ ❓ | `system/rhos/src/steam_cliente.rs` |
| PipeWire, WirePlumber, BlueZ, NetworkManager/iwd | som, BT, rede | escolhidos | idem | 🟡 imagem | `componentes-base.md` |
| Apps Android nativos (ATL + bubblewrap, sem Android por baixo) | APK, loja F-Droid | caixa Alpine ARM64 | — | ✅ ❓ | `system/rhos/src/apk.rs`, `image/atl.sh` |
| Interface console (abas, painel Y) | tudo | no PC | no PC | ❌ junção | pendência 1.1 |
| Imagem bootc | instalar | ❌ | ❌ | ❌ | pendência 2.1 |
