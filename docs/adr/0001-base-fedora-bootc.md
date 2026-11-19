# ADR 0001: base do sistema = Fedora 44 imutável (bootc/rpm-ostree)

- **Status:** aceita
- **Data:** 2026-11-19
- **Decisão de:** dono do projeto (Rholow), com base em `docs/pesquisa/base-do-sistema.md`

## Contexto

O RhOS deve ser um sistema próprio para o Switch OLED, não um LineageOS modificado. Precisamos de um userspace com systemd, PipeWire, BlueZ, NetworkManager, Waydroid, Box64/FEX e Proton, e que funcione com o driver NVIDIA L4T do kernel 4.9.

## Decisão

- Userspace: **Fedora 44**, entregue como **imagem bootc/rpm-ostree** (atualização atômica, com rollback).
- Pacotes específicos do Switch vêm da COPR pública `linux4switch/l4s`: kernel, BSP NVIDIA r32.7.6, configs, Box64, Switchdeck.
- O RhOS é uma **camada própria** sobre isso: `image/Containerfile`, serviços em `system/` e `services/`, e a UI em `ui/`.
- O projeto `l4t-community/gnu-linux/switch-bootc` é **referência** de arquitetura. Ele não tem arquivo de licença, então **nenhum código dele é copiado**; escrevemos o nosso.

## Alternativas descartadas

- Debian trixie (`l4s-debian`): fica como segunda opção se o Fedora se mostrar pesado demais na medição.
- Yocto/Buildroot do zero: exigiria recompilar a pilha gráfica, o Steam e o Box64 inteiros.
- Ubuntu L4T do Switchroot: pouca atividade desde 2023-2024.

## Consequências

- (+) Rollback de verdade na aba Atualizações; build reproduzível a partir de um Containerfile.
- (+) Trocar para o kernel mainline (ADR 0002, trilha B) é trocar pacotes, não o sistema.
- (−) O driver X da NVIDIA exige o **Xorg 1.20.14** (ABI 24) da COPR. Uma UI Wayland exige as correções de scanout documentadas pelo MithraUI.
- (−) O `composefs` fica desligado, porque o kernel 4.9 não tem EROFS.
- (−) RAM, tempo de boot e tamanho da imagem: **a medir** antes e depois (`docs/benchmarks/`).

## Rollback desta decisão

Enquanto o RhOS 2.5.0 atual não for substituído no cartão, não há nada a desfazer. A imagem nova usa uma entrada própria no Hekate e uma pasta própria em `switchroot/`.
