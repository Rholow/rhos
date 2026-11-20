# Changelog

Formato baseado em [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/). Versões: 2.5.x para correções, 2.6.0 quando Steam e APK estiverem estáveis.

## [Não lançado]

### 1º boot no Switch (20/11/2026): tela preta, Wi-Fi travado e primeira inicialização
Leitura do journal copiado do cartão (só leitura, `debugfs`): o sistema subiu (2 boots), mas:
- **Corrigido (tela preta):** `rhos-memory` (After=local-fs, Before=swap.target) fazia ciclo com o `tmp.mount`; o systemd apagou o `tmp.mount`, o `/tmp` ficou só leitura e o cage sai sem conseguir criar `/tmp/.X11-unix` (Xwayland). Agora `Before=sysinit.target`; a sessão exige o `/tmp` montado e o novo `rhos-cage` tenta o renderizador por software (pixman) depois de 2 quedas rápidas, com log detalhado.
- **Corrigido (Wi-Fi):** o `clm_blob` da Cypress (linux-firmware) trava o firmware 7.35 do BCM4356 (clmload -52, "Firmware has halted"); sai da imagem. Patch do Bluetooth e `regulatory.db` no initramfs (BT e cfg80211 são internos).
- **Corrigido (logs):** journal gravado a cada 20 s (era 5 min: tudo depois de ~50 s se perdeu); coleta em `rhos/logs` aos 45 s, 3 min e 10 min, e quando a sessão desiste (9 coletas guardadas); pstore na coleta; `sync` antes de apagar o `rhos/wifi.conf` (o perfil importado ficou com 0 bytes).
- **Adicionado (rhos-ui):** primeira inicialização pedida pelo dono: boas-vindas → escolher o Wi-Fi (lista do NetworkManager, teclado na tela por controle, toque ou teclado USB/BT) → "Atualizando o sistema" com o andamento do `rhos preparar`; só então as abas. Polkit para o usuário rhos no NetworkManager e no start do `rhos-preparar`. X e + do Joy-Con mapeados. 29 testes; `rhos-ui --captura` gera `primeiro-*.png`.

### Adicionado (19/11/2026, PC local: primeira versão da trilha B)
- **`ui/` (rhos-ui, Rust):** interface console como cliente Wayland em tela cheia sob o cage, visual "Linha" da 2.x; controle direto do evdev (mapeamento do joycon-serdev conferido), toque, teclado no PC; redesenho só com entrada ou relógio; `--captura` gera PNG das abas. 15 testes.
- **`image/`:** imagem bootc Fedora 44 aarch64 da trilha B (kernel linux-nx 7.4 do RhOS, Mesa NVK, firmware, serviços, sessão console, polkit para perfil de energia e Android), cadeia de boot do OLED (U-Boot com sysboot/booti/ext4, `boot.txt` derivado do l4s-pipeline, entrada `RhOS-B.ini`), montagem do microSD (`sd.sh`) e gravação no Windows com conferência por SHA-256 (`gravar-cartao.ps1`).
- **Kernel B:** Joy-Con direito no trilho do OLED (patch 0002 do DT), EROFS + fs-verity (composefs), versão estável `7.4.0-rc1-rhos-nx`.
- `legado/`: código do RhOS 2.6.0 do PC (branch `importa/rhos-2.5.0`).
- `docs/revisao-pc-2026-11-19.md`: revisão completa no PC (o que rodou, bugs, pendências).

