# Kernel do RhOS: comparação das bases possíveis

> Pesquisa feita em 2026-11-19, numa sessão na nuvem **sem acesso ao código do RhOS nem ao aparelho**.
> Nenhum número de desempenho, RAM ou temperatura aparece aqui: tudo isso está marcado **a medir**.
> Os números deste documento são **contagens medidas nos próprios repositórios** (commits, opções de config, arquivos-fonte), com o commit exato de cada leitura.
>
> Legenda: ✅ **confirmado** (lido no código ou no defconfig) · 🟡 **hipótese ou dado de segunda mão** (resumo de busca, README de terceiros, inferência) · ❌ ausente · ❓ a medir no aparelho.

## 1. O que o RhOS usa hoje (confirmado)

A tela "Sobre" mostra `Kernel 4.9.141-g29d4f3430fe5`. O sufixo `g29d4f3430fe5` é um hash git, e eu o localizei:

| Item | Valor | Fonte |
|---|---|---|
| Repositório | `LineageOS/android_kernel_nvidia_kernel-nx` | `lineage.dependencies` do `LineageOS/android_device_nintendo_nx` (branch lineage-22.2) |
| Branch | `lineage-22.2` | `git branch -r --contains 29d4f3430fe5` → só `origin/lineage-22.2` ✅ |
| Commit | `29d4f3430fe56344fc2f178a7b3788bbdc76b3e6`, "input: joycon: prevent wakeup loop in suspend", commit de 2026-06-28 | ✅ |
| Situação | é a **ponta** da lineage-22.2, ou seja, o RhOS já está no kernel mais novo dessa linha | ✅ |
| `lineage-23.0` do kernel | parada desde 2025-05-19 (`00ef92f`) e **mais antiga** que a 22.2 | ✅ |
| defconfig | `tegra_android_defconfig` | `BoardConfig.mk` do nx ✅ |
| nvgpu | `LineageOS/android_kernel_nvidia_nvgpu` (lineage-22.2); o `.gitupstream` aponta `nv-tegra.nvidia.com/r/linux-nvgpu.git`, tag **`jetson_35.5`** | ✅ |
| Wi-Fi | `bcmdhd` (`CONFIG_BCMDHD=m`) + módulo externo `android_kernel_nvidia_cypress-fmac-upstream` | ✅ |

**Por que existem os "módulos RhOS: Bluetooth e binfmt_misc"** (confirmado pelo defconfig; a confirmar no código do RhOS):

- `tegra_android_defconfig` **não** tem `CONFIG_BINFMT_MISC` nem `CONFIG_BT_HCIUART_BCM`/`CONFIG_BT_BCM`. Só tem `CONFIG_BT_HCIUART_LL` (protocolo da TI), embora `drivers/bluetooth/hci_bcm.c`, `btbcm.c` e `fs/binfmt_misc.c` existam na árvore.
- O motivo é que, no Android, o Bluetooth é controlado em userspace pela pilha do Android (libbt-vendor da Broadcom falando direto com a UART). No Linux, o BlueZ precisa do `hci_uart` com protocolo BCM no kernel. Daí o módulo RhOS de Bluetooth. O `binfmt_misc` é necessário para Box64/FEX/Wine e o Android não usa.
- 🟡 Hipótese para o erro de Bluetooth: módulo compilado fora da árvore, contra um `.config` diferente, ou sem a ligação serdev/DT para `brcm,bcm43438-bt` → "Nenhum dispositivo". Verificar com `tools/` na Fase 2.

## 2. As três bases candidatas

Como o objetivo do RhOS é ser **um sistema próprio, não derivado do LineageOS**, comparo três bases de kernel:

