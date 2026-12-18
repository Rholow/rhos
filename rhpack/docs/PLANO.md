# RH Pack — onde parou

Decisões completas em `decisoes-v0.1.md`; testes no console em `testes.md`.

## Último prompt (18/12/2026): GeForce NOW, Xbox Cloud Gaming e Moonlight (etapa 7)
- Feito: os três no `packages.json` (OpenNOW-Switch, green-nx, Moonlight-Switch, releases originais),
  no RH Launcher (nomes do RH + aviso de app pesado), no RH Updater (`updater.ini`), Title IDs dos
  forwarders escolhidos (E7-4), LEIA-ME parte 15 e `testes.md` parte 14.
- Não feito nesta sessão: baixar os `.nro` e gravar os SHA-256 no lock (downloads do GitHub fechados
  na sessão, E7-1/C7-8).

## Próximo passo
1. Próximo prompt: workflow que gera os `.nsp` dos forwarders (GeForce NOW `0552484C47000000`,
   Xbox Cloud Gaming `0552484C58000000`, Moonlight `0552484C4D000000`; base em `tools/forwarder.py`).
2. Rodar o `build.py` com acesso às releases para gravar os SHA-256 dos três no `packages.lock.json`.
3. Testes no console (`testes.md`), quando o Rholow liberar.
