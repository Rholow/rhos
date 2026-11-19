# Changelog

Formato baseado em [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/). Versões: 2.5.x para correções, 2.6.0 quando Steam e APK estiverem estáveis.

## [Não lançado]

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

### Corrigido
- O kernel L4S 4.9 **não** tem binderfs (a linha do defconfig não corresponde a nenhuma opção); matriz de requisitos corrigida (A2: 20,5/24).
- nvgpu do L4S: a branch certa é `linux-3.4.0-r32.5` (manifesto).

Tudo acima foi testado só com sysfs simulado (62 testes); **nada foi testado no aparelho ainda**.

## [2.5.0]
- Versão em campo antes deste repositório (kernel `4.9.141-g29d4f3430fe5`, LineageOS 22.2 nx). O código ainda não foi trazido para cá.