| | **A1: o kernel atual** | **A2: L4S 4.9 ("Linux 4 Switch")** | **B: mainline `linux-nx`** |
|---|---|---|---|
| Repositório | `github.com/LineageOS/android_kernel_nvidia_kernel-nx` | `gitlab.com/l4t-community/kernel/l4t-kernel-4.9` | `gitlab.com/l4t-community/kernel/linux-nx` |
| Branch / commit lido | `lineage-22.2` @ `29d4f3430fe5` | `fedora-dev` @ `8698702252c4` (2026-11-11) | `nx/v7.4` @ `07e0c419b9f5` (2026-11-07) |
| Versão | 4.9.141 | 4.9 (L4T) com backports | 7.4 (mainline `torvalds/linux` está em 7.4-rc3) |
| Feito para | Android (LineageOS) | Fedora 44 / Ubuntu no Switch | Fedora no Switch (pacote `nx-mainline-meta`) |
| GPU | nvgpu proprietário (árvore r35.5) + `tegra_dc` | nvgpu + `tegra_dc` + `tegra-udrm` | **nouveau** (aberto) + `tegra-drm` |
| Userspace gráfico | blobs NVIDIA Shield (Android) | **NVIDIA L4T BSP r32.7.6** (spec `l4s-bsp-32.7.6.spec`) ✅ | **Mesa 26.2.6 + 47 patches para Tegra/Maxwell** (spec `fedora-copr/mesa`) ✅ |
| Licença | GPL-2.0 | GPL-2.0 | GPL-2.0 |

## 3. Matriz de requisitos (lida dos defconfigs e do código)

Arquivos lidos: `arch/arm64/configs/tegra_android_defconfig` (A1), `tegra_linux_defconfig` (A2) e `nintendo_switch_defconfig` (B). Linhas com "código" foram verificadas pela presença do arquivo-fonte ou do syscall na árvore.

| # | Requisito | Quem depende | A1 (atual) | A2 (L4S 4.9) | B (linux-nx 7.4) |
|---|---|---|---|---|---|
| 1 | `binder` | Android no contêiner | ✅ `ANDROID_BINDER_IPC=y` | ✅ `=y` | ❌ no defconfig. No mainline 7.4 só existe `ANDROID_BINDER_IPC_RUST` (exige `CONFIG_RUST`) ✅ lido no `drivers/android/Kconfig` |
| 2 | `binderfs` | Waydroid | ❌ (`binderfs.c` não existe) | ❌ **corrigido em 2026-11-19:** o defconfig cita `ANDROID_BINDERFS=y`, mas a opção não existe no Kconfig do L4S (verificado ao compilar). O Waydroid usa os nós clássicos `binder,hwbinder,vndbinder` | ❌ desligado (depende do item 1) |
| 3 | `ashmem` / `memfd` | Android | ✅ ashmem + memfd | ✅ ashmem | 🟡 memfd (ashmem saiu do mainline) |
| 4 | cgroup freezer | Runtime Manager | ✅ v1 | ✅ v1 + **freezer v2 (backport)** | ✅ |
| 5 | overlayfs, veth, bridge, netfilter | contêiner | ✅ | ✅ (veth=m) | ✅ |
| 6 | `binfmt_misc` | Box64/FEX/Wine | ❌ (módulo RhOS) | ✅ `=y` | ✅ `=y` |
| 7 | `futex_waitv` (fsync) | Wine/Proton | ❌ 0 ocorrências | ✅ backport "futex: backport vectored waits for fsync" (2026-06-16) | ✅ upstream |
| 8 | `ntsync` | Wine ≥ 10 / Proton 11 | ❌ | ❌ (`drivers/misc/ntsync.c` não existe) | 🟡 código existe no mainline, **desligado** no defconfig |
| 9 | `openat2` | FEX | ❌ | ✅ syscall 437 | ✅ |
| 10 | VA de 48 bits | FEX | ❌ 39 bits (padrão do 4.9) | ✅ `ARM64_VA_BITS_48=y` | 🟡 padrão do mainline (confirmar no `.config`) |
| 11 | Emulação de `MRS` em EL0 (CPUID) | FEX, Proton ARM64 | ❌ `emulate_mrs` ausente | ✅ backport | ✅ upstream |
| 12 | MGLRU | memória de 4 GB | ❌ | ✅ `LRU_GEN=y` (backport experimental) | 🟡 existe no mainline, desligado no defconfig |
| 13 | PSI | Runtime Manager e OOM | ✅ | ❌ no original; ✅ **com o backport do RhOS** (`kernel/patches/psi/`, compilado em 2026-11-19) | ❌ desligado |
| 14 | zram | memória | ✅ (lz4) | ✅ + writeback | ✅ lz4 + zstd + writeback |
| 15 | Joy-Con nos trilhos (`joycon-serdev`) | entrada | ✅ | ✅ | ✅ |
| 16 | Joy-Con/Pro por Bluetooth (`hid-nintendo`) | entrada BT | ✅ | ✅ | ❌ desligado no defconfig (fácil de ligar) |
| 17 | BT por UART, protocolo BCM | BlueZ | ❌ (módulo RhOS) | ✅ `BT_HCIUART_BCM=y` | ✅ `=y`. DT: `brcm,bcm43438-bt` |
| 18 | Wi-Fi do OLED (BCM4356A3 por PCIe) | rede | ✅ bcmdhd / cypress-fmac | ✅ brcmfmac PCIe | ✅ brcmfmac PCIe. DT: `brcm,bcm4356-fmac` |
| 19 | DTS do OLED (`fric`/`aula`) | tudo | ✅ | ✅ | ✅ `tegra210b01-fric.dts` |
| 20 | Reclock / devfreq da GPU | perfis de energia | ✅ nvgpu | ✅ nvgpu | ✅ devfreq do nouveau (gk20a/gm20b), patches de 2025-2026 |
| 21 | EMC / RAM com escala dinâmica | energia | ✅ | ✅ | 🟡 "Scale the Tegra210B01 EMC with ACTMON" (2026-11-05) |
| 22 | Suspend (SC7) | aba Energia | ✅ (usado pelo Android) | 🟡 o MithraUI afirma que "sobrevive a suspend/resume" | ❓ nenhum commit afirma suspend completo no OLED |
| 23 | Saída para o dock (DP) | dock | ✅ | ✅ | 🟡 "enable DisplayPort for the docked Mariko output" (2026-11-05), recente |
| 24 | Vulkan exposto | DXVK/VKD3D | 🟡 blobs Shield (versão a medir) | ✅ **1.2.131** (ICD NVIDIA do BSP r32.7.6, segundo o `Containerfile` do `switch-bootc`) | ✅ o código do NVK retorna **1.4** para GPU SoC Maxwell, mas `nvk_is_conformant()` diz "Tegra is not currently supported" |

