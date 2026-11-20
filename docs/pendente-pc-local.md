# Pendências para o PC local e para o aparelho

Lista viva do que **não deu para fazer na nuvem**, com o motivo e o comando para fazer aí.
Regra combinada: **nenhum teste no Switch antes de juntar os dois projetos** (o RhOS 2.5.0 do PC + este repositório).
**19/11/2026:** junção feita (`legado/` = RhOS 2.6.0, branch `importa/rhos-2.5.0`) e primeira revisão no PC: `docs/revisao-pc-2026-11-19.md` (o que rodou, 11 bugs corrigidos, pendências novas).
Atualizar esta lista sempre que algo for feito ou surgir algo novo. Visão completa (tudo o que foi pedido × estado) e **a ordem de prioridade de todas as pendências**: `docs/revisao-geral.md`, seção 10.

Legenda: 🖥️ PC local (Linux, de preferência ARM64 ou com podman) · 🎮 no Switch (depois da junção) · 🌐 precisa liberar rede/acesso

## 1. Junção dos projetos (primeiro de tudo)

| # | O que | Onde | Como |
|---|---|---|---|
| 1.1 | ~~Trazer o código do RhOS para `legado/`~~ ✅ feito em 19/11 com o RhOS **2.6.0** (`importa/rhos-2.5.0`, 266 arquivos, checagens das regras 3 e 4 limpas) | — | — |
| 1.2 | Revisar o `legado/` e distribuir em `ui/`, `system/`, `android/`, sem quebrar o build atual | 🖥️ ou nuvem | depois do push, a sessão na nuvem faz |
| 1.3 | Decidir o compositor da interface console (X11 kiosk × Wayland: cage/weston kiosk/Qt eglfs) olhando o código atual da UI | 🖥️ + decisão sua | o driver NVIDIA (trilha principal) exige Xorg 1.20.14 ou EGLStream; o MithraUI já resolveu o Wayland no BSP 32.7.6 |
| 1.4 | ~~Imagem Android~~ ✅ decidido (ADR 0005): LineageOS 20 GAPPS do Waydroid, instalada pelo `android/waydroid/rhos-waydroid-imagem` | — | — |

## 2. Builds que precisam de máquina ARM64 ou de privilégios

| # | O que | Por que não na nuvem | Comando |
|---|---|---|---|
| 2.1 | **Imagem bootc do RhOS** (Fedora 44 imutável, só interface console) | build de contêiner ARM64 (podman + binfmt privilegiado) | `image/` ainda a escrever; base: `switch-bootc`. A imagem deve trazer: `firmware/rhos-firmware-b.sh <raiz>`, `system/platform` (unit + `environment.d`), `system/audio` (UCM + WirePlumber) e, no 1º boot com rede, `rhos-waydroid-imagem instalar` e `rhos-steam-cliente instalar` (proprietários e grandes: não vão na imagem do sistema). **Pacotes que os scripts do RhOS usam:** `vulkan-tools` (vulkaninfo, para o `rhos-plataforma`), `mpv` + `yt-dlp` (vídeo), `python3`, `unzip`, `alsa-ucm-conf`, `wireplumber`, `waydroid`, `curl`, `binutils` (objcopy), `systemd-oomd` |
| 2.2 | **FEX** compilado para o A57 (+ thunks GL/Vulkan) | o build oficial é feito em ARM64 e usa clang + muitos submódulos | `cmake -DTUNE_CPU=cortex-a57 -DBUILD_THUNKS=ON` num ARM64 |
| 2.3 | **Recompilar o Proton 11 ARM64 para A57** (opcional: o publicado já foi verificado, 0 LSE sem guarda) | contêiner steamrt4 arm64, ~40 GB, 10+ h emulado | `tools/build-a57/proton-a57.sh <pasta>` |
| 2.4 | 🟡 NDK r27d baixado no PC (hash no manifesto, `android-ndk-r27d`); falta o build. **Mesa para Android (bionic) com NVK + nouveau + patches do L4S**, para o overlay do Waydroid (Vulkan acelerado no Android, trilha B) | o Android NDK (`dl.google.com`) está bloqueado nesta sessão | NDK r27+, `meson setup --cross-file android-aarch64 -Dplatforms=android -Dandroid-stub=true -Dgallium-drivers=nouveau -Dvulkan-drivers=nouveau -Dmesa-clc=system`; instalar em `/var/lib/waydroid/overlay/vendor/lib64/`. **Atenção:** o NVK também recusa o Tegra no Android, e lá a opção `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER` **não funciona**: ✅ a Mesa converte o nome em propriedade (`mesa.nvk.i.want.a.broken.vulkan.driver`, 38 caracteres) e corta no limite de 32 (`PROP_NAME_MAX`, em `src/util/os_misc.c`), e os apps não herdam o ambiente (zygote). **Solução:** no build Android, um patch que libera o Tegra só nessa trava de `nvk_create_drm_physical_device` (`nvk_physical_device.c`) |
| 2.5 | ~~Pacote do BSP NVIDIA r32.7.6 com SHA-256~~ ✅ baixado no PC em 19/11; hash no manifesto (`nvidia-l4t-bsp`) | — | — |
| 2.6 | ~~Firmware do NVDEC~~ ✅ feito: está no linux-firmware e entra pelo `firmware/rhos-firmware-b.sh` | — | — |