### Corrigido (19/11/2026)
- `rhos-runtime`: o freezer não congelava o Android (o LXC põe o contêiner em `lxc.payload.waydroid`); agora pelo D-Bus do Waydroid.
- `rhos-waydroid-gpu`: as propriedades de GPU nunca chegavam ao Android (o Waydroid só as aplica no init/upgrade); agora `waydroid upgrade --offline` quando mudam.
- `rhos-steam`: PICS com o token de cada licença e em lotes de 200 (jogos sumiam da biblioteca).
- `rhos-steam-cliente`: zips da Valve com separador `\` e modo 0666 (arquivos com `\` no nome, nada executável, tudo gravável por outros).
- Manifesto: `ge-proton` no commit, não no objeto da tag; hashes do BSP r32.7.6 e do NDK r27d.
- Mesa: layout do Fedora (lib64 + libglvnd); `kernel/build-nx.sh`: série de patches a partir do commit fixado; 194 scripts sem permissão de execução; coleta com EMC/Joy-Con/cgroup da trilha B.

### Adicionado
- Pesquisa de kernel, Steam ARM64 no A57, GPU no Android, componentes-base e base do sistema (`docs/pesquisa/`).
- ADR 0001 (base Fedora 44 bootc) e ADR 0002 (kernel L4S 4.9 + linux-nx experimental).
- `manifest/components.yaml` com as fontes-base fixadas por commit e `tools/fetch-sources.sh`.
- `system/power/rhos-power` v1: perfis com os tetos de fábrica como trava; troca de teto da GPU pelo dock.
- `tools/collect-logs.sh`: coleta de diagnóstico só leitura para os 4 erros conhecidos.
- `docs/otimizacao/plano.md`: plano de otimização de todos os componentes.
- ADR 0003: OC seguro em CPU, GPU e RAM (revisa a regra nº 2).
- `rhos-power` v2: perfis Economia/Nintendo/Equilibrado/Desempenho, teto validado + teto absoluto, travas térmica e de bateria (`rhos-power guard`).
- `tools/oc-validate.sh`: validação de OC seguro degrau por degrau no aparelho.
- `system/memory/rhos-memory`: zram ou zswap, swapfile, swappiness, THP madvise, MGLRU, escrita suja, systemd-oomd (com PSI) ou earlyoom (sem PSI); slices de prioridade.
- `system/perf/`: escalonador de E/S do microSD, rede (fq_codel/BBR), journald enxuto.
- `kernel/rhos.config`: fragmento de config (MGLRU por padrão, z3fold, BBR, PSI [depende de backport]).

- **Kernel RhOS (A2):** backport de PSI para o L4S 4.9 (`kernel/patches/psi/`, 13 patches, 4 adaptados ao L4S), `kernel/build.sh` reproduzível (árvore mesclada fixada por commit). Compila por compilação cruzada; **não bootado ainda**.
- **Kernel RhOS-nx (trilha B):** `kernel/rhos-nx.config` (ntsync, sched_ext, Kyber/BFQ, PSI, MGLRU, hid-nintendo, BBR) e `kernel/build-nx.sh`.
- DX12: `docs/pesquisa/dx12.md` (VKD3D-Proton 2.3.1 no driver NVIDIA; VKD3D 3.x na trilha B).
- `services/steam-runtime/rhos-steam.env`: ambiente Proton/Box64/Steam afinado para o Switch.
- zram passa a 2x a RAM; MGLRU com todos os componentes; khugepaged afinado com THP=always.

- **Kernel trilha B com binder em Rust + binderfs** (`CONFIG_RUST`, rustc 1.97, bindgen 0.73.2): compila; tem tudo que o Waydroid exige no kernel.
- `services/runtime-manager` (`rhos-runtime`, Rust): Android/Steam sob demanda, freezer, modo jogo, perfil por jogo (Proton, DXVK, VKD3D, energia) com travas de Vulkan. 16 testes.
- `services/app-center` (`rhos-loja`, Rust): busca unificada Play/F-Droid/Aurora com origem de cada app e índice F-Droid v2. 7 testes.
- `services/steam-services` (`rhos-steam`, .NET 8 + SteamKit2 3.5.0): login por QR, sessão 0600, biblioteca com plataformas, Cloud com detecção de conflito e backup. 10 testes.
- `tools/build-a57/box64.sh` + `tools/tests/test-box64.sh`: Box64 TEGRAX1 rodando x86_64 num Cortex-A57 emulado.
- `tools/tests/test-lse-emu.sh` + `tools/device/teste-lse-emu.sh` (teste 0002 no aparelho).
- CI no GitHub (`.github/workflows/testes.yml`).

- **Proton para o A57:** `services/steam-runtime/rhos-proton-camadas` baixa (com SHA-256) e aplica VKD3D-Proton 2.3.1 e DXVK-Sarek 1.14.1 no Proton, com backup e restauração bit a bit; correção de vértices opcional. O `rhos-runtime` aplica as camadas do perfil antes de abrir o jogo.
- `tools/build-a57/verificar-lse.sh` (acha LSE sem guarda em ELF e PE arm64) e `tools/build-a57/proton-a57.sh` (recompilação do Proton 11 ARM64 para A57, em host ARM64). O Proton A57 publicado foi verificado: 849 binários, 0 LSE sem guarda.
- **Loja:** ponte com Play Store e Aurora dentro do Android (abrir e buscar por intent `market://`), instalação do F-Droid com SHA-256 conferido, lista de apps instalados (`rhos-loja instalar|abrir|buscar-na-loja|instalados`).
- **Steam Cloud:** `rhos-steam cloud sincronizar <appid> <pasta> [--permitir-envio]` baixa e envia saves pelo serviço Cloud do SteamKit2, com backup antes de sobrescrever e parada em conflito (saída 4).
- **Trilha B:** Mesa 26.2.6 + 47 patches do L4S com NVK, compilada para o A57 (`graphics/mesa/`); `android/waydroid/rhos-waydroid-gpu` põe o Android na GPU (nouveau) e deixa o software explícito na trilha principal. O `rhos-runtime` chama ele antes de subir o Waydroid.
- `docs/auditoria-componentes.md` (hardware → driver → firmware → userspace, nas duas trilhas) e `docs/pendente-pc-local.md` (o que precisa do PC ou do aparelho).
- CI: testes das camadas do Proton e da GPU do Waydroid; shellcheck dos scripts novos.
- ADR 0004: a trilha B (linux-nx + nouveau/Mesa) vira o RhOS principal; a A fica como entrada de compatibilidade.
- `rhos-power` e `oc-validate.sh` também na trilha B, com o mesmo teto (GPU do nouveau, RAM pelo debugfs do tegra210-emc, dock pelo conector DP).
- `rhos-runtime` liga o ntsync sozinho quando o kernel tem `/dev/ntsync`.
- `docs/revisao-geral.md`: tudo o que foi pedido desde o início × estado atual.
- `docs/pesquisa/video.md`: plano de vídeo (YouTube) na trilha B: software agora, NVDEC por hardware com o FFmpeg nvtegra portado para a UAPI do TegraDRM.
- `firmware/rhos-firmware-b.sh`: firmware da trilha B (Bluetooth, Wi-Fi com NVRAM do OLED, USB do Mariko, GPU GM20B, VIC, NVDEC) de fontes fixadas, com SHA-256; 21 arquivos conferidos.
- `system/platform/rhos-plataforma`: detecta no boot a trilha, a versão de Vulkan da GPU real e o ntsync (`/run/rhos/plataforma.toml`); `90-rhos-nvk.conf` liga o NVK no Tegra.
- `system/audio/`: UCM do áudio da trilha B (alto-falante, fone, microfone do fone) e regra do WirePlumber; `tools/audio/verificar-ucm.sh` confere cada controle no código do kernel.
- `kernel/patches/nx/0001`: liga o HDA (som na TV no dock) e a detecção de fone no DT do OLED.
- ADR 0005 e `android/waydroid/rhos-waydroid-imagem`: LineageOS 20 GAPPS do Waydroid, conferida pelo SHA-256 do canal, fixada e com rollback; `android-id` para o registro no Google.
- `services/steam-runtime/rhos-steam-cliente`: cliente Steam ARM64 fixado na build 1776387948 (35 pacotes com SHA-256 do manifesto oficial assinado da Valve), autoatualização bloqueada.
- `rhos-runtime video`: YouTube e afins no mpv em modo jogo (sem AV1, 720p no portátil, 1080p no dock); `system/video/mpv.conf`.
- `rhos-steam cloud sincronizar --proton`: saves do Cloud nas pastas reais do jogo no prefixo do Proton (`RaizesCloud`).
- `rhos-proton-camadas baixar-ge`: GE-Proton 11-12 com o SHA-512 do projeto.
- `system/perf/rhos-io-escalonador`: BFQ no microSD na trilha B.
- `REQUIREMENTS.md`: matriz única de requisitos (Fase 1).
- `tools/importar-legado.sh`: junta o RhOS 2.5.0 do PC (e conversas exportadas) em `legado/`, parando se achar credencial, binário proprietário ou dado pessoal.