**Contagem** (itens 1 a 24; ✅ vale 1, 🟡 vale ½):

| | ✅ | 🟡 | ❌/❓ | Pontuação |
|---|---|---|---|---|
| A1 (atual) | 14 | 1 | 9 | **14,5 / 24** |
| A2 (L4S 4.9) | 20 | 1 | 3 | **20,5 / 24** (antes da correção do binderfs: 21,5) |
| B (linux-nx) | 13 | 6 | 5 | **16 / 24** |

\* No B, quatro itens existem no código mas estão desligados no defconfig: ntsync, MGLRU, PSI e hid-nintendo. Ligá-los é mudança de config, não porte, e levaria o B a **19/24**. Ligar o binder em Rust (exige toolchain Rust no build) cobriria os itens 1 e 2 e levaria a **21/24**, quase empatando com o A2. A pontuação mede **cobertura de requisitos**, não qualidade nem desempenho, e cada item pesa igual. Os pesos reais dependem das prioridades que você definir.

### Atualização de 2026-11-19, depois do trabalho do RhOS nos dois kernels

- **A2 + PSI do RhOS** (`kernel/patches/psi/`, compilado): o item 13 passa a ✅ → **21,5/24**. Faltam binderfs e ntsync.
- **B + `rhos-nx.config`** (compilado duas vezes): binder em Rust **com binderfs** (itens 1 e 2 ✅), memfd (3 ✅), ntsync (8 ✅), MGLRU (12 ✅), PSI (13 ✅), hid-nintendo (16 ✅) → **21,5/24**. Pendentes: VA de 52 bits configurada (no A57 o kernel cai para 48 bits em tempo de execução, 🟡 a confirmar), EMC/ACTMON e DP recentes (🟡) e suspend no OLED (❓).
- **Empate em cobertura.** A diferença agora é **maturidade**: suspend, dock e energia no A2 são usados há anos; na B, ainda nada foi testado no aparelho.

