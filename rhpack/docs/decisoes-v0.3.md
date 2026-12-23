# RH Pack v0.3 — decisões

Continuação de `decisoes-v0.2.md` (até D2-11). Numeração D3-1, D3-2...; cada prompt da v0.3 acrescenta a sua parte, na
sua seção. O que é só do RH-Emu fica em `rhemu/docs/decisoes.md` (D-108 em diante). Nada daqui foi publicado: a v0.3 só
sai no Prompt 6.

## Prompt 1: base leve, documentos em dia e Actions mais rápido (23/12/2026)

- **D3-1 — Estado de partida.** Release [v0.2](https://github.com/Rholow/rhos/releases/tag/v0.2) publicada (não é
  pré-release), tag `v0.2` no `6643a4c`, com `RH-Pack-v0.2.zip`, `RH-Pack-v0.2-microSD.zip` e os sete arquivos do RH
  Updater. Não há mais release nem tag `v0.1` (nem nenhuma outra tag). Último build do pack verde
  ([run 51453802539](https://github.com/Rholow/rhos/actions/runs/51453802539), o que publicou a v0.2) e último RH-Emu do
  `main` verde ([run 51446910558](https://github.com/Rholow/rhos/actions/runs/51446910558), `17eb174`).
- **D3-2 — Versão continua 0.2 no `packages.json` até o Prompt 6.** Como no D2-6: os builds de teste da v0.3 saem como
  `RH-Pack-v0.2*.zip` na pré-release `rhpack-teste` (título "RH Pack v0.2 (teste)"). Quem sobe para 0.3 (nome dos zips,
  rodapé do RH Boot, `version.json`, versões dos apps que mudarem) e publica é o Prompt 6; assim nada antes dele parece
  uma v0.3 pronta.
- **D3-3 — Documentos de entrada.** Cada pasta tem um `docs/ESTADO.md` (até 120 linhas: versão publicada, o que existe e
  onde, consoles, pendências abertas, regras e próximo passo). Os `PLANO.md` apontam para ele no topo e guardam o
  histórico. O `CLAUDE.md` da raiz manda ler os dois ESTADO antes de trabalhar, procurar decisões antigas com `grep`,
  não pedir confirmação e fazer `git pull --rebase`, commit e push no `main` ao fim de cada item; apagar e sobrescrever
  passa a ser livre, menos os branches antigos do RhOS e o Google Drive.
- **D3-4 — Falha do artefato dos forwarders (run 51425894882) e nome único.** Pelo log do job "Gerar forwarders (todos)":
  o `upload-artifact` terminou às 20:04:11,48 ("forwarders-v0.1 ... Artifact ID 17702096845") e, meio segundo depois, o
  `download-artifact` de conferência achou o artefato pelo nome mas o GitHub respondeu "No artifacts found for ID:
  17702096845". Não foi a limpeza: nenhum outro build rodava naquela hora, o `limpar` deste run tinha rodado antes do
  envio, e o `limpar` do run seguinte (51429171181, 20:19) ainda achou e apagou esse mesmo artefato. A causa é o GitHub
  ainda não entregar um artefato recém-finalizado (consistência atrasada). O job falhou, então o "Montar e conferir o
  pack" foi pulado; o run seguinte no mesmo commit passou. Correção: (1) todo download dos forwarders (o de conferência
  no `forwarders.yml` e o do pack no `build.yml`) tenta de novo depois de 20 s e de 60 s; (2) o artefato tem nome único,
  `forwarders-v<versão>-<run_id>-<tentativa>` (`forwarders-v<versão>-<app>-<run_id>-<tentativa>` para um app só), e o
  pack baixa pelo nome que o `forwarders.yml` devolve (`outputs.artefato`); (3) o `artefatos.py limpar` nunca apaga
  artefato de execução em andamento, de execução criada há menos de 2 horas, nem artefato enviado há menos de 2 horas.