### Mudado
- Memória na trilha B: swappiness 150 com zram, THP `defer+madvise`, zswap com zsmalloc.
- LSE-Emu em **modo trap por padrão**: o modo patch quebrou 10/20 com 4 threads no A57 emulado.

### Corrigido
- GE-Proton: a pasta do pacote é `GE-Proton11-12-x86_64` (o `rhos-runtime` procurava `GE-Proton11-12`).
- zswap na trilha B tentava `zbud`, que saiu do kernel novo.
- `rhos-runtime`: o caminho do cliente Steam apontava para onde ele nunca é instalado; agora explica quando falta o cliente ou a imagem Android.
- Ajudas de 5 scripts cortavam texto ou mostravam código (faixa fixa de linhas).
- Waydroid abria o Android inteiro numa janela (`multi_windows=false` no `rhos-runtime`); agora cada app abre sozinho em tela cheia (`multi_windows=true`, gravado pelo `rhos-waydroid-gpu`).
- O NVK recusava o GM20B (Tegra) sem `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1`: a trilha B ficaria sem Vulkan.
- `rhos-runtime`: DXVK atual exige Vulkan 1.3 (não 1.4). Na B o padrão passa a ser o DXVK/VKD3D do próprio Proton (ARM64X, nativos).
- `rhos-proton-camadas`: no Proton ARM64 os jogos x64 usam `aarch64-windows`; as camadas da trilha A agora também vão para lá.
- Teto da CPU no dock: o degrau "1963 MHz" é 1963500 kHz nos dois kernels; com 1963000, o perfil Desempenho caía para 1785 MHz.
- `kernel/build.sh` não instalava os firmwares da árvore do kernel: o Bluetooth (`BCM4356A3.hcd`) e o Wi-Fi (`brcmfmac4356A3-pcie.bin`) ficariam sem firmware. Agora roda `firmware_install` e confere os dois.
- O kernel L4S 4.9 **não** tem binderfs (a linha do defconfig não corresponde a nenhuma opção); matriz de requisitos corrigida (A2: 20,5/24).
- nvgpu do L4S: a branch certa é `linux-3.4.0-r32.5` (manifesto).

Tudo acima foi testado só com sysfs simulado (62 testes de scripts + 16 Rust do runtime + 7 Rust da Loja + 10 .NET + testes no A57 emulado); **nada foi testado no aparelho ainda**.

## [2.5.0]
- Versão em campo antes deste repositório (kernel `4.9.141-g29d4f3430fe5`, LineageOS 22.2 nx). O código ainda não foi trazido para cá.