## 4. Atividade dos projetos (medida em 2026-11-19)

| Medida | A1 | A2 | B |
|---|---|---|---|
| Último commit da branch | 2026-06-28 | 2026-11-11 | 2026-11-07 |
| Commits nos últimos 12 meses | **2** (clone raso de 400) | **≥ 48** (clone raso de 300) | **217** commits Switch/Tegra (autores azkali, Aaron Kling, CTCaer) |
| Commits específicos do Switch na branch desde 2025-01 | n/d | n/d | 271, dos quais 75 sobre Mariko/B01/OLED, 52 sobre EMC/devfreq/DVFS, 28 sobre DP/HDMI/dock, 23 sobre nouveau/GM20B, 16 sobre Bluetooth, 11 sobre Wi-Fi e 10 sobre suspend/resume |
| Commits dos mantenedores do Switch por mês (B) | | | 2025-04: 29 · 2025-05: 29 · 2025-07: 12 · 2025-08: 14 · 2025-10: 13 · 2026-07: 9 · 2026-08: 7 · **2026-11: 109** |

Leitura: o **A1 está praticamente parado**. O LineageOS mantém o kernel só para o Android. **A2 e B são mantidos pelo mesmo grupo (l4t-community / Azkali)**, e o B concentrou a atividade em novembro de 2026.

## 5. Gráficos: kernel × userspace (a primeira suspeita do erro de GPU)

- ✅ **A1, achado importante:** o nvgpu do LineageOS 22.2 segue a árvore NVIDIA `jetson_35.5` (r35), feita para os blobs do Android (Shield). Se o RhOS usa **userspace Linux L4T r32.x** (EGL/GLES/Vulkan) sobre esse kernel, kernel e userspace são de **gerações diferentes** do driver. 🟡 Hipótese nº 1 para o erro de GPU/tela: ABI de ioctl do nvgpu/nvmap/tegra_dc diferente da que a `libnvrm*`/`libnvidia-eglcore` do r32 espera. Confirmar com o `dmesg` e o `strace` da Fase 2.
- ✅ **A2:** kernel e userspace casados pelo mesmo mantenedor (BSP r32.7.6, a última versão do L4T para T210, e kernel 4.9 da mesma equipe). O servidor gráfico padrão do L4S é **X11** (`display-server.conf: DisplayServer=x11`).
- ✅ **Wayland no BSP 32.7.6** (MithraUI, teste em hardware de 2026-10-18): com EGLDevice/EGLStream, a imagem sai **cortada em 720×720 e invertida**. A causa está documentada: `nvdcGetMode` e `nvdcQueryModeDB` reportam o modo com orientação diferente, e o `tegra_dc_ext_set_windowattr()` descarta o `INVERT_V` do produtor. A correção no kernel (composição das transformações) foi **confirmada no hardware**. 🟡 Se a interface do RhOS usa Wayland/EGLStream, esse bug é o candidato nº 2 ao erro de tela. Fonte: `gitlab.com/l4t-community/mithraui`, `docs/tegra-wayland-scanout.md` @ `583ffb4c4b82`.
- ✅ **B:** pilha aberta (nouveau + tegra-drm + Mesa). Tem GBM/dma-buf/render node padrão, que é o que Waydroid, Wayland e Proton esperam. Vulkan do NVK: 1.4 anunciado, **não conformante** no Tegra.

**O que DXVK/VKD3D exigem (confirmado nos READMEs e wikis oficiais):**

