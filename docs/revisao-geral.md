# Revisão geral: objetivo, o que temos, o que falta e a ordem

> Revisão de 2026-11-19 (2ª rodada), relendo o pedido original (Fases 0 a 5) e todos os pedidos seguintes contra o código.
> **Foco: trilha B** (ADR 0004). A trilha A é a entrada de compatibilidade.
>
> Estado: ✅ feito · 🔧 parcial · ❌ falta · ❓ só o aparelho responde
> Onde fazer: ☁️ dá para fazer na nuvem · 🖥️ precisa do PC local · 🎮 precisa do Switch (depois da junção) · 👤 decisão sua

## 0. O objetivo, em uma linha

Um sistema próprio, **só no estilo console**, no Switch OLED, que roda:
- **APK nativo com GPU** (Play Store, F-Droid, Aurora);
- **Steam com Cloud e conquistas** (jogos ARM64, Linux x86 e Windows até DX12);
- **vídeo** (YouTube e afins).

Tudo com **OC seguro** e otimizado para 4 GB de RAM e o Cortex-A57.

## 1. O que mudou nesta rodada

| Área | O que foi feito | Teste |
|---|---|---|
| Firmware da B | Bluetooth, Wi-Fi + NVRAM, USB do Mariko, GPU, VIC e NVDEC (21 arquivos com SHA-256, nomes que o kernel novo pede) | ✅ baixado e conferido; 11 cenários |
| Vulkan na B | O NVK **recusava o Tegra**; agora liga (`NVK_I_WANT_A_BROKEN_VULKAN_DRIVER`). Vulkan detectado no boot (`rhos-plataforma`) | ✅ 11 cenários |
| DXVK/VKD3D | DXVK exige Vulkan **1.3** (não 1.4); o NVK dá 1.3 e todos os recursos que o DXVK pede. Na B: DXVK e VKD3D do próprio Proton (ARM64X, nativos) | ✅ código lido; ❓ FPS |
| Camadas do Proton | Bug: no Proton ARM64 os jogos x64 usam `aarch64-windows`; as camadas iam para a pasta errada | ✅ conferido no Proton real |
| Áudio da B | UCM próprio (o do L4S tem 7 controles que não existem no mainline) + patch de DT: **som na TV** (HDA estava desligado) e **troca automática para o fone** | ✅ `alsaucm` lê tudo; DTB compila |
| Android | ADR 0005: LineageOS 20 GAPPS do Waydroid com hash e fixada; **cada app em tela cheia, sem abrir o Android inteiro** (bug corrigido) | ✅ 16 + 17 cenários |
| Steam | **Cliente ARM64 fixado na build 1776387948**: 35 pacotes com SHA-256 do manifesto oficial assinado da Valve; autoatualização bloqueada | ✅ 14 cenários; ❓ download no aparelho |
| Steam Cloud | Os saves agora vão para a **pasta real do jogo** no prefixo do Proton (`%WinAppDataLocal%` → `pfx/.../AppData/Local`) | ✅ 31 testes .NET |
| GE-Proton | `baixar-ge` com o SHA-512 do projeto; corrigido o nome da pasta (`GE-Proton11-12-x86_64`) | ✅ baixado de ponta a ponta |
| Vídeo | `rhos-runtime video <url>`: mpv em modo jogo, **sem AV1**, 720p no portátil e 1080p no dock, buffer para 4 GB | ✅ testes Rust |
| Memória (B) | swappiness 150 com zram, THP `defer+madvise`, zswap com zsmalloc (antes falhava na B) | ✅ 25 verificações |
| E/S (B) | **BFQ** no microSD (pedido seu); Kyber fica escolhível | ✅ 7 cenários |
| OC na B | Mesmo teto da A; corrigido o degrau de 1963 MHz (caía para 1785) | ✅ 44 + 13 verificações |
| Robustez | O `rhos-runtime` explica o que falta (imagem Android, cliente Steam) em vez de falhar no meio; ajudas dos scripts completas | ✅ |
| Documentação | `REQUIREMENTS.md` (matriz única da Fase 1), ADRs 0004 e 0005, pesquisas de vídeo e DX12 atualizadas | — |

