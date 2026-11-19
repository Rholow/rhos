# GPU de verdade para o Android dentro do RhOS

> Legenda: ✅ confirmado (fonte primária) · 🟡 hipótese ou fonte secundária · ❓ a medir no aparelho.
> Pesquisa de 2026-11-19, sem acesso ao código do RhOS: ainda **não sei** qual contêiner o RhOS usa hoje (pergunta 3 da seção 11 do prompt).

## 1. Como o Android ganha GPU em cada cenário

### 1.1 Switchroot / LineageOS no Switch (Android nativo, não contêiner)

- ✅ O kernel é o 4.9 L4T com **nvgpu** (`android_kernel_nvidia_kernel-nx` + `android_kernel_nvidia_nvgpu`, este seguindo a árvore NVIDIA `jetson_35.5`).
- 🟡 O userspace gráfico vem dos **blobs do NVIDIA Shield (Shield Experience 9.2.x)**: gralloc, hwcomposer, EGL/GLES e Vulkan, binários bionic que falam com `/dev/nvmap`, `/dev/nvhost-*` e `tegra_dc`. Fonte: wiki do Switchroot (via resumo de busca; o domínio está bloqueado nesta sessão).
- Ali a GPU funciona porque **o Android é dono da tela inteira** e o hwcomposer escreve direto no controlador de display.

### 1.2 Waydroid (contêiner sobre Linux, compartilhando o kernel)

- ✅ O Waydroid usa namespaces (user, pid, uts, net, mount, ipc) e, por padrão, uma imagem Android **baseada em LineageOS, hoje Android 13** (README do `waydroid/waydroid`, versão 1.6.3).
- 🟡 A aceleração no Waydroid é feita com **Mesa dentro da imagem Android**, gralloc via GBM/minigbm e acesso ao render node `/dev/dri/renderD*`. Sem um driver Mesa para a GPU, a documentação oficial manda cair em **software** (`ro.hardware.gralloc=default`, `ro.hardware.egl=swiftshader`).
- 🟡 Com o **driver NVIDIA proprietário** não há Mesa nem GBM utilizáveis dentro do Android. Projetos para NVIDIA de desktop contornam isso **encaminhando Vulkan para o host** (Venus/vtest, minigbm modificado). Não achei nenhum projeto para Tegra/L4T.
- ✅ Requisitos de kernel: binder (de preferência **binderfs**), ashmem ou memfd, namespaces, veth/bridge e netfilter. Ver a matriz em `kernel-A-vs-B.md`.

### 1.3 Pistas na comunidade L4S (confirmadas como commits; o objetivo é hipótese)

- ✅ O kernel L4S 4.9 (`fedora-dev`) ganhou em 2026-11-02 os commits "arm64: tegra: enable DRM_VGEM module" e "drm/vgem: create a render node for vgem".
- ✅ O L4S empacota **virglrenderer** e **gpu-bridge** (GL para processos armhf de 32 bits, MIT) na COPR `l4t-community`.
- 🟡 Hipótese: o render node do vgem é exatamente o que o minigbm/gralloc do Waydroid precisa para alocar buffers sobre o driver NVIDIA 4.9. Isso indicaria trabalho em andamento para Android em contêiner no L4S. **Confirmar com o mantenedor ou lendo o código antes de depender disso.**

## 2. Diagnóstico provável do erro nº 4 do RhOS (hipóteses em ordem)

1. 🟡 **O Android do contêiner está em renderização por software** (SwiftShader/llvmpipe), porque o host usa o driver NVIDIA proprietário e a imagem não tem gralloc/EGL compatíveis. Teste: `getprop ro.hardware.egl` e `dumpsys SurfaceFlinger | grep -i GLES` dentro do contêiner.
2. 🟡 **Falta binderfs** no kernel atual (A1). Se o contêiner é Waydroid, ele precisa de nós de binder criados à mão, e isso falha em reinícios e em múltiplas instâncias. Teste: `ls /dev/binderfs /dev/*binder*` e o log do `waydroid-container`.
3. 🟡 Conflito de dono da tela: se o contêiner tenta usar o hwcomposer NVIDIA, ele disputa o `tegra_dc` com o compositor do RhOS.

## 3. Caminhos possíveis para GPU real no Android do RhOS

| # | Caminho | Kernel | Como funciona | Esforço | Riscos |
|---|---|---|---|---|---|
| P1 | **Blobs NVIDIA no contêiner + "modo exclusivo"** | A1/A2 (nvgpu) | Repassar `/dev/nvmap`, `/dev/nvhost-*` e `/dev/tegra_dc_*` ao contêiner. Ao abrir um app, o compositor do RhOS **libera a tela** e o hwcomposer do Android assume; ao sair, devolve | Médio-alto | Exige blobs Shield (proprietários, fora do Git, ABI casada com o nvgpu); troca de tela lenta ❓; sem janelas mistas. Combina com "app em tela cheia, sem launcher" |
| P2 | **API remoting (virgl/Venus) para o host NVIDIA** | A2 (vgem) | gralloc via minigbm/vgem; GL e Vulkan do Android encaminhados ao host | Alto | Overhead de CPU ❓; o Venus exige Vulkan no host com memória externa e dma-buf, que o L4T r32 pode não ter; o host fica em Vulkan 1.2 |
| P3 | **Waydroid padrão com Mesa nouveau/NVK na imagem** | **B** (nouveau) | É o caminho "normal" do Waydroid: render node do nouveau, gralloc GBM e Mesa compilada para Android com nouveau + NVK | Médio (se o B estiver estável) | Maturidade e desempenho do nouveau/NVK no GM20B ❓; o Vulkan no Tegra é "não conformante" |
| P4 | **ATL (Android Translation Layer)** | qualquer | Roda alguns APKs sem contêiner, sobre GTK | Baixo para apps leves | Experimental; não serve para jogos |

