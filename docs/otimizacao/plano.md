# Plano de otimização e melhoria: TODOS os componentes do RhOS

> Base: ADR 0001 (Fedora 44 bootc), ADR 0002 (kernel L4S 4.9, com linux-nx como experimental) e ADR 0003 (OC seguro).
> Cada linha é **uma mudança pequena, numa branch própria, com rollback**. Nenhum ganho é declarado sem medição de antes e depois no Switch OLED (`docs/benchmarks/`). Até lá, o efeito é **a medir**.
> Prioridade: **P0** cumpre as regras do projeto ou bloqueia algo · **P1** alto impacto em RAM, bateria, desempenho ou erros conhecidos · **P2** refinamento.
> Status: ✅ feito (código no repositório e testado fora do aparelho) · 🔧 em andamento · ⏳ planejado.
> "Origem da evidência" diz de onde veio a ideia (código ou config lido); não é promessa de resultado.

## 1. Energia, clocks e térmico

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `rhos-power` (nosso) | 4 perfis (Economia · **Nintendo**, o padrão · Equilibrado · Desempenho). Acima da fábrica, só o teto **validado no aparelho**, com teto absoluto no código (CPU 1581/1963, GPU 537,6/844,8, RAM 2133 MHz). Troca de teto pelo dock; `tegra_cpufreq/overclock=0`; travas térmica e de bateria (`rhos-power guard`) | `rhos-power status`; `power/*.txt` da coleta | **P0** | ✅ 32 testes com sysfs simulado |
| `oc-validate.sh` (nosso) | Validação de OC seguro degrau por degrau (stress-ng, glmark2, memtester), com margem de 1 degrau, aborto térmico e registro de degrau travado | relatório em `/var/lib/rhos/oc-validacao/` | **P0** | ✅ 11 testes com estresse simulado |
| `nvpmodel` do BSP/L4S | **Mascarar.** O perfil padrão do L4S no Mariko ("Console": CPU 1963 / GPU 844,8 MHz) está acima da fábrica (lido em `nvpmodel_t210b01.conf`) | `nvpmodel -q` deve falhar ou ficar inativo; `cpufreq` ≤ 1020 | **P0** | ⏳ na imagem |
| EMC (RAM) | OC de RAM só com validação (`oc-validate.sh emc` + memtester). Antes, a coleta precisa achar o controle de EMC no 4.9 (`EMC_CAP_FILE`) | `power/emc.txt` | P1 | 🔧 código pronto; falta o caminho no aparelho |
| Governor | `schedutil` para CPU (já é o padrão no L4S e no linux-nx); avaliar `wmark_active` / `pod_scaling` para a GPU | consumo da bateria em repouso e em jogo | P1 | ⏳ |
| Ventoinha / térmico | Curva própria dentro dos limites; ler as trips do DT | `thermal_zone*/temp`, ruído, throttling | P1 | ⏳ |
| GPU railgating | Conferir `/sys/devices/gpu.0/power/control=auto` e o atraso de railgate em repouso | consumo em repouso | P1 | ⏳ |
| Serviços ociosos | Desligar tudo que não é essencial; Android e Steam só sob demanda (Runtime Manager) | RAM e consumo em repouso | P1 | ⏳ |
| Brilho adaptativo | Usar o sensor de luz (`bh1730`, descrito no DT) | consumo com brilho fixo × adaptativo | P2 | ⏳ |

