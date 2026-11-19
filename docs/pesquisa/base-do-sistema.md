# Base do sistema RhOS (userspace + forma de atualização)

> Pesquisa de 2026-11-19. ✅ confirmado (README/código lido) · 🟡 hipótese · ❓ a medir no aparelho.
> **Proposta para aprovação. Nada foi migrado.** Ainda não sei sobre qual distribuição o RhOS 2.5.0 está montado.

## Opções avaliadas

| Opção | Repositório-base | Atualização | Pacotes do Switch | Atividade | Esforço |
|---|---|---|---|---|---|
| **1. Fedora 44 imutável (bootc/rpm-ostree)** | `gitlab.com/l4t-community/gnu-linux/switch-bootc` | ✅ **atômica, com rollback** (ostree) | ✅ COPR `linux4switch/l4s`: kernel, BSP NVIDIA r32.7.6, Mesa com patches, Box64, Switchdeck | ✅ muito ativa (COPR atualizada em nov/2026) | Médio |
| 2. Debian trixie | `gitlab.com/l4t-community/gnu-linux/l4s-debian` | apt (mutável) | ✅ os mesmos artefatos (kernel, BSP r32.7.6, configs) + **virglrenderer com Venus funcionando no Vulkan do L4T** | ✅ ativa (nov/2026) | Médio |
| 3. Fedora 44 mutável (imagem clássica) | `jet-factory` | dnf (mutável) | ✅ COPR | ✅ | Baixo, mas é o modelo que o próprio L4S está substituindo |
| 4. Do zero (Yocto/Buildroot) | — | à escolha | ❌ tudo recompilado à mão | — | **Muito alto** |
| 5. Ubuntu L4T (Switchroot) | `switchroot/*` | apt | 🟡 repositórios Switchroot com última atividade em 2023-2024 | baixa | Médio |

O que pesou:
- ✅ O `switch-bootc` documenta por que **não** usar Yocto: os RPMs da COPR exigem a glibc e os nomes de pacote do Fedora, e "toda a pilha de desktop e GPU teria de ser recompilada". Isso vale igualmente para o RhOS.
- ✅ A cadeia de boot do `switch-bootc` respeita a regra nº 1: Hekate → ATF + U-Boot → ostree no ext4 do microSD. O Hekate só carrega ATF e U-Boot; NAND e Horizon não são tocados.
- ✅ O `switch-bootc` já tem a camada `Containerfile.switchdeck` (Steam + Proton). O README do Switchdeck diz que o FSync "só funciona no Fedora 44".
- ✅ Os backports do kernel L4S 4.9 (pidfd, clone3, nova API de mount, cgroup v2) existem justamente para rodar o **systemd e o userspace modernos do Fedora** sobre o 4.9.
- ✅ O Debian do L4S tem **Venus (virgl Vulkan) funcionando no driver Vulkan do L4T**. Esse é um ingrediente do caminho P2 de GPU para o Android (ver `android-gpu.md`).

## Recomendação

**Base: Fedora 44 imutável, derivado do `switch-bootc`, com a imagem RhOS como uma camada própria.**

```
FROM fedora-bootc (oficial)
 └─ pacotes L4S da COPR: kernel (A2: L4S 4.9), nvidia-l4t-bsp 32.7.6, switch-l4t-configs
     └─ camada RhOS (nossa): UI RhOS, Runtime Manager, Steam Services/Runtime, Loja, Waydroid, perfis de energia
```

Por que essa é a melhor forma de "criar o RhOS de verdade":
1. **O RhOS é dono da imagem** (Containerfile, pacotes, serviços, UI) sem manter uma distribuição inteira.
2. **Atualização atômica com rollback.** A aba Atualizações passa a ter "voltar para a versão anterior" de verdade, coerente com a regra nº 6.
3. **Trocar de kernel vira trocar um pacote.** O kernel A2 e o kernel B vêm do mesmo grupo e da mesma COPR. A trilha B é uma variante da imagem, não um sistema novo.
4. **Reaproveita o que já foi provado no Switch:** BSP, Mesa, Box64 e Switchdeck.

**Segunda opção:** Debian trixie (l4s-debian), se a medição mostrar que o Fedora consome RAM ou tempo de boot demais ❓, ou se o Venus for o caminho escolhido para a GPU do Android.

## Riscos

- O consumo de RAM, o tempo de boot e o tamanho da imagem do Fedora bootc **não foram medidos** ❓. Medir antes e depois, como manda a Fase 3.
- O `composefs` fica desligado (o kernel 4.9 não tem EROFS). Usa-se o overlayfs clássico, documentado pelo `switch-bootc`.
- O driver X da NVIDIA exige **Xorg 1.20.14** fixado (ABI 24). Se a UI do RhOS usar Wayland, é preciso aplicar as correções de scanout do MithraUI.
- O ciclo de 6 meses do Fedora exige acompanhar cada versão nova.
- Kernel, BSP e imagem dependem essencialmente de um mantenedor (Azkali). Mitigação: fixar tudo em `manifest/components.yaml` e manter cópias das fontes.

## Fontes (acessadas em 2026-11-19)

- https://gitlab.com/l4t-community/gnu-linux/switch-bootc (README)
- https://gitlab.com/l4t-community/gnu-linux/l4s-debian (README, branch testing)
- https://gitlab.com/l4t-community/gnu-linux/fedora-copr/l4s-bsp (`l4s-bsp-32.7.6.spec`)
- https://github.com/SildurFX/Switchdeck (README: FSync só no Fedora 44)
- https://gitlab.com/l4t-community/kernel/l4t-kernel-4.9 (backports de pidfd, clone3, mount API e cgroup v2, nov/2026)
