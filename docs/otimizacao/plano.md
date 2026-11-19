# Plano de otimização e melhoria: TODOS os componentes do RhOS

> Base: ADR 0001 (Fedora 44 bootc) e ADR 0002 (kernel L4S 4.9, com linux-nx como experimental).
> Cada linha é **uma mudança pequena, numa branch própria, com rollback**. Nenhum ganho é declarado sem medição de antes e depois no Switch OLED (`docs/benchmarks/`). Até lá, o efeito é **a medir**.
> Prioridade: **P0** cumpre as regras do projeto ou bloqueia algo · **P1** alto impacto em RAM, bateria, desempenho ou erros conhecidos · **P2** refinamento.
> Status: ✅ feito (código no repositório e testado fora do aparelho) · 🔧 em andamento · ⏳ planejado.
> "Origem da evidência" diz de onde veio a ideia (código ou config lido); não é promessa de resultado.

## 1. Energia, clocks e térmico

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `rhos-power` (nosso) | Perfis Economia / Equilibrado / Desempenho com **tetos de fábrica como trava rígida** (CPU 1020, GPU 460,8/768); troca automática de teto pelo dock (`/sys/class/switch/dp/state`); força `tegra_cpufreq/overclock=0` | `rhos-power status`; `power/*.txt` da coleta | **P0** | ✅ 14 testes com sysfs simulado (`tools/tests/test-rhos-power.sh`) |
| `nvpmodel` do BSP/L4S | **Mascarar.** O perfil padrão do L4S no Mariko ("Console": CPU 1963 / GPU 844,8 MHz) está acima da fábrica (lido em `nvpmodel_t210b01.conf`) | `nvpmodel -q` deve falhar ou ficar inativo; `cpufreq` ≤ 1020 | **P0** | ⏳ na imagem |
| EMC (RAM) | Garantir ≤ 1600 MHz. Na trilha B, remover a OPP de 2133 MHz do DT | `power/emc.txt` | **P0** | 🔧 o `rhos-power` alerta; o limite ativo depende do caminho no 4.9 (a confirmar) |
| Governor | `schedutil` para CPU (já é o padrão no L4S e no linux-nx); avaliar `wmark_active` / `pod_scaling` para a GPU | consumo da bateria em repouso e em jogo | P1 | ⏳ |
| Ventoinha / térmico | Curva própria dentro dos limites; ler as trips do DT | `thermal_zone*/temp`, ruído, throttling | P1 | ⏳ |
| GPU railgating | Conferir `/sys/devices/gpu.0/power/control=auto` e o atraso de railgate em repouso | consumo em repouso | P1 | ⏳ |
| Serviços ociosos | Desligar tudo que não é essencial; Android e Steam só sob demanda (Runtime Manager) | RAM e consumo em repouso | P1 | ⏳ |
| Brilho adaptativo | Usar o sensor de luz (`bh1730`, descrito no DT) | consumo com brilho fixo × adaptativo | P2 | ⏳ |

## 2. Kernel e boot

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `kernel-l4s-4.9` | Fragmento `rhos.config` sobre o `tegra_linux_defconfig`: **ligar PSI** (desligado no L4S), manter MGLRU, zram lz4 + writeback; desligar opções de debug; tirar drivers que o OLED não usa (menos módulos, boot mais rápido) | `systemd-analyze`, `/proc/pressure`, tamanho dos módulos | P1 | ⏳ |
| `kernel-l4s-4.9` | Conferir se a correção de scanout do MithraUI (`tegra_dc_ext_set_windowattr` com INVERT_V) está no `fedora-dev`; se não estiver, portar como patch | tela cheia e na orientação certa com Wayland | P1 (erro nº 1) | ⏳ |
| `kernel-linux-nx` (B) | Ligar binder em Rust, ntsync, hid-nintendo, PSI e MGLRU; limitar a EMC a 1600 | matriz de requisitos e testes no aparelho | P1 (trilha B) | ⏳ |
| `nvgpu-switchroot` | Confirmar qual nvgpu o L4S usa; manter casado com o BSP r32.7.6 | `dmesg` sem erros de ioctl ou ABI | **P0** (erro nº 1) | ⏳ |
| `l4s-platform-t210-nx` (DT) | Revisar painel, toque, ventoinha e Joy-Con do OLED | coleta `gpu`/`base` | P2 | ⏳ |
| `l4t-initramfs` | Compressão e conteúdo mínimos para o boot | tempo até a interface | P1 | ⏳ |
| `switch-uboot` | `bootdelay=0`, só o necessário para ler o ext4 do ostree | tempo até a interface | P2 | ⏳ |

