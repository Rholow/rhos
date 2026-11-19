# Revisão geral: tudo o que foi pedido desde o início × estado atual

> Feita em 2026-11-19, relendo o pedido original (Fases 0 a 5) e todos os pedidos seguintes, contra o código do repositório.
> **Foco: trilha B** (ADR 0004). A trilha A é só a entrada de compatibilidade.
>
> Estado: ✅ feito · 🔧 parcial · ❌ falta · ❓ só o aparelho responde
> Onde fazer: ☁️ dá para fazer na nuvem · 🖥️ precisa do PC local · 🎮 precisa do Switch (depois da junção) · 👤 decisão sua

## 1. Repositório e regras (Fase 0)

| Pedido | Estado | Onde | Observação |
|---|---|---|---|
| Repositório privado no GitHub | ✅ | | `Rholow/rhos` |
| `.gitignore` (imagens, blobs, builds, logs, credenciais) | ✅ | | |
| Monorepo: `kernel/ graphics/ system/ services/* tools/ docs/ android/` | ✅ | | |
| `firmware/` com script de fetch + hashes | ❌ | ☁️ | hoje o firmware sai da árvore do kernel 4.9; **a trilha B precisa do seu próprio fetch** (ver 8.1) |
| `ui/` (interface do RhOS) | ❌ | 🖥️ | está no PC (junção) |
| `REQUIREMENTS.md` (matriz única de requisitos) | 🔧 | ☁️ | a matriz existe, mas espalhada (`docs/pesquisa/kernel-A-vs-B.md`, `docs/auditoria-componentes.md`); falta juntar num arquivo só |
| `THIRD_PARTY.md` gerado do manifesto | ✅ | | testado na CI |
| `CHANGELOG.md` e versão | 🔧 | ☁️ | tudo em "Não lançado"; subir para 2.5.x depois da junção e 2.6.0 com Steam e APK estáveis |
| `CLAUDE.md` com regras e comandos | ✅ | | |
| Merge dos PRs (#1 a #7, em cadeia) | ❌ | 👤 | nada foi para a `main` ainda |

## 2. Requisitos e decisão de kernel (Fase 1)

| Pedido | Estado | Onde | Observação |
|---|---|---|---|
| Matriz de requisitos do kernel (binder, futex, Bluetooth, Wi-Fi, energia, memória, gráficos) | ✅ | | `kernel-A-vs-B.md` + `auditoria-componentes.md` |
| Comparar A × B e decidir | ✅ | | ADR 0002 → **ADR 0004: B é a principal** |
| Versões do BSP NVIDIA kernel × userspace | ✅ | | só importa para a trilha A agora |
| Compositor da interface e como divide buffers com Android e jogos | ❌ | 👤 + 🖥️ | **decisão pendente.** Na B o natural é Wayland com GBM (Mesa); precisa ver o código atual da UI |
| PipeWire, BlueZ, NetworkManager ou iwd | 🔧 | 🎮 | escolhidos em `componentes-base.md`; NetworkManager × iwd: medir RAM |
| Box64 | ✅ | | TEGRAX1, validado no A57 emulado |
| FEX | ❌ | 🖥️ | precisa de máquina ARM64 |
| Wine/Proton, DXVK | ✅ | | Proton 11 A57 verificado; DXVK do Proton ou Sarek |
| Mesa | ✅ | | 26.2.6 + patches do L4S, NVK, compilada para A57 |

## 3. Os 4 erros conhecidos (Fase 2)

| Erro | Coleta de logs | Correção | Falta |
|---|---|---|---|
| 1. GPU / tela | ✅ `collect-logs.sh` (inclui nouveau, vulkaninfo, eglinfo) | ✅ B: Mesa + nouveau + NVK | ❌ rotação/escala da tela OLED no compositor (depende da decisão do compositor) · ❓ dock/portátil, vsync, tearing |
| 2. Bluetooth | ✅ | 🔧 kernel com `BT_HCIUART_BCM` + firmware no build da A | ❌ **firmware `BCM4356A3.hcd` na trilha B** (8.1) · ❓ pareamento, reconexão após suspend, áudio BT, convivência com os Joy-Con |
| 3. Steam | ✅ | 🔧 LSE-Emu (trap), Proton A57, Box64, camadas DX | ❌ **script do cliente Steam fixado na build 1776387948** · ❓ tudo no aparelho |
| 4. APK / Android | ✅ | ✅ B: Waydroid na GPU (`rhos-waydroid-gpu`) | ❌ Vulkan acelerado no Android (Mesa NDK, 🖥️) · ❌ entrada (Joy-Con/toque) e tela cheia sem launcher no Waydroid (☁️) · ❌ registro do aparelho no Google, pedido pelo Waydroid com GApps (👤🎮) · ❓ áudio, rede, split APK, Play Integrity |

## 4. Otimização para o Switch OLED (Fase 3 + pedidos seguintes)

| Pedido | Estado | Onde | Observação |
|---|---|---|---|
| Perfis Economia / Nintendo / Equilibrado / Desempenho | ✅ | | `rhos-power`, **nas duas trilhas** com o mesmo teto |
| OC seguro em CPU, GPU e RAM, com travas | ✅ | 🎮 | tetos só valem depois do `oc-validate.sh` no aparelho |
| Troca automática de teto da GPU portátil ↔ dock | ✅ | 🎮 | A: classe `switch`; B: conector DRM DP |
| Android e Steam sob demanda, freezer ao sair | ✅ | | `rhos-runtime` |
| zram (2x RAM), swapfile "o quanto for necessário", swappiness, THP, MGLRU | ✅ | | `rhos-memory` |
| systemd-oomd (PSI) | ✅ | | nativo na B |
| Ajustes estilo SDWEAK | 🔧 | ☁️ | adotado o que serve ao Tegra. **Agora que a B é a principal:** dá para usar swappiness acima de 100 e `THP defrag = defer+madvise`, que antes eram só do kernel novo |
| Escalonador de E/S **Kyber ou BFQ** | 🔧 | ☁️ | o kernel B tem os dois, mas a regra `60-rhos-io.rules` ainda escolhe `mq-deadline` primeiro (feita para a A). **Corrigir para BFQ no microSD** (a medir) |
| sched_ext (escalonador para jogos, `scx_lavd`) | 🔧 | ☁️ + 🖥️ | o kernel tem; falta o pacote `scx` e o serviço que liga só no modo jogo |
| ntsync no Proton | ✅ | | o `rhos-runtime` detecta `/dev/ntsync` sozinho |
| Curva da ventoinha | ❌ | ☁️ | |
| Brilho adaptativo (sensor BH1730) | ❌ | ☁️ | |
| Governors da CPU/GPU | 🔧 | ☁️ | hoje fica o padrão do kernel; definir schedutil e o ondemand da GPU por perfil |
| Desligar serviços ociosos / cortar boot | ❌ | 🖥️ + 🎮 | depende da imagem bootc |
| Orçamento de RAM medido | ❌ | 🎮 | |
| Medições antes/depois em `docs/benchmarks/` | ❌ | 🎮 | pasta criada, vazia até haver medição |

## 5. Steam integrada (Fase 4 + pedidos seguintes)

| Pedido | Estado | Onde | Observação |
|---|---|---|---|
| Login (QR), sessão protegida (0600) | ✅ | 🎮 | |
| Biblioteca com plataformas | ✅ | 🎮 | |
| Metadados e capas | ❌ | ☁️ | a grade com capas já existe na UI do PC; ligar ao `rhos-steam` |
| Downloads (depots/manifestos) | ❌ | ☁️ | opcional: o cliente oficial já baixa. Útil para instalar sem abrir o cliente |
| Steam Cloud com backup e conflito antes de enviar | ✅ | 🎮 | `rhos-steam cloud sincronizar` |
| Mapear os saves do Cloud para as pastas do Proton | ❌ | ☁️ | |
| Conquistas: consulta | ❌ | ☁️ | mostrar na aba Steam |
| Conquistas: desbloqueio | 🔧 | 🎮 | só com o **cliente Steam oficial aberto** durante o jogo (Steamworks real). Nunca marcar artificialmente |
| Rota por jogo: ARM64 → Box64/FEX → Proton | ✅ | | `rhos-runtime jogo resolver` |
| ADR comparando as três rotas com medição | ❌ | 🎮 | |
| Proton para o A57 | ✅ | 🖥️ (rebuild) | publicado e verificado: 0 LSE sem guarda |
| VKD3D-Proton 2.3.1 e DXVK-Sarek | ✅ | | com hash e restauração |
| **Vulkan da B informado ao `rhos-runtime`** | ❌ | ☁️ | sem `plataforma.toml`, ele assume Vulkan 1.2 e força VKD3D 2.3.1 também na B. Detectar a versão do NVK com o `vulkaninfo` no boot |
| GE-Proton | 🔧 | ☁️ | no manifesto e no `rhos-runtime`; **falta o script que baixa e instala**, com hash |
| DX12 | ✅ | 🎮 | B: VKD3D atual (NVK imaturo: a medir); A: 2.3.1 |

## 6. APK e Loja (Fase 5 + pedidos seguintes)

| Pedido | Estado | Onde | Observação |
|---|---|---|---|
| Waydroid sob demanda pelo Runtime Manager | ✅ | | |
| App abre em tela cheia, sem launcher, e volta para a Biblioteca | 🔧 | ☁️ + 🖥️ | `rhos-runtime android abrir` existe; faltam as propriedades do Waydroid (tela cheia, sem launcher) e a volta na UI |
| Play Store | ✅ | 🎮 | abrir e buscar por intent |
| F-Droid | ✅ | | instalação com SHA-256 |
| Aurora (experimental) | ✅ | | |
| Busca unificada mostrando a origem | ✅ | | |
| GPU no Android | 🔧 | 🖥️ | B: OpenGL ES na GPU ✅; Vulkan precisa da Mesa NDK |
| Imagem Android: LineageOS do Waydroid × AOSP | ❌ | 👤 | **decisão pendente** |
| Vídeo no Android (YouTube app) | 🔧 | ☁️ + 🎮 | em software; limitar AV1/VP9 nos `media_codecs` para o A57 aguentar (`video.md`) |
| Jogos Android | 🔧 | 🖥️ + 🎮 | GLES na GPU ✅; Vulkan (Mesa NDK), Joy-Con no Android e FPS pendentes |
| ATL (experimental) | ❌ | ☁️ | prioridade baixa |
| Documentar o que nunca vai funcionar | ✅ | | `android-gpu.md` seção 4 |

## 7. Kernel, A57 e serviços (pedidos seguintes)

| Pedido | Estado |
|---|---|
| Kernel mais novo como base | ✅ linux-nx 7.4 |
| Binder em Rust + binderfs | ✅ |
| PSI (backport na A) | ✅ |
| Componentes compilados para o A57 (Box64, Mesa, verificador de LSE) | ✅ (FEX ❌ 🖥️) |
| Runtime Manager em Rust | ✅ 20 testes |
| Steam Services em .NET | ✅ 18 testes |
| Busca da Loja e ponte com o Android | ✅ 15 testes |
| Testes automáticos no GitHub a cada commit | ✅ |
| Interface só no estilo console, sem área de trabalho | ✅ regra 7; a UI em si está no PC |

## 8. O que falta de componente (a trilha B virou a principal)

| # | Componente | Por quê | Onde |
|---|---|---|---|
| 8.1 | **Firmware de Bluetooth e Wi-Fi para a B** (`BCM4356A3.hcd`, `brcmfmac4356A3-pcie.bin` + NVRAM do OLED) | o kernel B não traz firmware na árvore; sem ele, **Bluetooth e Wi-Fi não sobem** | ☁️ script com hash (origem: árvore do L4S ou `linux-firmware`) |
| 8.2 | Firmware da GPU `nvidia/gm20b` | o nouveau precisa dele | 🖥️ pacote `linux-firmware` na imagem (🟡 conferir) |
| 8.3 | UCM do áudio para o kernel novo | o UCM do L4S é para o 4.9; o nome da placa de som muda no mainline | ☁️ pesquisa + 🎮 |
| 8.4 | Imagem bootc do RhOS (B + entrada de compatibilidade A) | junta tudo | 🖥️ |
| 8.5 | Entrada do Hekate para a B | grava em `bootloader/ini/`: **só com sua confirmação** | 👤 + 🖥️ |
| 8.6 | Aba Atualizações (`bootc upgrade`/`rollback`) | | ☁️ |
| 8.7 | Ganchos de suspend (congelar Android/Steam antes) | | ☁️ |
| 8.8 | Pacote `scx` (sched_ext) | | 🖥️ |
| 8.9 | Mesa para o Android (NDK) | Vulkan acelerado dentro do Android | 🖥️ |
| 8.10 | FEX | segunda rota x86 | 🖥️ |
| 8.11 | **Vídeo por hardware na B (YouTube e afins)** | o kernel tem o driver, mas o NVDEC está desligado no DT, falta firmware e o FFmpeg nvtegra fala a interface do kernel antigo | ☁️ portar o FFmpeg nvtegra para a UAPI do TegraDRM + patch de DT; 🖥️ firmware do BSP com hash; 🎮 teste. Plano V0/V1 em `docs/pesquisa/video.md` |

## 9. O que vai precisar de teste no aparelho (depois da junção)

1. Boot da B pelo Hekate: tela, toque, Joy-Con, botões, bateria, ventoinha.
2. Wi-Fi e Bluetooth com o firmware da B (8.1); pareamento e reconexão após suspend.
3. Dock: troca de tela, teto da GPU, áudio pela TV, CEC.
4. Suspend e volta.
5. Áudio (UCM, 8.3).
6. Coleta inicial (`docs/testes/0001`) e LSE-Emu em 4 núcleos reais (`0002`).
7. Validação do OC seguro: CPU → GPU → RAM (`oc-validate.sh`).
8. Memória: RAM em repouso e em jogo; zram × zswap; swappiness; oomd.
9. E/S: BFQ × mq-deadline × Kyber no microSD.
10. Steam: login QR, cliente fixado, Big Picture, um jogo de cada rota (ARM64, Box64, Proton), Cloud e conquistas.
11. DX12 e DX11 no NVK: compatibilidade e FPS.
12. Android: GPU (`rhos-waydroid-gpu --status`), Play Store com login, F-Droid, Aurora, Joy-Con e toque no app, áudio.
13. Boot: tempo até a interface.
14. Benchmarks antes/depois em `docs/benchmarks/`.

## 10. Todas as pendências em ordem de prioridade

Critério: você só testa depois de juntar os dois projetos. Então vem primeiro o que **impede o RhOS (trilha B) de bootar e ser testado** (P0), depois o que **entrega os seus objetivos** (Steam com Cloud e conquistas, APK e jogos Android, vídeo) (P1), e por último as **melhorias** (P2).
A coluna "Ref." aponta para o item em `docs/pendente-pc-local.md`.

### P0: sem isso o RhOS não sobe para o primeiro teste

| # | Pendência | Por que importa | Onde | Depende de | Ref. |
|---|---|---|---|---|---|
| P0.1 | Junção: trazer o RhOS 2.5.0 do PC para `legado/` | a interface e o que já funciona estão só no PC | 🖥️ | — | 1.1 |
| P0.2 | **Decisão:** compositor da interface console (na B, o natural é Wayland com GBM) | define como a UI, o Android e os jogos dividem a tela | 👤 | P0.1 | 1.3 |
| P0.3 | ✅ **Decidido (ADR 0005):** LineageOS 20 GAPPS do Waydroid, instalada e fixada com hash (`rhos-waydroid-imagem`) | define a base do Android e da Play Store | ☁️ feito; 🎮 baixar no aparelho | — | 1.4, 3.14 |
| P0.4 | ✅ **Firmware de Bluetooth e Wi-Fi da B**, com hash (`firmware/rhos-firmware-b.sh`) | sem ele a B não tem rede nem controle por Bluetooth | ☁️ feito; 🎮 conferir | — | 4.6, 3.11 |
| P0.5 | ✅ Firmware da GPU `nvidia/gm20b` (e USB, VIC, NVDEC) no mesmo script | o nouveau não sobe sem ele | ☁️ feito; a imagem (P0.8) só chama o script | — | 3.4 |
| P0.6 | ✅ Detectar o Vulkan do NVK no boot (`rhos-plataforma`) + ligar o NVK no Tegra (`NVK_I_WANT_A_BROKEN_VULKAN_DRIVER`) + DXVK do Proton na B | sem isso a B ficava sem Vulkan e com as camadas DX da A | ☁️ feito; 🎮 conferir | — | 4.7, 3.12 |
| P0.7 | ✅ UCM do áudio para o kernel novo + patch de DT (som na TV no dock, detecção de fone) | sem ele o console ficava mudo, e sem som na TV | ☁️ feito; 🎮 conferir | — | 4.10, 3.13 |
| P0.8 | **Imagem bootc do RhOS** (B + entrada de compatibilidade A) | é o que vai para o cartão | 🖥️ | P0.1–P0.7 | 2.1 |
| P0.9 | Entrada do Hekate para a B | grava em `bootloader/ini/`: **só com a sua confirmação** | 👤 + 🖥️ | P0.8 | 3.3 |

### P1: os seus objetivos (Steam, APK e jogos Android, vídeo)

| # | Pendência | Por que importa | Onde | Depende de | Ref. |
|---|---|---|---|---|---|
| P1.1 | **Cliente Steam ARM64 fixado na build 1776387948**, com hash | sem ele não há Steam no A57; é ele que faz as **conquistas** e o Cloud automático | ☁️ | — | 4.1 |
| P1.2 | Ligar o cliente à aba Steam (Big Picture) e ao `rhos-runtime` | a Steam abre como console | ☁️ | P1.1, P0.2 | — |
| P1.3 | Mapear os saves do Cloud para as pastas do Proton | o `rhos-steam` sincroniza a pasta certa, com backup | ☁️ | — | 4.2 |
| P1.4 | Capas e consulta de conquistas no `rhos-steam` | grade da Biblioteca e conquistas na aba Steam | ☁️ | — | 4.9 |
| P1.5 | Script do GE-Proton com hash | rota x86 alternativa (já prevista no `rhos-runtime`) | ☁️ | — | 4.9 |
| P1.6 | 🔧 Waydroid: app em tela cheia, sem launcher ✅ (`multi_windows=true`; antes abria o Android inteiro); falta a volta para a Biblioteca pela tecla Home, que depende do compositor | "APK nativo" no estilo console | ☁️ feito em parte; 🖥️ UI | P0.2 | 4.9 |
| P1.7 | Joy-Con e toque como controle dentro do Android | jogos Android jogáveis | ☁️ | — | 4.9 |
| P1.8 | **Mesa para o Android (NDK)**: Vulkan acelerado no Android | jogos Android que usam Vulkan | 🖥️ | — | 2.4 |
| P1.9 | Registro do aparelho no Google (exigido pelo Waydroid com Play Store): `rhos-waydroid-imagem android-id` já mostra o ID; falta a tela na interface | login "1 vez" na Play Store sem bloqueio | 👤 + 🎮 | P0.3 | 3.14 |
| P1.10 | **Vídeo V0:** YouTube sem AV1 (mpv + yt-dlp), modo vídeo, `media_codecs` do Android | YouTube funcionando já, em software | ☁️ | — | 4.11 |
| P1.11 | **Decisão:** codecs H.264/HEVC (FFmpeg próprio ou RPM Fusion) | o Fedora tira esses codecs; sem eles, só VP9 | 👤 | — | — |
| P1.12 | **Vídeo V1:** patch do DT ligando o NVDEC + porte do FFmpeg nvtegra para a UAPI do TegraDRM | vídeo por hardware (H.264, HEVC, VP9) | ☁️ | P1.11 | 4.11 |
| P1.13 | ✅ Firmware do NVDEC: está no linux-firmware, entra pelo `rhos-firmware-b.sh` | o NVDEC não roda sem ele | ☁️ feito | — | 2.6 |
| P1.14 | Ganchos de suspend (congelar Android e Steam antes) | suspender no meio do jogo sem perder nada | ☁️ | — | 4.4 |
| P1.15 | E/S e memória no nível do kernel novo: **BFQ no microSD** (pedido seu), swappiness acima de 100, THP `defer+madvise` | menos travadas ao carregar jogos | ☁️ | — | 4.8 |

### P2: melhorias

| # | Pendência | Onde | Ref. |
|---|---|---|---|
| P2.1 | Curva da ventoinha e brilho adaptativo (sensor BH1730) | ☁️ | 4.4 |
| P2.2 | Governors da CPU/GPU por perfil | ☁️ | — |
| P2.3 | Aba Atualizações (`bootc upgrade`/`rollback`) | ☁️ | 4.5 |
| P2.4 | sched_ext (`scx_lavd`) ligado só no modo jogo | ☁️ + 🖥️ | — |
| P2.5 | FEX (segunda rota x86) | 🖥️ | 2.2 |
| P2.6 | Downloads de jogos sem abrir o cliente (depots) | ☁️ | — |
| P2.7 | VA-API pelo NVDEC (vídeo por hardware no navegador) e Codec2 no Android | ☁️ | — |
| P2.8 | `REQUIREMENTS.md` único e pasta `firmware/` | ☁️ | 4.10 |
| P2.9 | Trilha A: BSP NVIDIA com hash e a correção de tela do MithraUI | 🖥️ / ☁️ | 2.5, 4.3 |
| P2.10 | Recompilar o Proton A57 (o publicado já foi verificado) | 🖥️ | 2.3 |
| P2.11 | ATL (apps leves sem contêiner, experimental) | ☁️ | — |
| P2.12 | Merge dos PRs na `main` e versão 2.5.x / 2.6.0 | 👤 | — |
| P2.13 | **Depois da junção:** revisar tudo o que estiver no repositório (o código do PC incluído) e otimizar desempenho e o resto | ☁️ + 🖥️ | 1.2 |

### Testes no aparelho, na ordem (depois do P0)

1. Boot da B pelo Hekate; coleta inicial (`docs/testes/0001`): tela, toque, Joy-Con, botões, bateria, ventoinha.
2. Wi-Fi e Bluetooth (P0.4); áudio (P0.7); dock; suspend.
3. LSE-Emu em 4 núcleos reais (`docs/testes/0002`).
4. Validação do OC seguro: CPU → GPU → RAM (`oc-validate.sh`).
5. Steam: login QR, cliente fixado, um jogo de cada rota, Cloud e conquistas.
6. Android: GPU, Play Store, F-Droid, Aurora, Joy-Con, um jogo Android.
7. Vídeo: 720p e 1080p em software; depois o NVDEC.
8. Memória, E/S, boot e benchmarks antes/depois (`docs/benchmarks/`).

### O que dá para começar já, na nuvem

P0.4 → P0.6 → P1.1 → P1.10 → P1.3 → P1.15 → P1.7 → P1.4 → P1.5 → P1.14 → P1.12, em paralelo à junção no PC (P0.1).