| Camada | Exige | A1/A2 (Vulkan 1.2.131 NVIDIA) | B (NVK 1.4 anunciado) |
|---|---|---|---|
| DXVK 3.x (v3.1.1) | Vulkan **1.4** + Wine 10.1 | ❌ | 🟡 possível, a medir |
| DXVK 1.10.3 / **DXVK-Sarek** v1.14.1 | Vulkan **1.1/1.2** | ✅ (é o que o Switchdeck usa) | ✅ |
| VKD3D-Proton (D3D12) v3.1 | Vulkan **1.3** | ❌ sem D3D12 | 🟡 possível, a medir |

## 6. Limites de fábrica (regra nº 2), sem overclock

| Item | Teto do RhOS | O que achei | Status |
|---|---|---|---|
| CPU | 1020 MHz | O DT do B tem `nvidia,dfll-max-freq-khz = <1683000>` **comentado**. O teto precisa vir de cpufreq/política do RhOS, não do DT | ❓ conferir `scaling_max_freq` |
| GPU | 460,8 MHz portátil / 768 MHz dock | A2/A1: nvgpu + devfreq; B: devfreq do nouveau | ❓ conferir `/sys/class/devfreq/*gpu*/max_freq` |
| RAM (EMC) | **1600 MHz** | A tabela OPP do B01 no linux-nx lista até **2133 MHz** (`opp-2133000000`, provavelmente EMC). 🟡 **Acima do valor de fábrica**: o RhOS precisa **limitar a 1600 MHz** em qualquer opção | ❓ conferir `/sys/kernel/debug/clk/emc/clk_rate` |

> O ramo `extreme-oc/fedora-dev` do L4S tem OC. **Não usar** (regra nº 2).

## 7. Esforço e riscos de cada opção

| | A1 (ficar) | A2 (trocar para L4S 4.9) | B (mainline linux-nx) |
|---|---|---|---|
| Ganha | nada de novo; já é a ponta da linha | binfmt_misc, BT BCM e hid-nintendo **nativos** (os 2 módulos RhOS deixam de existir); futex_waitv, openat2, VA 48, MRS (FEX e Proton ARM64 completos); MGLRU; freezer v2; kernel e BSP casados | pilha aberta; Vulkan 1.4 (DXVK 3, VKD3D/D3D12); GBM/dma-buf padrão (**caminho natural para GPU no Waydroid**); ntsync; kernel mantido upstream |
| Perde | — | PSI (religar ou portar); bcmdhd → brcmfmac (exige firmware/NVRAM certos) | maturidade: suspend no OLED não confirmado; DP muito recente; binder só em Rust; desempenho do nouveau/NVK **a medir** (os mantenedores do DXVK dizem que o NVK "não está no nível do driver proprietário"); Vulkan não conformante no Tegra |
| Joy-Con | ✅ | ✅ | ✅ (serdev); hid-nintendo precisa ser ligado |
| Esforço | baixo, mas o erro de GPU fica | **médio**: trocar kernel + nvgpu + BSP, refazer módulos, testar BT/Wi-Fi/suspend | **alto**: kernel + Mesa + Rust binder + validação completa de energia/suspend/dock; pilha gráfica nova |
| Reversível? | — | sim: entrada separada no Hekate, no próprio microSD | sim: idem |

## 8. Recomendação (para você aprovar; **nada foi migrado**)

**Recomendo trabalhar em duas trilhas, sem abandonar a atual de uma vez:**

1. **Trilha principal: A2 (L4S 4.9 `fedora-dev` + BSP r32.7.6), base do RhOS 2.5.x/2.6.** Tem a maior cobertura medida sem mudanças (20,5/24, já com a correção do binderfs), elimina os dois módulos próprios, traz o que Proton/FEX exigem e casa kernel e userspace gráfico. Isso ataca diretamente a hipótese nº 1 do erro de GPU.
2. **Trilha experimental: B (linux-nx 7.4 + Mesa NVK) como uma segunda entrada no Hekate,** para medir suspend, dock, desempenho e Waydroid com GPU. Se ela amadurecer, o RhOS 3.0 migra.
3. Não ficar em A1: ele está parado (2 commits em 12 meses), foi feito para Android e é a origem provável dos erros de GPU e Bluetooth.

