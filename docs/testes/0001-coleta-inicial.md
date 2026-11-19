# Teste 0001: coleta inicial no RhOS 2.5.0 (só leitura)

**Objetivo:** confirmar ou derrubar as hipóteses dos 4 erros (GPU/tela, Bluetooth, Steam, Android) **sem mudar nada** no aparelho.
**Risco:** nenhum. O script só lê o sistema e grava arquivos em `rhos/logs/` no cartão.

## Passo a passo no Switch

1. Copie a pasta `tools/` deste repositório para o Switch (por `git clone`, por cabo ou pelo próprio cartão).
2. Abra um terminal no RhOS e rode:
   ```bash
   sudo bash tools/collect-logs.sh
   ```
3. Antes de rodar, se possível, **reproduza cada erro** uma vez: abra algo que falha na tela, tente parear um controle BT, tente abrir a Steam, tente abrir um APK. Assim os logs pegam a falha.
4. O script mostra no fim: `pronto: .../rhos/logs/coleta-AAAAMMDD-HHMMSS.tar.gz`.

## O que me enviar

- O arquivo `coleta-*.tar.gz` (por exemplo, anexado aqui na conversa ou colocado em `docs/benchmarks/` num commit seu).
- Uma frase por erro: o que você fez e o que apareceu na tela.

## Também me diga, se souber

- Qual distribuição o RhOS 2.5.0 usa (está em `base/release.txt` da coleta).
- Qual compositor a interface usa (a coleta tenta detectar em `gpu-compositor-processos.txt`).

## Rollback

Não há o que desfazer. Para apagar a coleta: remova `rhos/logs/coleta-*` do cartão.