## 3. Verificações que só o aparelho responde (depois da junção)

| # | O que | Onde | Roteiro |
|---|---|---|---|
| 3.1 | Coleta de diagnóstico (caminhos do sysfs, Vulkan completo para o DX12, os 4 erros) | 🎮 | `docs/testes/0001-coleta-inicial.md` |
| 3.2 | LSE-Emu em 4 núcleos A57 reais (o modo patch quebrou no emulador) | 🎮 | `docs/testes/0002-lse-emu-no-a57.md` |
| 3.3 | Bootar o kernel RhOS (L4S 4.9 + PSI) numa entrada Hekate separada; conferir `/proc/pressure` e o systemd-oomd | 🎮 + **confirmação sua** (grava em `bootloader/ini/`) | a escrever com a imagem |
| 3.4 | Bootar o kernel novo (linux-nx 7.4): suspend, dock (BM92T + DP alt mode), Wi-Fi/BT, nomes dos firmwares pedidos no `dmesg`, firmware `nvidia/gm20b` do nouveau, UCM do áudio, escala da RAM (ACTMON) | 🎮 | a escrever; itens vindos de `docs/auditoria-componentes.md` |
| 3.5 | Caminho do controle de EMC (RAM) no 4.9 para o OC de RAM (`EMC_CAP_FILE`) | 🎮 | sai da coleta 3.1 |
| 3.6 | Validação do OC seguro, degrau por degrau (CPU → GPU → RAM) | 🎮 | `tools/oc-validate.sh` |
| 3.7 | Medições antes/depois (RAM, boot, FPS, temperatura, bateria) | 🎮 | `docs/benchmarks/` |
| 3.8 | Login real na Steam por QR, biblioteca, Cloud com um jogo de teste | 🎮 | `rhos-steam login-qr`, `rhos-steam cloud sincronizar` |
| 3.9 | Waydroid com GPU na trilha B (nouveau): `rhos-waydroid-gpu --status`, app de teste | 🎮 | depois da 3.4 |
| 3.15 | Cliente Steam: `rhos-steam-cliente instalar` (o CDN da Valve está bloqueado na nuvem; ❓ os pacotes de abril/2026 ainda estão no CDN pelo nome com hash), `rhos-steam-cliente estado`, login, Big Picture. ❓ Se o runtime `pv-runtime` (steamrt arm64) precisa de download à parte, como o Switchdeck faz, ou se vem no pacote `runtime_steamrt_linuxarm64` | 🎮 | `services/steam-runtime/` |
| 3.14 | Imagem Android: `rhos-waydroid-imagem instalar` (o `ota.waydro.id` está bloqueado na nuvem; ❓ o canal ainda oferece a LineageOS 20 com vendor da mesma versão), `waydroid status`, Play Store com login e `rhos-waydroid-imagem android-id` para o registro no Google | 🎮 | `android/waydroid/README.md` |
| 3.13 | Áudio na B: alto-falante, fone, microfone do fone, som na TV (dock) e troca automática ao plugar o fone (`Headphones Jack`; se a troca vier invertida, a polaridade do PV6 está errada) | 🎮 | `system/audio/README.md` |
| 3.12 | DXVK/VKD3D na B: `cat /run/rhos/plataforma.toml` (esperado vulkan 1.3, driver NVK); `vulkaninfo --summary`; um jogo DX11 e um DX12 com o DXVK/VKD3D do Proton; trilha A: Sarek em jogo x64 (DLL x64 carregado em processo ARM64EC 🟡) | 🎮 | `docs/pesquisa/dx12.md` |
| 3.11 | Firmware da B: o `dmesg` pede os nomes de `firmware/firmware-b.lista`? BT e Wi-Fi sobem? **O MAC do Wi-Fi é o do console** (a NVRAM do L4S tem um MAC fixo)? | 🎮 | `firmware/README.md` |
| 3.10 | Vídeo: 720p/1080p H.264 e VP9 em software; depois o NVDEC (firmware carrega? `ffmpeg -hwaccel nvtegra`) | 🎮 | `docs/pesquisa/video.md` |

## 4. Coisas que ainda faltam escrever (podem ser feitas na nuvem)

