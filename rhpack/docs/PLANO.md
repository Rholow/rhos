# RH Pack — onde parou

Decisões completas em `decisoes-v0.1.md`; testes no console em `testes.md`; auditoria em `auditoria-v0.1.md`.

## Prompt A (23/12/2026): auditoria e correções da v0.1 — em andamento
Itens feitos (cada um tem o seu commit "Prompt A, item N"):
- [x] 1. Auditoria completa (`auditoria-v0.1.md`)
- [x] 2. RH Updater sem enxergar as releases do RH Pack
- [x] 3. Forwarders e cota de artifacts
- [x] 4. Economia de minutos do Actions
- [x] 5. Arquivos de terceiros fixados numa lista só
- [x] 6. Consoles do RH-Emu lidos de um arquivo só
- [ ] 7. LEIA-ME e documentação
- [ ] 8. O resto da auditoria

## Prompt 8 (22/12/2026): prompt 8, fechamento da v0.1 — feito, release publicada
- **Tudo no GitHub:** nada roda no PC do Rholow (`tudo-no-github.md`). `meus-arquivos` versionada.
- **Workflow `build`** (`.github/workflows/build.yml`): push no `main` atualiza a pré-release `rhpack-teste`; tag
  `v*` (ou Run workflow com `versao`) publica a versão e apaga a pré-release. Só publica com os testes dos apps, o
  `testar-ci.sh` do RH-Emu, a checagem dos zips e o `tools/conferir.py` verdes.
- **Release v0.1** (23/12/2026, commit `f401256`, run 51274753429): `RH-Pack-v0.1-microSD.zip` (o que o Rholow baixa), `RH-Pack-v0.1.zip` e os arquivos do RH Updater.
- RH-Emu com NES, SNES, Game Boy, Game Boy Color, Master System, Game Gear e Mega Drive,
  Game Boy Advance e PlayStation (S4b completa).
- Correções e escolhas: `decisoes-v0.1.md`, C8-1 em diante. Nada foi testado num console ainda.

## Próximo passo
1. O Rholow testa a v0.1 no console (`testes.md` e `rhemu/docs/teste-final.md`) e manda os problemas.
2. Forwarders: **Actions → forwarders → Run workflow → todos**. Se falhar em "Publicar como artefato" com "quota",
   a cota de artifacts da conta ainda está cheia (C8-6, C9-5).
3. Decidir se o `Rholow/rhos` (ou um repositório só de releases) fica público: sem isso o RH Updater não enxerga as
   partes do RH Pack (C8-12).
4. v0.2: consoles novos do RH-Emu conforme a S4b avança (LEIA-ME parte 12, `pastas_vazias` do `packages.json`,
   `RH-Emu-avisos.txt`), `versao` no `packages.json` e tag `v0.2`.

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
