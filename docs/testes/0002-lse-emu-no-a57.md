# Teste 0002: LSE-Emu em 4 núcleos Cortex-A57 reais

**Por quê:** no Cortex-A57 *emulado*, o modo trap do LSE-Emu passou 20/20, mas o modo patch (mais rápido) quebrou em 10 de 20 execuções com 4 threads. Só o aparelho real diz se é bug do LSE-Emu ou do emulador. Enquanto isso, o RhOS usa o **modo trap**.

**Risco:** nenhum. O script compila dois programas pequenos numa pasta temporária, roda e grava o resultado em `rhos/logs/`. Não instala nada.

## Passo a passo no Switch

1. Precisa de `gcc`, `git` e rede (para baixar o LSE-Emu no commit fixado).
2. Na pasta do repositório:
   ```bash
   bash tools/device/teste-lse-emu.sh
   ```
3. Leva alguns minutos (40 execuções de 800.000 operações atômicas).

## O que me enviar

O arquivo `rhos/logs/teste-0002-*.txt`. O que importa nele:
- `sem LSE-Emu: rc=132`: confirma que o A57 não tem LSE;
- `modo=trap ... X/20` e `modo=patch ... Y/20`;
- os tempos de trap e patch, que medem o ganho real do modo patch.

## Decisão que o resultado permite

- Patch 20/20 no aparelho → o problema era do emulador; o modo patch pode ser ligado por jogo (`lse_emu_patch = true`).
- Patch com falhas no aparelho → bug real do LSE-Emu com várias threads; reporto ao autor com este estresse como reprodutor, e o RhOS fica no modo trap.