## 3. Memória (4 GB)

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| zram | Tamanho e algoritmo por medição. O L4S usa `vm.swappiness=100`, `watermark_scale_factor=125`, `page-cluster=0` e writeback periódico (lido em `switch-l4t-configs`) | `zramctl`, `/proc/pressure/memory`, travadas | P1 | ⏳ |
| MGLRU | Garantir `/sys/kernel/mm/lru_gen/enabled` ativo no boot | `lru_gen`, refaults | P1 | ⏳ |
| OOM | `systemd-oomd` (com PSI) ou earlyoom (o L4S usa `switch-earlyoom`): prioridades jogo > UI > Android ocioso | testes de pressão | P1 | ⏳ |
| Runtime Manager (nosso, Rust) | Iniciar Android e Steam sob demanda; **congelar com cgroup freezer v2** (backport presente no L4S 4.9) ao sair; encerrar depois de N minutos | RAM em repouso com e sem Android | P1 | ⏳ |

## 4. Gráficos e tela (erro nº 1)

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `nvidia-l4t-bsp` r32.7.6 | Instalar só o necessário (sem amostras nem multimídia não usada); ICD Vulkan 1.2.131; remover o ICD nouveau do Mesa na trilha A2 (enumera um dispositivo morto) | tamanho da imagem; `vulkaninfo` | P1 | ⏳ |
| Xorg 1.20.14 (ABI 24) | Config mínima para o DSI 720p e o dock; vsync / anti-tearing | tearing, latência | P1 | ⏳ |
| Compositor da UI | Se Wayland/EGLStream: aplicar o adaptador de modo NVDC e a correção de orientação (MithraUI); se X11: `xrandr` dock/portátil como no `dock-hotplug` | coleta `gpu`; tela cheia e na orientação certa | **P0** (erro nº 1) | ⏳ |
| `gpu-bridge` | Só instalar se houver app/jogo armhf de 32 bits | RAM e tamanho | P2 | ⏳ |
| `mesa-l4s` (B) | Compilar só os drivers do GM20B (nouveau, NVK, zink, swrast); acompanhar os 47 patches do L4S | `vulkaninfo`, testes de jogo | P1 (B) | ⏳ |

## 5. Entrada, áudio, rede, Bluetooth

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `joycond` | Config para o OLED (trilhos + BT); medir os despertares de CPU (wakeups) em repouso | `powertop`/wakeups; latência de entrada | P2 | ⏳ |
| PipeWire / WirePlumber | Quantum maior na bateria e menor em jogo; suspender nós ociosos; tirar módulos não usados; UCM `tegra-snd-t210r` do L4S | CPU do PipeWire em repouso; cortes de áudio | P1 | ⏳ |
| BlueZ 5.88 | Kernel A2 já traz `hci_uart` BCM: **remover o módulo RhOS de BT** depois de testado; plugins mínimos; reconexão após suspend; A2DP | coleta `bt`; pareamento e reconexão | **P0** (erro nº 2) | ⏳ |
| Firmware BCM4356A3 | NVRAM certo para o OLED (`brcmfmac4356A3-pcie.txt` do L4S) e `.hcd` de BT, com hash | `wifi-dmesg`, `bt-dmesg` | **P0** (erro nº 2) | ⏳ |
| NetworkManager / wpa_supplicant | `wifi.powersave` ligado (o L4S tem `wifi-powersave.conf`); comparar RAM com iwd | RAM; consumo com Wi-Fi ocioso | P2 | ⏳ |