## 2. Kernel e boot

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `kernel-l4s-4.9` | **Backport de PSI** (13 patches, `kernel/patches/psi/`) + `rhos.config` (MGLRU por padrão, z3fold, BBR, fq_codel, BT BCM, hid-nintendo) + flags do A57; build reproduzível `kernel/build.sh` | `/proc/pressure`, `systemd-analyze` | P1 | ✅ **compila** (cruzado, GCC 13.3); ❓ boot no aparelho |
| `kernel-l4s-4.9` | Tirar drivers que o OLED não usa (menos módulos, boot mais rápido) | tamanho dos módulos, boot | P2 | ⏳ |
| `kernel-l4s-4.9` | Conferir se a correção de scanout do MithraUI (`tegra_dc_ext_set_windowattr` com INVERT_V) está no `fedora-dev`; se não estiver, portar como patch | tela cheia e na orientação certa com Wayland | P1 (erro nº 1) | ⏳ |
| `kernel-linux-nx` (B) | `rhos-nx.config`: **ntsync, sched_ext (scx_lavd), Kyber/BFQ, PSI, MGLRU, hid-nintendo, BBR, binder em Rust + binderfs**; build `kernel/build-nx.sh` | matriz de requisitos e testes no aparelho | P1 (trilha B) | ✅ **compila** (com Rust); ❓ boot no aparelho |
| `nvgpu-switchroot` | Confirmar qual nvgpu o L4S usa; manter casado com o BSP r32.7.6 | `dmesg` sem erros de ioctl ou ABI | **P0** (erro nº 1) | ⏳ |
| `l4s-platform-t210-nx` (DT) | Revisar painel, toque, ventoinha e Joy-Con do OLED | coleta `gpu`/`base` | P2 | ⏳ |
| `l4t-initramfs` | Compressão e conteúdo mínimos para o boot | tempo até a interface | P1 | ⏳ |
| `switch-uboot` | `bootdelay=0`, só o necessário para ler o ext4 do ostree | tempo até a interface | P2 | ⏳ |

## 3. Memória (4 GB) e OOM

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `rhos-memory` (nosso) | Dois modos comparáveis: **zram (lz4, do tamanho da RAM) + swapfile de transbordo** ou **zswap (lz4/zbud) + swapfile**; nunca os dois comprimindo ao mesmo tempo | `zramctl`, `/proc/swaps`, travadas, RAM livre | P1 | ✅ 18 testes com sysfs simulado |
| Swapfile | `/var/swap/rhos.swap`, **automático até 8 GiB** (sempre deixando 5 GiB livres no cartão); prioridade 10 no modo zram, 100 no modo zswap. ⚠️ desgaste do microSD | uso do swap no cartão | P1 | ✅ |
| zswap | lz4 + zbud, `max_pool_percent=25`; z3fold no fragmento do kernel | comparação com o zram | P1 | ✅ (modo opcional) |
| Swappiness | 100 no modo zram (o 4.9 aceita no máximo 100), 60 no zswap; `page-cluster` 0/3; `watermark_scale_factor=125` (o mesmo do L4S) | PSI/travadas | P1 | ✅ |
| Transparent HugePages | `madvise` (enabled e defrag): só para quem pede (JITs do Box64/FEX), sem inflar a RAM do resto | RAM e desempenho em jogo | P1 | ✅ |
| MGLRU | ligado + `min_ttl_ms=1000` (anti-thrashing; backport do L4S) | refaults | P1 | ✅ |
| systemd-oomd | Config + slices (`rhos-jogo`, `rhos-ui`, `rhos-android`). **Exige PSI**, que o L4S 4.9 não tem: ativado automaticamente quando houver | — | P1 | ✅ config; ⏳ backport de PSI |
| earlyoom | Só trilha A (sem PSI). Saiu da imagem B em 20/11/2026: o linux-nx tem PSI e o systemd-oomd cuida | testes de pressão | P1 | ✅ |
| Escrita suja | `dirty_background_bytes=16M`, `dirty_bytes=64M`: menos travadas ao gravar no microSD | latência de E/S | P1 | ✅ |
| Runtime Manager (`services/runtime-manager`, Rust) | Android e Steam sob demanda; freezer do cgroup v2; modo jogo (congela o Android, perfil de energia, restaura ao sair); perfil por jogo com travas de Vulkan | RAM em repouso com e sem Android | P1 | ✅ 16 testes; binário aarch64 de 517 KB testado no A57 emulado |

