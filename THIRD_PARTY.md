# Componentes de terceiros

Gerado por `tools/gen-third-party.sh` a partir de `manifest/components.yaml`. **Não editar à mão.**
Componentes marcados como proprietários nunca entram no Git; são baixados no build por script com hash.

| Componente | Camada | Trilha | Tipo | Licença | Uso no RhOS | Origem | Commit / ref |
|---|---|---|---|---|---|---|---|
| kernel-l4s-4.9 | kernel | A2 | git | GPL-2.0-only | kernel 4.9 L4T com backports (futex_waitv, openat2, VA48, MRS, MGLRU, cgroup v2 freezer) + PSI do RhOS (kernel/patches/psi) | https://gitlab.com/l4t-community/kernel/l4t-kernel-4.9.git | `8698702252c4` (fedora-dev) |
| kernel-linux-nx | kernel | B | git | GPL-2.0-only | kernel mainline 7.4 para o Switch (DTS do OLED tegra210b01-fric, nouveau, tegra-drm) | https://gitlab.com/l4t-community/kernel/linux-nx.git | `07e0c419b9f5` (nx/v7.4) |
| kernel-lineage-nx | kernel | ref | git | GPL-2.0-only | kernel atual do RhOS 2.5.0 (4.9.141-g29d4f3430fe5); só para comparação e rollback | https://github.com/LineageOS/android_kernel_nvidia_kernel-nx.git | `29d4f3430fe5` (lineage-22.2) |
| nvgpu-lineage | kernel | ref | git | GPL-2.0-only | nvgpu usado pelo kernel atual (segue NVIDIA linux-nvgpu jetson_35.5) | https://github.com/LineageOS/android_kernel_nvidia_nvgpu.git | `245403fa9edf` (lineage-22.2) |
| nvgpu-switchroot | kernel | A2 | git | GPL-2.0-only | nvgpu usado pelo CI do L4S para o kernel 4.9 (branch corrigida; compilado pelo kernel/build.sh) | https://gitlab.com/switchroot/kernel/l4t-kernel-nvgpu.git | `1ae0167d3602` (linux-3.4.0-r32.5) |
| l4t-soc-t210 | kernel | A2 | git | GPL-2.0-only | DT do SoC T210 (árvore mesclada do kernel) | https://gitlab.com/switchroot/kernel/l4t-soc-t210.git | `0d7816046cb0` (l4t/l4t-r32.5) |
| l4t-soc-tegra | kernel | A2 | git | GPL-2.0-only | DT comum Tegra (árvore mesclada do kernel) | https://gitlab.com/switchroot/kernel/l4t-soc-tegra.git | `d2692b96d3a8` (l4t/l4t-r32.5) |
| l4t-platform-tegra-common | kernel | A2 | git | GPL-2.0-only | DT de plataforma Tegra (árvore mesclada do kernel) | https://gitlab.com/switchroot/kernel/l4t-platform-tegra-common.git | `1677f40a0b1b` (l4t/l4t-r32.5) |
| l4t-platform-t210-common | kernel | A2 | git | GPL-2.0-only | DT de plataforma T210 (árvore mesclada do kernel) | https://gitlab.com/switchroot/kernel/l4t-platform-t210-common.git | `846ce66ee941` (l4t/l4t-r32.5) |
| l4s-kernel-nvidia | kernel | A2 | git | GPL-2.0-only | overlay NVIDIA (tegra_dc, nvmap, host1x) do L4S | https://gitlab.com/l4t-community/kernel/switch-l4t-kernel-nvidia.git | `54e79a487dc7` (linux-6.0.0) |
| l4s-platform-t210-nx | kernel | A2 | git | GPL-2.0-only | device tree da plataforma T210/Switch para o kernel 4.9 | https://gitlab.com/l4t-community/kernel/switch-l4t-platform-t210-nx.git | `0eec94ae2bcf` (linux-6.0.0) |
| l4t-initramfs | boot | both | git | a confirmar | initramfs (montagem do rootfs no microSD, atualização de kernel e módulos) | https://gitlab.com/l4t-community/kernel/l4t-initramfs.git | `a7e5f3c59624` (master) |
| switch-uboot | boot | both | git | GPL-2.0-or-later | U-Boot chamado pelo Hekate (o Hekate em si NÃO é modificado) | https://gitlab.com/switchroot/bootstack/switch-uboot.git | `722e2b86be9a` (linux-hekatf) |
| mesa-l4s | graphics | B | git | MIT | spec + 47 patches de Mesa 26.2.6 para Tegra/Maxwell (NVK, NAK, nouveau, zink) | https://gitlab.com/l4t-community/gnu-linux/fedora-copr/mesa.git | `6db4edff6038` (f44-testing) |
| l4s-bsp | graphics | A2 | git | GPL-3.0-only (spec); o BSP NVIDIA referenciado é LicenseRef-NVIDIA-Tegra | receita do userspace NVIDIA L4T r32.7.6 (o BSP em si é proprietário: ver nvidia-l4t-bsp) | https://gitlab.com/l4t-community/gnu-linux/fedora-copr/l4s-bsp.git | `d511d01eeb6b` (f44-testing) |
| nvidia-l4t-bsp | graphics | A2 | proprietary | LicenseRef-NVIDIA-Tegra (proprietário; não redistribuir) | EGL/GLES/Vulkan/nvdc da NVIDIA para T210 (baixar no build com SHA-256 fixado; hash a registrar) | https://developer.nvidia.com/downloads/embedded/l4t/r32_release_v7.6/t210/jetson-210_linux_r32.7.6_aarch64.tbz2 | `n/a` (r32.7.6) |
| gpu-bridge | graphics | A2 | git | MIT | GL para processos armhf (32 bits) sobre o driver NVIDIA (só X11/Xwayland) | https://github.com/theofficialgman/gpu-bridge.git | `9cf834b87ecb` (master) |
| mithraui | ui | ref | git | a confirmar | referência de shell Qt/QML e das correções de scanout Wayland no BSP 32.7.6 (a UI do RhOS continua própria) | https://gitlab.com/l4t-community/mithraui.git | `583ffb4c4b82` (master) |
| switch-l4t-configs | audio | both | git | a confirmar | ALSA UCM, udev, configs de dock e energia do Switch | https://gitlab.com/switchroot/switch-l4t-configs.git | `bead5330ef2a` (master) |
| l4s-pipeline | build | both | git | a confirmar | pipeline de build do L4S (referência para o build reproduzível do RhOS) | https://gitlab.com/l4t-community/gnu-linux/l4s-pipeline.git | `d4b5857969f0` (master) |
| jet-factory | build | both | git | a confirmar | gerador de imagens rootfs do L4S (referência) | https://gitlab.com/l4t-community/gnu-linux/jet-factory.git | `809d8e0eb572` (main) |
| joycond | input | both | git | GPL-3.0-only | junta os Joy-Con L+R num controle só (hid-nintendo / joycon-serdev) | https://github.com/DanielOgorchock/joycond.git | `4fe23eed6196` (master) |
| joycond-switchroot | input | ref | git | GPL-3.0-only | fork do Switchroot (comparar com o upstream) | https://gitlab.com/switchroot/userspace/joycond.git | `c83539a89950` (linux) |
| pipewire | audio | both | git | MIT | servidor de áudio (o L4S usa pipewire-alsa, pipewire-pulseaudio e alsa-ucm) | https://github.com/PipeWire/pipewire.git | `4287f3151077` (1.6.11) |
| bluez | bluetooth | both | git | GPL-2.0-or-later / LGPL-2.1-or-later | pilha Bluetooth em userspace (hci_uart BCM no kernel) | https://github.com/bluez/bluez.git | `34b6f8e0e998` (5.88) |
| firmware-bcm4356 | wifi | both | proprietary | Broadcom (redistribuível no linux-firmware; o NVRAM do OLED tem origem a confirmar) | firmware de Wi-Fi e BT do OLED (baixar com SHA-256 fixado; nunca no Git) | linux-firmware (brcm/brcmfmac4356-pcie.*) + NVRAM do OLED; BT BCM4356A3 .hcd | `n/a` (n/a) |
| waydroid | container | both | git | GPL-3.0-only | contêiner Android (a imagem padrão é LineageOS / Android 13: ver android-gpu.md seção 5) | https://github.com/waydroid/waydroid.git | `5b7e2e71be3f` (1.6.3) |
| atl | container | ref | git | a confirmar | frente experimental para APKs leves sem contêiner | https://gitlab.com/android_translation_layer/android_translation_layer.git | `22a96b28ee00` (master) |
| switchdeck | steam | A2 | git | GPL-3.0-only (scripts); os binários Valve em files/downgrade NÃO são livres e não serão copiados | referência de instalação do Steam ARM64 no Switch (downgrade, Proton, Box64, zram) | https://github.com/SildurFX/Switchdeck.git | `d9891477d8ce` (main) |
| lse-emu | steam | both | git | GPL-3.0-only | emulação de atômicos LSE no A57 (só no processo do Steam, nunca global) | https://github.com/SildurFX/LSE-Emu.git | `8bc9548ac6fd` (v0.1.0) |
| proton-arm64-a57 | steam | A2 | git | a confirmar (Proton © Valve; componentes LGPL/MIT) | Proton 11 ARM64 recompilado para ARMv8.0 (exige kernel A2 ou B) | https://github.com/Azkali/proton-arm64-a57.git | `a9fb25506a8e` (11.0-1-beta5-v80-standalone1) |
| box64 | steam | both | git | MIT | tradução x86_64 → ARM64 (Linux x86 e Proton x86_64) | https://github.com/ptitSeb/box64.git | `2f130fab1d6e` (v0.4.4) |
| fex | steam | both | git | MIT | tradução x86/x86_64 (exige MRS/openat2/VA48/futex_waitv) | https://github.com/FEX-Emu/FEX.git | `4f9c1f1e3644` (FEX-2611.1) |
| dxvk-sarek | steam | A2 | git | Zlib | D3D8-11 → Vulkan 1.1/1.2 (compatível com o driver NVIDIA L4T) | https://github.com/pythonlover02/DXVK-Sarek.git | `0c0e8f6f62c7` (v1.14.1) |
| dxvk | steam | B | git | Zlib | D3D8-11 → Vulkan 1.4 (só se o NVK no GM20B cumprir os requisitos) | https://github.com/doitsujin/dxvk.git | `b1a1c99ab52b` (v3.1.1) |
| vkd3d-proton | steam | B | git | LGPL-2.1-or-later | D3D12 → Vulkan 1.3 (impossível com Vulkan 1.2; só na trilha B) | https://github.com/HansKristian-Work/vkd3d-proton.git | `4522cc1a8b13` (v3.1) |
| steamkit2 | steam | both | git | LGPL-2.1-only | base dos RhOS Steam Services (login, biblioteca, Cloud, conquistas); usado via NuGet SteamKit2 3.5.0 (services/steam-services) | https://github.com/SteamRE/SteamKit.git | `7c6e2f0309aa` (master) |
| depotdownloader | steam | both | git | GPL-2.0-only | downloads de depots/manifestos (estudo e possível uso) | https://github.com/SteamRE/DepotDownloader.git | `c553ef4d60c0` (DepotDownloader_3.4.0) |
| gamenative | steam | ref | git | GPL-3.0-only | só referência de arquitetura (Steam Services + runtime) | https://github.com/utkarshdalal/GameNative.git | `7e69209ae951` (master) |
| steam-arm | steam | ref | git | MIT | referência do fallback "cliente x86 via FEX" em ARMv8.0 | https://github.com/Scrumpper/Steam-ARM.git | `85cddd1757b6` (steam-arm-v3.1) |
| steam-client | steam | both | proprietary | Steam Subscriber Agreement (proprietário; nunca no Git) | cliente Steam completo, só quando uma função exigir | CDN da Valve (cliente ARM64 build 1776387948, de 15/04/2026, a última sem LSE) | `n/a` (1776387948) |
| aurora-store | store | both | git | GPL-3.0-only | fonte experimental da Loja quando a Play falhar | https://gitlab.com/AuroraOSS/AuroraStore.git | `ad3d349edce8` (4.8.4) |
| fdroidclient | store | both | git | GPL-3.0-or-later | referência do índice e dos repositórios F-Droid para a busca unificada da Loja | https://gitlab.com/fdroid/fdroidclient.git | `9dd8b2f94e03` (master) |
| switch-bootc | build | both | git | a confirmar | base proposta da imagem RhOS (Fedora 44 bootc/rpm-ostree, atualização atômica com rollback) | https://gitlab.com/l4t-community/gnu-linux/switch-bootc.git | `7bf32260a29d` (main) |
| l4s-debian | build | both | git | a confirmar | segunda opção de base (Debian trixie); traz virglrenderer com Venus no Vulkan do L4T | https://gitlab.com/l4t-community/gnu-linux/l4s-debian.git | `9d3b93c815fc` (testing) |
| vkd3d-proton-2.3.1 | steam | A2 | git | LGPL-2.1-or-later | DX12 -> Vulkan 1.1+ (caminho DX12 com o driver NVIDIA 1.2.131; docs/pesquisa/dx12.md) | https://github.com/HansKristian-Work/vkd3d-proton.git | `3ed3526332f5` (v2.3.1) |
| vulkan-extensionlayer | graphics | A2 | git | Apache-2.0 | emula synchronization2/shader_object/timeline_semaphore sobre o ICD Vulkan 1.2 da NVIDIA (validar no aparelho) | https://github.com/KhronosGroup/Vulkan-ExtensionLayer.git | `38ced57f063a` (vulkan-sdk-1.4.363.0) |
| ge-proton | steam | both | git | a confirmar (scripts do Proton + Wine LGPL-2.1 e componentes de terceiros) | Proton alternativo (x86_64, roda via Box64); comparar com o proton-arm64-a57 por medição | https://github.com/GloriousEggroll/proton-ge-custom.git | `e97db7ce5195` (GE-Proton11-12) |
| sdweak | build | ref | git | MIT | referência de tuning (Steam Deck); o que se aplica ao Tegra foi adotado no rhos-memory | https://github.com/Taskerer/SDWEAK.git | `67fa69cb8dee` (main) |
