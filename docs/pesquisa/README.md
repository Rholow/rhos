# Pesquisa

Documentos de pesquisa do RhOS. Nenhum deles toma decisão: cada um termina com uma recomendação e os riscos, para aprovação.

| Documento | Assunto |
|---|---|
| [kernel-A-vs-B.md](kernel-A-vs-B.md) | Kernel atual (LineageOS 4.9) × L4S 4.9 × mainline linux-nx 7.4, com matriz de requisitos e estatísticas medidas nos repositórios |
| [steam-arm64-a57.md](steam-arm64-a57.md) | SIGILL do Steam ARM64 sem LSE, LSE-Emu, Switchdeck, Proton para A57 |
| [android-gpu.md](android-gpu.md) | Como dar GPU de verdade ao Android em contêiner no Tegra |
| [componentes-base.md](componentes-base.md) | O melhor repositório-base para cada camada do RhOS |
| [video.md](video.md) | Vídeo (YouTube) na trilha B: software agora, NVDEC por hardware com o FFmpeg nvtegra portado |
| [base-do-sistema.md](base-do-sistema.md) | Qual distribuição e forma de atualização usar como base (Fedora bootc × Debian × do zero) |

A lista fixada (URL, commit, licença) de todos os componentes está em [`manifest/components.yaml`](../../manifest/components.yaml).
Para baixar as fontes: `tools/fetch-sources.sh --list` e depois `tools/fetch-sources.sh --track A2` (ou `B`).