## 4. Gráficos e tela (erro nº 1)

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| `nvidia-l4t-bsp` r32.7.6 | Instalar só o necessário (sem amostras nem multimídia não usada); ICD Vulkan 1.2.131; remover o ICD nouveau do Mesa na trilha A2 (enumera um dispositivo morto) | tamanho da imagem; `vulkaninfo` | P1 | ⏳ |
| Xorg 1.20.14 (ABI 24) | Config mínima para o DSI 720p e o dock; vsync / anti-tearing | tearing, latência | P1 | ⏳ |
| Compositor da UI | Se Wayland/EGLStream: aplicar o adaptador de modo NVDC e a correção de orientação (MithraUI); se X11: `xrandr` dock/portátil como no `dock-hotplug` | coleta `gpu`; tela cheia e na orientação certa | **P0** (erro nº 1) | ⏳ |
| `gpu-bridge` | Só instalar se houver app/jogo armhf de 32 bits | RAM e tamanho | P2 | ⏳ |
| `mesa-l4s` (B) | Compilar só os drivers do GM20B (nouveau, NVK, zink, swrast); acompanhar os 47 patches do L4S | `vulkaninfo`, testes de jogo | P1 (B) | ✅ Mesa 26.2.6 + 47 patches compilada para A57 (`graphics/mesa/`), NVK carrega no A57 emulado; ❓ no aparelho |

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
| GPU do Android | P1 "modo exclusivo" com blobs NVIDIA (A2) ou P3 Mesa nouveau/NVK (B), ver `android-gpu.md`; P2 Venus (o l4s-debian tem Venus no Vulkan do L4T) | `getprop ro.hardware.egl`, FPS de app teste **a medir** | **P0** (erro nº 4) | 🔧 B: `rhos-waydroid-gpu` (GLES na GPU com a imagem oficial, render node do nouveau fixado); Vulkan no Android depende da Mesa NDK (pendência 2.4); A2: software explícito |
| ATL | Só para apps leves; medir RAM contra o Waydroid | RAM e tempo de abertura | P2 | ⏳ |

