# RH Pack — onde parou

Decisões completas em `decisoes-v0.1.md`; testes no console em `testes.md`.

## Último prompt (18/12/2026): forwarders "todos" com os cinco .nsp (D-80)
- O segredo `PROD_KEYS` já existe: o run 50298456308 publicou `forwarders-todos` com os cinco, mas com
  nomes de espaço e colchetes. Agora cada um tem nome fixo (`RH-Emu.nsp`, `RH-Launcher.nsp`,
  `GeForce-NOW.nsp`, `Xbox-Cloud-Gaming.nsp`, `Moonlight.nsp`) e o workflow baixa o artefato publicado e
  falha se não tiver exatamente os esperados. Run 50300030032 verde; artefato conferido com os cinco
  (vale até 19/12 12:59).

## Próximo passo
1. O Rholow baixa `forwarders-todos` do run 50300030032 (ou roda de novo) e instala pelo DBI
   (`rhemu/docs/teste-final.md` seção 10), quando liberar testes no console.
2. Rodar o `build.py` com acesso às releases para gravar os SHA-256 de OpenNOW, green-nx e Moonlight no
   `packages.lock.json`.
3. Testes no console (`testes.md`), quando o Rholow liberar.

## Prompt anterior (18/12/2026): forwarders pelo GitHub Actions
- Feito: workflow `.github/workflows/forwarders.yml` (só manual; todos, rhemu, rhlauncher, geforcenow,
  xboxcloud, moonlight). Monta os `.nsp` com `tools/nsp_pack.py` (o hacBrewPack original não existe mais)
  e confere com o hactool; artefato de 1 dia, nunca release nem zip. Rodou com chave de teste: os cinco
  montados e conferidos (run 50294908597). Moonlight: padrão `Moonlight-Switch*.nro` (a v1.5.0 publica
  `Moonlight-Switch.nro`). `instalacao.md`, `testes.md` (seção 15) e o LEIA-ME do forwarder atualizados.
- Não feito: segredo `PROD_KEYS` (o proxy da sessão recusa a API de segredos e o conector do Drive só
  entrega a chave dentro da conversa). Detalhes e como criar: `rhemu/docs/pendencias.md` P-4.