## 4. O que nunca vai funcionar (limitação externa)

- **Play Integrity forte** ("strong"/attestation por hardware) e apps que exigem dispositivo certificado (bancos, alguns serviços de streaming com DRM L1).
- Jogos com **anti-cheat** que verificam integridade ou root.
- Isso vale em qualquer kernel e em qualquer contêiner.

## 5. Ponto de atenção: "sem LineageOS"

A imagem padrão do Waydroid **é** LineageOS (Android 13). Se o RhOS não deve usar LineageOS em nenhuma camada, as alternativas são:
- compilar uma imagem **AOSP** com os patches do Waydroid (o manifesto do Waydroid usa a árvore Lineage, então isso é trabalho extra e precisa ser auditado);
- ou aceitar LineageOS **só como imagem do contêiner**, sem que ele seja a base do sistema.

➡️ **Decidido (ADR 0005):** LineageOS 20 GAPPS do Waydroid, só como imagem do contêiner, instalada e fixada pelo `rhos-waydroid-imagem`.

## 6. Recomendação (para aprovação)

1. **Agora (RhOS 2.5.x):** confirmar a hipótese 1 com o script de coleta da Fase 2. Se o contêiner estiver em software, deixar isso **explícito na Loja** ("modo compatível, sem aceleração") para não parecer travamento.
2. **Trilha A2:** prototipar o **P1 (modo exclusivo com blobs NVIDIA)**. É o único caminho com GPU proprietária completa (GLES 3.2 e Vulkan do Shield) e encaixa no desenho "o app abre em tela cheia e volta para a Biblioteca".
3. **Trilha B:** o **P3 (Waydroid + Mesa nouveau/NVK)** é o caminho mais limpo e mantido a longo prazo. Avaliar junto com a migração de kernel.
4. **ATL** só para apps leves, como experimento.

**Riscos:** o P1 depende de blobs proprietários e de uma ABI casada com o nvgpu; o P3 depende de um driver ainda não conformante; o P2 tem o maior risco técnico e de desempenho.

## 7. Fontes (acessadas em 2026-11-19)

- https://github.com/waydroid/waydroid (README, v1.6.3)
- https://github.com/LineageOS/android_device_nintendo_nx e https://github.com/LineageOS/android_kernel_nvidia_nvgpu
- https://gitlab.com/l4t-community/kernel/l4t-kernel-4.9 (commits do vgem de 2026-11-02)
- https://gitlab.com/l4t-community/gnu-linux/fedora-copr/gpu-bridge e https://github.com/theofficialgman/gpu-bridge
- 🟡 Wiki do Switchroot (Android 14/15): https://wiki.switchroot.org/wiki/android/android-14-15
- 🟡 Documentação do Waydroid (software rendering): https://docs.waydro.id/faq/get-waydroid-to-work-through-a-vm
- 🟡 Projetos Waydroid + NVIDIA de desktop: https://github.com/quinovax/waydroid-nvidia, https://github.com/Shiro836/waydroid-nvidia/issues/16

## 8. Atualização (2026-11-19): o que já foi feito para o P3 (trilha B)

- ✅ A imagem oficial do Waydroid (lineage-20) **já traz** o gallium nouveau e o gralloc `minigbm_gbm_mesa`: o OpenGL ES na GPU não precisa de imagem própria.
- ✅ Ela **não** traz o NVK (a Mesa mais nova do Waydroid é a 25.3.2, sem NVK no Android).
- ✅ Armadilha encontrada no Waydroid 1.6.3 (`tools/helpers/gpu.py`): ele pega o **primeiro** render node "não nvidia", que no Switch pode ser o do tegra-drm (só tela). Resolvido pelo `android/waydroid/rhos-waydroid-gpu`, que fixa `drm_device` no nó do nouveau e põe o Vulkan em lavapipe enquanto não houver NVK.
- ✅ Mesa 26.2.6 + patches do L4S compilada para A57 no host (`graphics/mesa/`): é o Vulkan/GL da interface e do Steam na trilha B.
- ❌ Vulkan acelerado **dentro** do Android: precisa de uma Mesa bionic (NDK) no overlay `/var/lib/waydroid/overlay/vendor/lib64/hw/`. Bloqueado na nuvem (NDK inacessível): pendência 2.4.
- ❓ Desempenho e estabilidade: só no aparelho (pendência 3.9).