## 7. Steam (erro nº 3)

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| Cliente Steam | Fixar a build **1776387948** (sem LSE) e bloquear a autoatualização; só sobe quando uma função exigir | inicia sem SIGILL; RAM do cliente | **P0** | ⏳ |
| `lse-emu` | Só no processo do Steam (nunca global); **modo trap por padrão**; estresse de atômicos multithread (`tools/tests/lse-emu`) | teste 0002 no aparelho | P1 | ✅ trap 20/20 no A57 emulado; ⚠️ patch 10/20 com 4 threads (a confirmar no aparelho) |
| `box64` | Compilar com **`-DTEGRAX1=ON`** (perfil oficial: `-mcpu=cortex-a57+crypto`, dynarec ARM) — `tools/build-a57/box64.sh` | jogos de referência **a medir** | P1 | ✅ programa x86_64 com 4 threads deu resultado idêntico ao nativo no A57 emulado |
| `fex` | Compilar para A57; avaliar **thunks** (`BUILD_THUNKS`) para GL/Vulkan nativos; exige o kernel A2 | jogos de referência **a medir** | P1 | ⏳ build cruzado não feito (o FEX é compilado em máquina ARM64; fazer no CI ARM64 ou no aparelho) |
| `proton-arm64-a57` | Recompilar nós mesmos, de forma reproduzível (mesmas flags `-march=armv8-a -mtune=cortex-a57`), com varredura de LSE no CI | 0 instruções LSE; `wineboot` rc=0 | P1 | ⏳ |
| `dxvk-sarek` | `dxvk.conf` por jogo; cache de shaders persistente | stutter e FPS **a medir** | P1 | ⏳ |
| **DX12 (trilha A2)** | **VKD3D-Proton 2.3.1** (Vulkan 1.1+) + DXVK-Sarek no Proton, como o Switchdeck; camadas de extensão Khronos para lacunas do ICD 1.2 | `vulkaninfo` completo (descritores UpdateAfterBind), jogos DX12 leves | P1 | ✅ `rhos-proton-camadas` aplica VKD3D-Proton 2.3.1 + Sarek com SHA-256 e restauração bit a bit; ❓ jogos no aparelho |
| `dxvk` 3 / `vkd3d-proton` 3 (B) | DX12 "completo" com NVK 1.4 | `vulkaninfo`, jogos D3D12 | P1 (B) | ⏳ |
| **GE-Proton** (GE-Proton11-12) | Opção x86_64 via Box64 (o Switchdeck suporta); comparar com o Proton ARM64 recompilado para A57 | FPS e compatibilidade **a medir** | P2 | ⏳ |
| Ambiente Steam/Proton/Box64 | `services/steam-runtime/rhos-steam.env`: WOW64, fsync ligado, esync desligado, Box64 `default`+BIGBLOCK 3, cache de shaders, cliente em Big Picture com CEF enxuto | RAM do cliente; stutter | P1 | ✅ arquivo; ⏳ uso pelo Runtime |
| `steamkit2` / `depotdownloader` | Steam Services (`services/steam-services`, .NET 8 + SteamKit2 3.5.0): login por QR, sessão 0600, biblioteca com plataformas, decisão de Cloud com backup. **NativeAOT descartado** (SteamKit2/protobuf-net não são seguros para AOT); ReadyToRun no lugar | RAM e tempo de início do serviço | P1 | ✅ 18 testes; Cloud com envio e download (`cloud sincronizar`); ❓ login real |
| Steam Runtime (nosso) | Escolha automática da rota: nativo ARM64 → Box64/FEX → Proton | taxa de jogos que abrem | P1 | ⏳ |

## 8. Loja

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| App Center (`services/app-center`, Rust) | Busca unificada Play + F-Droid + Aurora mostrando a origem de cada app; índice F-Droid v2 em cache; descarta apps só x86 e acima do SDK do contêiner | tempo de busca; RAM | P1 | ✅ 15 testes; ponte Play/Aurora (intents `market://`) e instalação F-Droid com SHA-256 (`rhos-loja instalar`, `abrir`, `buscar-na-loja`) |
| `aurora-store` / `fdroidclient` | Instalar só quando a fonte for usada; Aurora marcada como experimental | — | P2 | ⏳ |

## 9. Imagem, build e diagnóstico

| Componente | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| Imagem RhOS (bootc) | Sem KDE nem anaconda: só a UI RhOS + serviços; `/var` limpo; validação `bootc container lint` | tamanho da imagem; RAM em repouso; boot | P1 | ⏳ |
| `fetch-sources.sh` | Fontes fixadas por commit e conferidas | — | P0 | ✅ testado |
| CI (`.github/workflows/testes.yml`) | A cada commit: scripts, shellcheck, Rust, .NET, LSE-Emu no A57 emulado, manifesto e licenças; semanal: Box64 e kernel | — | P1 | ✅ todos os passos rodados localmente |
| `collect-logs.sh` | Coleta só de leitura das 7 áreas, sem credenciais | roda no aparelho | **P0** | ✅ testado fora do aparelho |
| `l4s-pipeline` / `jet-factory` / `switch-bootc` | Só referência: o build do RhOS é próprio | — | — | referência |

## 10. Desempenho e melhorias gerais

