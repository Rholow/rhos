# Forwarder do RH Launcher (preparação)

O `.nsp` do forwarder é gerado depois, pelo prompt 5b, e **nunca** entra no repositório nem no zip do
pack (`*.nsp` está no `.gitignore` e o `build.py` recusa o zip se achar um `.nsp` fora de
`atmosphere/hbl.nsp` e `atmosphere/contents/*/exefs.nsp`).

| Item | Valor |
|---|---|
| ID do título | `0552484C41000000` (decisão E4-7 em `rhpack/docs/decisoes-v0.1.md`) |
| Nome | RH Launcher |
| Autor | Rholow |
| Ícone | `icon.jpg` desta pasta (256×256 JPEG, gerado por `../gerar-icone.py`) |
| Aponta para | `sdmc:/hbmenu.nro` (o próprio RH Launcher) |

Aberto pelo forwarder, o RH Launcher roda como aplicativo (memória cheia), como no jogo fixo com R.

Para gerar: `python3 rhpack/tools/forwarder.py --keyset /caminho/da/prod.keys` (no PC, com devkitPro).
Base: `switchbrew/nx-hbloader` (`DEFAULT_NRO = sdmc:/hbmenu.nro`) + `The-4n/hacBrewPack`. Ver E5b em
`rhpack/docs/decisoes-v0.1.md` e a instalação em `rhpack/docs/instalacao.md`.
