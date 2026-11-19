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

Tudo acima foi testado só com sysfs simulado (62 testes); **nada foi testado no aparelho ainda**.

## [2.5.0]
- Versão em campo antes deste repositório (kernel `4.9.141-g29d4f3430fe5`, LineageOS 22.2 nx). O código ainda não foi trazido para cá.