| Item | Otimização / melhoria | Como medir | Prioridade | Status |
|---|---|---|---|---|
| E/S do microSD | `deadline` no 4.9 (camada de bloco antiga; Kyber/BFQ não existem nela); na trilha B, comparar `mq-deadline` × **Kyber** × **BFQ**; `read_ahead_kb=512`; zram sem readahead | tempo de carregamento de jogo; `iostat` | P1 | ✅ regra udev; ⏳ comparação na B |
| sched_ext (B) | `scx_lavd` (o escalonador citado pelo SDWEAK) ou `scx_bpfland` para jogos | frametime **a medir** | P2 (B) | 🔧 kernel com SCHED_CLASS_EXT |
| SDWEAK (referência) | Adotado o que serve ao Tegra: MGLRU 0x0007, zram 2x RAM, khugepaged quando THP=always. Fora: swappiness 150 e `defer+madvise` (exigem kernel novo) e ajustes de GPU AMD. `mitigations=off`: só opcional, nunca padrão (segurança) | — | P2 | ✅ |
| Rede | `fq_codel`, `tcp_fastopen`, BBR (`system/perf/60-rhos-rede.conf` + `kernel/rhos.config`) | velocidade de download da Steam | P1 | ✅ sysctl; ⏳ kernel |
| Logs | journald com limite de 64 MiB, compressão e sync a cada 5 min | escrita no cartão | P2 | ✅ |
| Prioridade de CPU/E/S | slices `rhos-jogo` (800) > `rhos-ui` (400) > `rhos-android` (100) | FPS e travadas com Android em segundo plano | P1 | ✅ units; ⏳ Runtime Manager |
| PSI no kernel | Backport do PSI (base: o do kernel LineageOS 4.9) para ativar o systemd-oomd e medir pressão | `/proc/pressure/*` | P1 | ⏳ |
| Modo jogo | Ao abrir um jogo: perfil Desempenho (se validado), slice `rhos-jogo` e congelamento do Android | FPS **a medir** | P1 | ⏳ |
| Cache de shaders | Cache persistente em `/var` para DXVK, Mesa e driver NVIDIA (`__GL_SHADER_DISK_CACHE`) | stutter na 2ª execução | P1 | ⏳ |
| Builds próprios | Nossos binários com `-mcpu=cortex-a57`, LTO; Box64 `TEGRAX1`; FEX para A57 | benchmarks por componente | P1 | ⏳ |
| ext4 do cartão | `noatime`/`lazytime`; `fstrim.timer` semanal | escrita e longevidade do cartão | P2 | ⏳ |
| Boot | `systemd-analyze critical-chain`; mascarar o que o RhOS não usa (PackageKit, ModemManager, abrt, cups etc.) | tempo até a interface | P1 | ⏳ |
| Timers em segundo plano | Atualizações e makecache só na tomada | consumo e travadas | P2 | ⏳ |
| Ociosidade da CPU | Conferir se os estados de cpuidle profundos estão ativos | consumo em repouso | P2 | ⏳ |
| Tela | vsync e anti-tearing; jogo em tela cheia sem composição | tearing e latência | P1 | ⏳ |
| RAM no jogo (steamwebhelper) | Com um jogo aberto, o navegador embutido da Steam (CEF, centenas de MB) não é necessário: o `rhos-runtime` congela/encerra o `steamwebhelper` ao abrir o jogo e o devolve ao sair (ideia do "gamemode" do Switchdeck, estudada; implementar no Rust junto do congelamento do Android) | RAM livre durante o jogo **a medir** | P1 | ⏳ |

## Ordem de execução proposta

1. **P0 de diagnóstico:** você roda o `collect-logs.sh` no RhOS 2.5.0 atual e me devolve o `.tar.gz`. Isso confirma ou derruba as hipóteses dos 4 erros.
2. **P0 de energia:** `rhos-power` + mascarar o `nvpmodel` do L4S (perfis fora das travas) + `oc-validate.sh` para liberar o OC seguro do seu chip.
3. **Kernel A2 + BSP casados** (erros nº 1 e nº 2) → primeira imagem RhOS bootc numa entrada Hekate separada.
4. **Steam** (cliente fixado, Box64 TEGRAX1, Proton A57) → **Android** (GPU) → **Memória/Runtime Manager** → resto do P1 → P2.
