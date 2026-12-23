# RH Pack — onde parou

Decisões completas em `decisoes-v0.1.md`; testes no console em `testes.md`; auditoria em `auditoria-v0.1.md`.

## Prompt A (23/12/2026): auditoria e correções da v0.1 — feito
Itens feitos (cada um tem o seu commit "Prompt A, item N"):
- [x] 1. Auditoria completa (`auditoria-v0.1.md`)
- [x] 2. RH Updater sem enxergar as releases do RH Pack
- [x] 3. Forwarders e cota de artifacts
- [x] 4. Economia de minutos do Actions
- [x] 5. Arquivos de terceiros fixados numa lista só
- [x] 6. Consoles do RH-Emu lidos de um arquivo só
- [x] 7. LEIA-ME e documentação
- [x] 8. O resto da auditoria

Fechado em 23/12/2026: conferência 16/16, todos os testes certos e o
[build do `7139bb8`](https://github.com/Rholow/rhos/actions/runs/51358327569) verde, com a pré-release atualizada.

## O que o pack tem hoje
- **Release v0.1** publicada (23/12/2026, commit `f401256`, run 51274753429), sem as correções deste prompt. A
  pré-release `rhpack-teste` tem tudo e se atualiza sozinha a cada build verde do `main`.
- **RH-Emu:** a lista vem de `rhemu/consoles.json` ou, enquanto ele não existe, de `rhpack/consoles-reserva.json`. Rodam
  NES, Super Nintendo, Game Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega Drive, PlayStation e PSP.
- **Tudo no GitHub** (`tudo-no-github.md`), arquivos de terceiros fixados em `rhpack/terceiros.lock`, `meus-arquivos`
  versionada. Nada foi testado num console ainda.

## Próximo passo
1. **Prompt B** (pasta `rhemu`): o que está em `auditoria-v0.1.md`, "Para o Prompt B".
2. Publicar a versão com estas correções: **Actions → build → Run workflow**, `versao` = a escolhida (e a mesma no
   `packages.json`).
3. O Rholow testa no console uma vez só (`testes.md` e `rhemu/docs/teste-final.md`) e manda os problemas.
4. Só o Rholow: o que está em `auditoria-v0.1.md`, "Só o Rholow resolve" (cobrança, repositório público ou privado,
   quando rodar o workflow **forwarders**).

## Prompt anterior (18/12/2026): forwarders "todos" com os cinco .nsp (D-80)
- O segredo `PROD_KEYS` já existe: o run 50298456308 publicou `forwarders-todos` com os cinco, mas com
  nomes de espaço e colchetes. Agora cada um tem nome fixo (`RH-Emu.nsp`, `RH-Launcher.nsp`,
  `GeForce-NOW.nsp`, `Xbox-Cloud-Gaming.nsp`, `Moonlight.nsp`) e o workflow baixa o artefato publicado e
  falha se não tiver exatamente os esperados. Run 50300030032 verde; artefato conferido com os cinco
  (vale até 19/12 12:59).

## Prompt anterior (18/12/2026): forwarders pelo GitHub Actions
- Feito: workflow `.github/workflows/forwarders.yml` (só manual; todos, rhemu, rhlauncher, geforcenow,
  xboxcloud, moonlight). Monta os `.nsp` com `tools/nsp_pack.py` (o hacBrewPack original não existe mais)
  e confere com o hactool; artefato de 1 dia, nunca release nem zip. Rodou com chave de teste: os cinco
  montados e conferidos (run 50294908597). Moonlight: padrão `Moonlight-Switch*.nro` (a v1.5.0 publica
  `Moonlight-Switch.nro`). `instalacao.md`, `testes.md` (seção 15) e o LEIA-ME do forwarder atualizados.
- Não feito: segredo `PROD_KEYS` (o proxy da sessão recusa a API de segredos e o conector do Drive só
  entrega a chave dentro da conversa). Detalhes e como criar: `rhemu/docs/pendencias.md` P-4.