**Riscos da recomendação:**
- A2 continua no Vulkan 1.2: sem D3D12 (VKD3D) e sem DXVK 3.x. Jogos DX12 só na trilha B.
- A2 é mantido praticamente por uma pessoa: 43 dos 48 commits dos últimos 12 meses são de Azkali (com variações do nome). Há risco de abandono.
- A GPU dentro do Android segue difícil em A2 (ver `android-gpu.md`).
- Os backports do A2 são extensos (nova API de mount, pidfd, cgroup v2) e recentes (nov/2026), com risco de regressões. Exigem testes no aparelho.
- O B pode nunca chegar a ter suspend e energia equivalentes aos do nvgpu no OLED.

## 9. Fontes (acessadas em 2026-11-19)

Lidas diretamente (código, configs, commits):
- LineageOS kernel nx: https://github.com/LineageOS/android_kernel_nvidia_kernel-nx (branch lineage-22.2, `29d4f3430fe5`)
- LineageOS device nx: https://github.com/LineageOS/android_device_nintendo_nx (`BoardConfig.mk`, `lineage.dependencies`)
- LineageOS nvgpu: https://github.com/LineageOS/android_kernel_nvidia_nvgpu (`.gitupstream` → `jetson_35.5`)
- L4S kernel 4.9: https://gitlab.com/l4t-community/kernel/l4t-kernel-4.9 (branch fedora-dev, `8698702252c4`)
- linux-nx mainline: https://gitlab.com/l4t-community/kernel/linux-nx (branch nx/v7.4, `07e0c419b9f5`)
- BSP L4S: https://gitlab.com/l4t-community/gnu-linux/fedora-copr/l4s-bsp (`l4s-bsp-32.7.6.spec`, `display-server.conf`)
- Mesa L4S: https://gitlab.com/l4t-community/gnu-linux/fedora-copr/mesa (`mesa.spec`: 26.2.6 + 47 patches)
- MithraUI (scanout Wayland): https://gitlab.com/l4t-community/mithraui (`docs/tegra-wayland-scanout.md`)
- switch-bootc (ICD Vulkan 1.2.131, Xorg 1.20.14 fixado): https://gitlab.com/l4t-community/gnu-linux/switch-bootc @ `7bf32260a29d`
- Mainline: https://github.com/torvalds/linux (7.4-rc3: `drivers/android/Kconfig`, nouveau `gk20a_devfreq.c`, `drivers/misc/ntsync.c`)
- NVK (fork 26.2.4): https://github.com/danfromtico/mesa-switch, `src/nouveau/vulkan/nvk_physical_device.c`
- DXVK, requisitos: https://github.com/doitsujin/dxvk/wiki/Driver-support
- DXVK-Sarek: https://github.com/pythonlover02/DXVK-Sarek
- VKD3D-Proton: https://github.com/HansKristian-Work/vkd3d-proton

Lidas só pelo resumo da busca (🟡; o domínio está bloqueado nesta sessão):
- Azkali, "Fedora 44 on the Nintendo Switch: the L4S kernel backports": https://azka.li/l4s-switch/
- mesa-dev, "Tegra and Vulkan 1.3 Inquiry" (jul/2026): http://www.mail-archive.com/mesa-dev@lists.freedesktop.org/msg225194.html
- Aaron Kling, "drm/nouveau: Support devfreq for Tegra": https://lkml.org/lkml/2025/8/31/439
- NVIDIA, versões de Vulkan por release do L4T: https://developer.nvidia.com/embedded/vulkan e https://forums.developer.nvidia.com/t/announcing-jetpack-4-6-1-release-with-l4t-32-7-1/205680
- Wiki do Switchroot, Android 14/15: https://wiki.switchroot.org/wiki/android/android-14-15

Para ler essas fontes por completo, os domínios `azka.li`, `wiki.switchroot.org`, `lkml.org`, `lore.kernel.org`, `www.mail-archive.com`, `developer.nvidia.com`, `docs.waydro.id` e `gitlab.freedesktop.org` precisam ser liberados na rede do ambiente.