Também conferido e **sem mudança necessária**: a config de desempenho do kernel da B. `PREEMPT` com HZ 1000 dá boa latência para jogos. A informação de depuração não pesa em tempo de execução: os módulos são instalados sem símbolos, e ela é exigida pelo BTF do sched_ext e pelo binder em Rust.

## 2. Objetivo × estado

| Objetivo | Estado | O que falta |
|---|---|---|
| **APK nativo com GPU** | 🔧 Waydroid + imagem fixada; OpenGL ES na GPU (B); app sozinho em tela cheia | Vulkan no Android (Mesa NDK, 🖥️); Joy-Con dentro do Android (investigar); tecla Home volta à Biblioteca (compositor) |
| **Steam** | 🔧 cliente fixado; Proton A57 e GE-Proton; Box64; DXVK/VKD3D certos por trilha; rota por jogo | download real no aparelho; FEX (🖥️) |
| **Cloud e conquistas** | 🔧 conquistas e Cloud pelo **cliente oficial**; `rhos-steam cloud` para backup e conferência, já nas pastas reais | conferir as raízes com um jogo real |
| **Vídeo (YouTube)** | 🔧 em software, bem configurado (sem AV1, 720p/1080p) | vídeo por hardware (V1: patch de DT + FFmpeg nvtegra portado); codecs H.264/HEVC (👤) |
| **Interface console** | ❌ está no PC | junção + compositor (👤) |
| **OC seguro** | ✅ nas duas trilhas, com travas | validar no aparelho |
| **Otimização 4 GB / A57** | ✅ memória, E/S, rede, logs, modo jogo, freezer | medir (`docs/benchmarks/`) |

## 3. Todas as pendências em ordem de prioridade

A coluna "Ref." aponta para `docs/pendente-pc-local.md`.

### P0: sem isso o RhOS não sobe para o primeiro teste

| # | Pendência | Onde | Ref. |
|---|---|---|---|
| P0.1 | Junção: trazer o RhOS 2.5.0 do PC para `legado/` | 🖥️ | 1.1 |
| P0.2 | **Decisão:** compositor da interface (na B, Wayland com GBM) | 👤 | 1.3 |
| P0.3 | ✅ Imagem Android (ADR 0005) | — | 1.4 |
| P0.4 | ✅ Firmware de Bluetooth, Wi-Fi, USB e GPU da B | — | 4.6 |
| P0.5 | ✅ Vulkan do NVK no Tegra + detecção | — | 4.7 |
| P0.6 | ✅ Áudio da B (UCM + DT) | — | 4.10 |
| P0.7 | **Imagem bootc** (B + entrada A), com a lista de pacotes que os scripts usam | 🖥️ | 2.1 |
| P0.8 | Entrada do Hekate para a B: **só com a sua confirmação** | 👤 + 🖥️ | 3.3 |

### P1: os seus objetivos

