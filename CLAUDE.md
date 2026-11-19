# RhOS (Rholow OS): instruções para sessões do Claude Code

Sistema operacional próprio para o **Nintendo Switch OLED** (HEG-001, Tegra X1+ "Mariko" / T210B01, GPU Maxwell GM20B, 4 GB LPDDR4X), iniciado pelo Hekate a partir do microSD. Versão em campo: **2.5.0**.

## Regras invioláveis

1. **Não tocar** em Horizon OS, NAND, emuMMC, Atmosphère nem Hekate. O RhOS vive no microSD. Qualquer script que grave fora da partição/pasta do RhOS (inclusive `bootloader/ini/` do Hekate) precisa de **confirmação explícita** do dono.
2. **Sem overclock.** Tetos: CPU 1020 MHz; GPU 460,8 MHz portátil / 768 MHz dock; EMC 1600 MHz. Perfis abaixo disso são permitidos. Os perfis padrão do `nvpmodel` do L4S passam desses tetos e **não** podem ser usados.
3. Nada de credenciais, tokens ou chaves no repositório.
4. Binários proprietários (cliente Steam, BSP NVIDIA, firmware Broadcom, GApps, imagens Android) **nunca** entram no Git: só por script de fetch com hash, documentando origem e licença.
5. Respeitar licenças; manter `THIRD_PARTY.md` (gerado de `manifest/components.yaml`).
6. Mudanças pequenas e reversíveis: um problema por branch e por commit, sempre com rollback documentado.
7. **Não inventar números.** FPS, RAM, temperatura e boot só valem medidos no aparelho; até lá, escrever "a medir".

## Decisões aceitas

- `docs/adr/0001-base-fedora-bootc.md`: userspace Fedora 44 imutável (bootc/rpm-ostree), pacotes do Switch da COPR `linux4switch/l4s`.
- `docs/adr/0002-kernel-l4s-4.9.md`: kernel `l4t-community/kernel/l4t-kernel-4.9` (fedora-dev) + BSP NVIDIA r32.7.6; `linux-nx` 7.4 como trilha experimental.

## Estrutura

```
manifest/components.yaml   fontes-base fixadas por commit (+ licença, papel, status)
system/power/              rhos-power (perfis de energia com tetos de fábrica) + unit + regra udev do dock
tools/fetch-sources.sh     baixa as fontes do manifesto em sources/ (ignorado pelo Git) e confere os commits
tools/collect-logs.sh      coleta de diagnóstico SÓ LEITURA no aparelho -> rhos/logs/ no cartão
tools/tests/               testes que rodam fora do aparelho (ex.: test-rhos-power.sh com sysfs simulado)
docs/pesquisa/             pesquisas (kernel, Steam, GPU Android, componentes, base)
docs/adr/                  decisões
docs/otimizacao/plano.md   plano de otimização de TODOS os componentes (P0/P1/P2)
docs/testes/               roteiros de teste para rodar no Switch
docs/benchmarks/           medições antes/depois (só dados medidos)
```

Planejado (ainda não existe): `image/` (Containerfile bootc do RhOS), `kernel/` (fragmento de config + patches), `services/` (runtime-manager, app-center, steam-services, steam-runtime), `android/`, `ui/` (código atual do RhOS, a ser trazido pela sessão local).

## Comandos

```bash
tools/fetch-sources.sh --list            # lista as fontes
tools/fetch-sources.sh --track A2        # baixa a trilha principal (+ comuns)
tools/fetch-sources.sh --only box64      # uma fonte
tools/tests/test-rhos-power.sh           # testes do rhos-power
tools/gen-third-party.sh > THIRD_PARTY.md
sudo tools/collect-logs.sh               # NO SWITCH: coleta só leitura
```

## Forma de trabalho

- Sem acesso ao aparelho na nuvem: para tudo que exige o Switch, entregar **script com rollback + roteiro em `docs/testes/` + coleta de logs**. O dono roda e devolve `rhos/logs/`.
- Ao fim de cada fase: resumo curto (o que mudou, o que testar, o que ficou pendente) e atualização do `CHANGELOG.md`. Versão: 2.5.x para correções, 2.6.0 quando Steam e APK estiverem estáveis.
- Marcar sempre ✅ confirmado (fonte primária) × 🟡 hipótese × ❓ a medir.
