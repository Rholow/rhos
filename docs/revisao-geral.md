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

## 10. Ordem que proponho

**Agora, na nuvem (☁️), por impacto:**
0. **Vídeo:** V0 (YouTube sem AV1, modo vídeo, codecs do Android) e começo da V1 (patch do DT + porte do FFmpeg nvtegra), ver `docs/pesquisa/video.md`.
1. Firmware de Bluetooth e Wi-Fi para a B (8.1): sem isso a B não tem rede nem controle por Bluetooth.
2. Detectar o Vulkan do NVK no boot (`plataforma.toml`): sem isso a B usa as camadas DX antigas.
3. BFQ no microSD, swappiness e THP no nível do kernel novo.
4. Cliente Steam fixado (build 1776387948) e o script do GE-Proton.
5. Waydroid: tela cheia sem launcher e entrada dos Joy-Con.
6. Steam: capas, conquistas (consulta), mapeamento dos saves.
7. Ventoinha, brilho adaptativo, governors, ganchos de suspend, aba Atualizações.
8. `REQUIREMENTS.md` único e UCM do áudio.

**No PC (🖥️):** junção do projeto 2.5.0, decisão do compositor e da imagem Android (👤), imagem bootc, FEX, Mesa NDK, pacote `scx`.

**No Switch (🎮):** a lista da seção 9, depois da junção.