| # | Pendência | Onde | Ref. |
|---|---|---|---|
| P1.1 | ✅ Cliente Steam fixado (build 1776387948); **avaliar depois** o método do RhOS × o do Switchdeck | 🎮 baixar + 👤 | 4.1, 3.15, 4.13 |
| P1.2 | Ligar o cliente à aba Steam (Big Picture) na interface | 🖥️ | — |
| P1.3 | ✅ Saves do Cloud nas pastas reais do jogo | 🎮 conferir | 4.2, 3.8 |
| P1.4 | Capas e consulta de conquistas no `rhos-steam` (a UI do PC já tem a grade com capas) | ☁️ | 4.9 |
| P1.5 | ✅ GE-Proton com hash | — | 4.9 |
| P1.6 | 🔧 Tela cheia sem Android inteiro ✅; tecla Home → Biblioteca depende do compositor | 🖥️ | 4.9 |
| P1.7 | Joy-Con dentro do Android (investigar o caminho por uhid) | ☁️ + 🎮 | 4.12 |
| P1.8 | Mesa para Android (NDK) + patch da trava do NVK para o Android | 🖥️ | 2.4 |
| P1.9 | Registro do aparelho no Google: `rhos-waydroid-imagem android-id` ✅; tela na UI | 🖥️ + 🎮 | 3.14 |
| P1.10 | ✅ Vídeo V0 (mpv sem AV1, modo vídeo) | 🎮 medir | 4.11 |
| P1.11 | **Decisão:** codecs H.264/HEVC (FFmpeg próprio ou RPM Fusion) | 👤 | — |
| P1.12 | Vídeo V1: patch do DT ligando o NVDEC + FFmpeg nvtegra na UAPI do TegraDRM (firmware ✅) | ☁️ | 4.11 |
| P1.13 | `media_codecs` do Android limitando AV1/VP9 para o A57 | ☁️ | 4.11 |
| P1.14 | Ganchos de suspend (congelar Android e Steam antes) | ☁️ | 4.4 |
| P1.15 | ✅ BFQ, swappiness e THP no nível do kernel novo | 🎮 medir | 4.8 |

### P2: melhorias

| # | Pendência | Onde |
|---|---|---|
| P2.1 | Curva da ventoinha e brilho adaptativo (BH1730) | ☁️ |
| P2.2 | Governors por perfil de energia | ☁️ |
| P2.3 | Aba Atualizações (`bootc upgrade`/`rollback`) | ☁️ |
| P2.4 | sched_ext (`scx_lavd`) só no modo jogo | ☁️ + 🖥️ |
| P2.5 | FEX | 🖥️ |
| P2.6 | Downloads de jogos sem abrir o cliente (depots) | ☁️ |
| P2.7 | VA-API pelo NVDEC (navegador) e Codec2 no Android | ☁️ |
| P2.8 | Trilha A: BSP NVIDIA com hash e a correção de tela do MithraUI | 🖥️ |
| P2.9 | Recompilar o Proton A57 | 🖥️ |
| P2.10 | ATL (experimental) | ☁️ |
| P2.11 | Merge dos PRs (#1 a #12) e versão 2.5.x / 2.6.0 | 👤 |
| P2.12 | **Depois da junção:** revisar e otimizar também o código do PC | ☁️ + 🖥️ |

## 4. Testes no aparelho, na ordem (depois do P0)

1. Boot da B; coleta inicial (`docs/testes/0001`): tela, toque, Joy-Con, botões, bateria, ventoinha.
2. Firmware: o `dmesg` pede os nomes da lista? Bluetooth e Wi-Fi sobem? O MAC do Wi-Fi é o do console?
3. Áudio: alto-falante, fone, microfone, TV e troca automática do fone. Dock e suspend.
4. `cat /run/rhos/plataforma.toml`: esperado Vulkan 1.3 e driver NVK.
5. LSE-Emu em 4 núcleos reais (`docs/testes/0002`).
6. OC seguro: CPU → GPU → RAM (`oc-validate.sh`).
7. Steam: `rhos-steam-cliente instalar`, login, Big Picture, um jogo de cada rota (ARM64, Box64, Proton com DX11 e DX12), Cloud e conquistas.
8. Android: `rhos-waydroid-imagem instalar`, Play Store com login, app em tela cheia, um jogo Android.
9. Vídeo: `rhos-runtime video` com 720p e 1080p.
10. Memória, E/S (BFQ × mq-deadline), boot e benchmarks antes/depois (`docs/benchmarks/`).

## 5. O que dá para fazer já, na nuvem

Em ordem:
1. P1.12: vídeo por hardware (V1).
2. P1.13: `media_codecs` do Android.
3. P1.14: ganchos de suspend.
4. P1.4: capas e conquistas.
5. P1.7: investigar os Joy-Con no Android.
6. P2.1 a P2.3: ventoinha, brilho, governors e aba Atualizações.

Tudo isso pode andar em paralelo à junção no PC (P0.1).