| # | O que |
|---|---|
| 4.1 | ~~Cliente Steam fixado~~ ✅ feito: `services/steam-runtime/rhos-steam-cliente` + lista dos 35 pacotes com SHA-256 (manifesto oficial assinado da Valve, via SteamTracking); atualização bloqueada |
| 4.2 | ~~Mapear as raízes do Steam Cloud~~ ✅ feito: `RaizesCloud` (`rhos-steam cloud sincronizar <appid> --proton <compatdata/appid>`); 🟡 nomes das raízes a conferir com um jogo real (3.8) |
| 4.3 | Portar a correção de orientação/scanout do MithraUI (`tegra_dc_ext_set_windowattr`) para o kernel principal, se a UI usar Wayland |
| 4.4 | Curva da ventoinha, brilho adaptativo (sensor bh1730) e ganchos de suspend (congelar Android/Steam antes) |
| 4.5 | Aba Atualizações ligada ao `bootc upgrade` / `bootc rollback` |
| 4.6 | ~~Firmware de Bluetooth e Wi-Fi para a trilha B~~ ✅ feito: `firmware/rhos-firmware-b.sh` (BT, Wi-Fi, USB, GPU, VIC, NVDEC; 21 arquivos com hash) |
| 4.7 | ~~Detectar o Vulkan do NVK no boot~~ ✅ feito: `system/platform/rhos-plataforma` grava `/run/rhos/plataforma.toml`; `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1` ligado (sem isso o NVK recusa o Tegra); DXVK do Proton na B |
| 4.8 | ~~Ajustar para o kernel novo~~ ✅ feito: BFQ no microSD, swappiness 150 com zram, THP `defer+madvise`, zswap com zsmalloc |
| 4.9 | ~~Script do GE-Proton com hash~~ ✅ feito (`baixar-ge`, SHA-512 do projeto); Joy-Con no Android (4.12); capas e conquistas no `rhos-steam`. (Waydroid em tela cheia sem launcher ✅ feito: `multi_windows=true`; falta a tecla Home voltar para a Biblioteca, que depende do compositor) |
| 4.10 | ~~UCM do áudio para o kernel novo~~ ✅ feito: `system/audio/` (UCM + WirePlumber) e patch de DT (HDA da TV + detecção de fone). ~~`REQUIREMENTS.md` único~~ ✅ feito |
| 4.13 | **Avaliar o melhor método para o cliente Steam fixado** (decisão em conjunto): (a) o do RhOS: 35 pacotes oficiais do CDN da Valve com SHA-256 do manifesto assinado (SteamTracking `f58aaa973df1`), `rhos-steam-cliente`; (b) o do Switchdeck: bootstrap do CDN + pacotes já extraídos guardados no Git dele (`files/downgrade/`, binários da Valve; fere a regra 4 se copiados), `BootStrapperInhibitAll`, `pv-runtime` baixado à parte (`latest-public-beta`, sem fixar). Comparar no aparelho: funciona? o cliente tenta se atualizar? o `pv-runtime` vem nos pacotes ou precisa de download? Ver `services/steam-runtime/` e a pendência 3.15 |
| 4.12 | Joy-Con como controle dentro do Android: no Waydroid 1.6.3 só o `/dev/uhid` entra no contêiner (conferido no `lxc.py`); caminho provável: repassar os eventos dos Joy-Con por uhid. Investigar antes de implementar (nada de chute) |
| 4.11 | **Vídeo:** ~~YouTube sem AV1 e modo vídeo~~ ✅ feito (`rhos-runtime video`, `system/video/mpv.conf`). Falta: `media_codecs` do Android, patch do DT ligando o NVDEC e porte do FFmpeg nvtegra para a UAPI do TegraDRM (`docs/pesquisa/video.md`) |

## 5. Rede que, se liberada, destrava pesquisa e builds na nuvem 🌐

`dl.google.com` (Android NDK), `developer.nvidia.com` (BSP), `archive.mesa3d.org`, `gitlab.freedesktop.org`, `wiki.switchroot.org`, `azka.li`, `lore.kernel.org`, `f-droid.org` (índice real da Loja).

## Como juntar o projeto do PC com este repositório

No seu PC (Linux, macOS ou Windows com WSL/Git Bash), na ordem:

```bash
git clone https://github.com/Rholow/rhos rhos-repo && cd rhos-repo
git checkout cloud/importar-legado
tools/importar-legado.sh /caminho/do/RhOS-2.5.0 --conversa /caminho/conversa-chatgpt.md
git show --stat HEAD | head -50
git push -u origin importa/rhos-2.5.0
```

- O script copia para `legado/` **sem** imagens, APKs, firmwares, builds, logs e arquivos de credencial.
- Ele **para** se achar senha ou token em texto, chave privada, binário ELF/Windows, APK disfarçado, imagem Android, arquivo maior que 20 MB ou e-mail nas conversas. Revise, apague o que não pode subir e faça o commit.
- `--conversa` (pode repetir) traz conversas exportadas (ChatGPT, Claude do PC...) para `legado/conversas/`, para a sessão da nuvem aproveitar o que foi decidido lá.
- O push é sempre seu. Depois dele, a sessão da nuvem faz a pendência 1.2: distribui o `legado/` em `ui/`, `system/` e `android/` sem quebrar o que existe.
