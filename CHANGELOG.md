# Changelog

Formato baseado em [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/). Versões: 2.5.x para correções, 2.6.0 quando Steam e APK estiverem estáveis.

## [Não lançado]

### Adicionado
- Pesquisa de kernel, Steam ARM64 no A57, GPU no Android, componentes-base e base do sistema (`docs/pesquisa/`).
- ADR 0001 (base Fedora 44 bootc) e ADR 0002 (kernel L4S 4.9 + linux-nx experimental).
- `manifest/components.yaml` com as fontes-base fixadas por commit e `tools/fetch-sources.sh`.
- `system/power/rhos-power`: perfis Economia/Equilibrado/Desempenho com os tetos de fábrica como trava; troca de teto da GPU pelo dock. Testado com sysfs simulado; **ainda não testado no aparelho**.
- `tools/collect-logs.sh`: coleta de diagnóstico só leitura para os 4 erros conhecidos.
- `docs/otimizacao/plano.md`: plano de otimização de todos os componentes.

## [2.5.0]
- Versão em campo antes deste repositório (kernel `4.9.141-g29d4f3430fe5`, LineageOS 22.2 nx). O código ainda não foi trazido para cá.