## 6. Android (erro nº 4)

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| Waydroid | binderfs (A2 tem); start sob demanda e freezer ao sair; app direto em tela cheia sem launcher; imagem enxuta | tempo até abrir o app; RAM ociosa | P1 | ⏳ |
| GPU do Android | P1 "modo exclusivo" com blobs NVIDIA (A2) ou P3 Mesa nouveau/NVK (B), ver `android-gpu.md`; P2 Venus (o l4s-debian tem Venus no Vulkan do L4T) | `getprop ro.hardware.egl`, FPS de app teste **a medir** | **P0** (erro nº 4) | ⏳ |
| ATL | Só para apps leves; medir RAM contra o Waydroid | RAM e tempo de abertura | P2 | ⏳ |

## 7. Steam (erro nº 3)

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| Cliente Steam | Fixar a build **1776387948** (sem LSE) e bloquear a autoatualização; só sobe quando uma função exigir | inicia sem SIGILL; RAM do cliente | **P0** | ⏳ |
| `lse-emu` | Só no processo do Steam (nunca global); `LSE_EMU_PATCH=1`; teste de estresse de atômicos multithread antes de usar | `LSE_EMU_STATS`; teste próprio | P1 | ⏳ |
| `box64` | Compilar com **`-DTEGRAX1=ON`** (perfil oficial: `-mcpu=cortex-a57+crypto`, dynarec ARM) | jogos de referência **a medir** | P1 | ⏳ |
| `fex` | Compilar para A57; avaliar **thunks** (`BUILD_THUNKS`) para GL/Vulkan nativos; exige o kernel A2 | jogos de referência **a medir** | P1 | ⏳ |
| `proton-arm64-a57` | Recompilar nós mesmos, de forma reproduzível (mesmas flags `-march=armv8-a -mtune=cortex-a57`), com varredura de LSE no CI | 0 instruções LSE; `wineboot` rc=0 | P1 | ⏳ |
| `dxvk-sarek` | `dxvk.conf` por jogo; cache de shaders persistente | stutter e FPS **a medir** | P1 | ⏳ |
| `dxvk` 3 / `vkd3d-proton` (B) | Viabilidade com NVK 1.4 | `vulkaninfo`, jogos D3D12 | P2 (B) | ⏳ |
| `steamkit2` / `depotdownloader` | Steam Services em .NET com **NativeAOT** e trimming (menos RAM e boot rápido), rodando só sob demanda | RAM e tempo de início do serviço | P1 | ⏳ |
| Steam Runtime (nosso) | Escolha automática da rota: nativo ARM64 → Box64/FEX → Proton | taxa de jogos que abrem | P1 | ⏳ |

## 8. Loja

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| App Center (nosso) | Busca unificada Play + F-Droid + Aurora, com cache local do índice F-Droid (sem abrir o Android para buscar) | tempo de busca; RAM | P1 | ⏳ |
| `aurora-store` / `fdroidclient` | Instalar só quando a fonte for usada; Aurora marcada como experimental | — | P2 | ⏳ |

## 9. Imagem, build e diagnóstico

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| Imagem RhOS (bootc) | Sem KDE nem anaconda: só a UI RhOS + serviços; `/var` limpo; validação `bootc container lint` | tamanho da imagem; RAM em repouso; boot | P1 | ⏳ |
| `fetch-sources.sh` | Fontes fixadas por commit e conferidas | — | P0 | ✅ testado |
| `collect-logs.sh` | Coleta só de leitura das 7 áreas, sem credenciais | roda no aparelho | **P0** | ✅ testado fora do aparelho |
| `l4s-pipeline` / `jet-factory` / `switch-bootc` | Só referência: o build do RhOS é próprio | — | — | referência |

## Ordem de execução proposta

1. **P0 de diagnóstico:** você roda o `collect-logs.sh` no RhOS 2.5.0 atual e me devolve o `.tar.gz`. Isso confirma ou derruba as hipóteses dos 4 erros.
2. **P0 de regras:** `rhos-power` + mascarar o `nvpmodel` (sem overclock), na imagem nova.
3. **Kernel A2 + BSP casados** (erros nº 1 e nº 2) → primeira imagem RhOS bootc numa entrada Hekate separada.
4. **Steam** (cliente fixado, Box64 TEGRAX1, Proton A57) → **Android** (GPU) → **Memória/Runtime Manager** → resto do P1 → P2.
