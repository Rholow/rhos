# Mesa da trilha B (NVK + nouveau), compilada para o Cortex-A57

Só para a **trilha B** (kernel linux-nx 7.4 + nouveau). A trilha principal usa o driver NVIDIA do BSP r32.7.6.

| O quê | Valor |
|---|---|
| Fonte | Mesa **26.2.6** (`8e87a503ebd9`; o script lê URL e commit do manifesto, `mesa-26.2.6`) |
| Patches | os 47 do L4S (`Patch1000`–`Patch1046` do spec `mesa-l4s`, commit no manifesto) |
| Drivers | Vulkan **NVK**; gallium **nouveau**, **tegra** (tela) e **zink** |
| Plataformas | Wayland + GBM/EGL (sem GLX: a interface é só console, rodando em Wayland) |
| CPU | `-mcpu=cortex-a57` em C/C++ e `target-cpu=cortex-a57` no Rust (NAK) |

## Compilar

```bash
graphics/mesa/build-mesa-nx.sh          # WORK=/outro/lugar para trocar a pasta de trabalho
```

Precisa de um host Ubuntu/Debian com multiarch arm64 (a lista de pacotes está no topo do script).
O script compila primeiro o `mesa_clc`/`vtn_bindgen2` **do host** (LLVM 18, libclc, SPIRV-LLVM-Translator) e depois a Mesa cruzada.
No fim ele:

1. instala em `build/mesa-nx/instalado/usr` (prefixo `/usr`, para entrar na imagem bootc);
2. roda `tools/build-a57/verificar-lse.sh` (falha se houver instrução LSE sem guarda: o A57 é ARMv8.0);
3. grava `SHA256SUMS`.

## O que foi conferido na nuvem (2026-11-19)

- ✅ compila do zero com o script, numa pasta vazia (`rc=0`);
- ✅ 0 instruções LSE sem guarda;
- ✅ o ICD do NVK carrega num A57 emulado (`qemu-aarch64 -cpu cortex-a57`): `vkCreateInstance` = 0, API 1.4.354; 0 dispositivos (não há GPU no emulador, o esperado);
- ❓ desempenho, conformidade e estabilidade no GM20B: só no aparelho (pendência 3.4/3.9).

O NVK no Tegra **não é conformante**: o RhOS mantém o VKD3D/DXVK do perfil de cada jogo e as travas de Vulkan do `rhos-runtime`.

## Rollback

A Mesa vai na imagem bootc; voltar é `bootc rollback` (ou bootar a trilha principal no Hekate).

## Mesa para o Android (Waydroid)

Esta build é **glibc** (host). O Android precisa de uma Mesa **bionic**, feita com o Android NDK, para o overlay do Waydroid: pendência 2.4 em `docs/pendente-pc-local.md`.
