# RH Pack — estado atual (resumo)

**Este arquivo é o resumo.** Os detalhes ficam nos arquivos de decisões (`decisoes-v0.1.md` até C11-11,
`decisoes-v0.2.md` até D2-11, `decisoes-v0.3.md` de D3-1 em diante e a seção "Correção emuNAND", CE-1 em diante) e no `PLANO.md`. Decisões antigas: procure com
`grep` (ex.: `grep -n "C9-11" rhpack/docs/decisoes-v0.1.md`), sem ler os arquivos inteiros. O RH-Emu tem o seu em
`rhemu/docs/ESTADO.md`. Última atualização: 24/12/2026 (Prompt 2 da v0.3).

## Versão publicada

- **v0.2**, publicada em 23/12/2026: [release](https://github.com/Rholow/rhos/releases/tag/v0.2), tag `v0.2` no commit
  `6643a4c`. Arquivos: `RH-Pack-v0.2-microSD.zip` (o que o Rholow baixa), `RH-Pack-v0.2.zip` e os sete do RH Updater
  (`RH-Boot.zip`, `RH-Launcher.nro`, `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip`, `rh-aprovados.ini`).
- Não existe mais v0.1 (release e tag apagadas pelo `limpeza.yml`, D2-11).
- `rhpack/packages.json` continua com `"versao": "0.2"` até o Prompt 6, que sobe para 0.3 e publica (D3-2).
- Pré-release `rhpack-teste`: atualizada por todo build do `main` que muda o pack; zips com o nome da versão do
  `packages.json` (hoje `RH-Pack-v0.2*.zip`).
- Última pré-release: `73badeb` (Prompt 2 da v0.3), [run 51562710048](https://github.com/Rholow/rhos/actions/runs/51562710048),
  conferência 20/20; zips com 283 entradas (96,5 MB).

## O que existe e onde fica

| O quê | Onde |
|---|---|
| RH Boot (hekate 6.5.6 com menu próprio, emuNAND, Desligar) | `rhpack/apps/rhboot` (sai `payload.bin` e `nyx.bin`) |
| RH Launcher 0.3.0 (menu de apps, RH Updater, aba Ajustes com o Relatório do teste, D3-15) | `rhpack/apps/rhlauncher` (sai `hbmenu.nro`) |
| RH Transfer 0.2.0 (enviar pelo navegador; Jogos, BIOS e Nuvem do RH-Emu; Pegar do console, D3-12 a D3-14 e D3-18) | `rhpack/apps/rhtransfer` |
| RH Setup 0.2.0 (primeira configuração: tema, perfil, app fixo e Nuvem do RH-Emu pelo celular, D3-17) | `rhpack/apps/rhsetup` |
| Código comum dos apps (o `nuvem.ini`: ler, conferir e gravar) | `rhpack/apps/comum` |
| RH-Emu 0.2.0 | `rhemu/` (ver `rhemu/docs/ESTADO.md`) |
| Montagem do zip | `rhpack/build.py`; lista de componentes em `rhpack/packages.json` |
| Arquivos fixos por cima do pack | `rhpack/sd-overlay/`; os do dono em `rhpack/meus-arquivos/` (só no `-microSD.zip`) |
| Terceiros fixados por SHA-256 | `rhpack/terceiros.lock`: `itens` (19 releases do GitHub: Hekate, Atmosphère, Horizon OC, Ultrahand, nx-ovlloader, DBI PT-BR e config, MissionControl, NXThemes Installer, sys-ftpd-light, Homebrew App Store, PortNX, JKSV, sys-con, SysDVR, Status Monitor, OpenNOW, green-nx, Moonlight-Switch), `ferramentas` (nx-hbloader, hactool), `imagens` (devkita64, devkitarm), `temas` (5 do Themezer) |
| Créditos e licenças | `rhpack/licencas/` |
| Ferramentas do build | `rhpack/tools/`: `terceiros.py`, `conferir.py` (conferência do pack), `decidir.py` (o que o build faz), `artefatos.py`, `forwarders_ci.py` + `nsp_pack.py` (os .nsp), `consoles.py`, `patch_hoc_kip.py`; testes em `rhpack/tools/testes/*_teste.py` |
| Scripts da raiz | `tools/compilar.sh`, `tools/chaves-cache.sh` (chaves do cache), `tools/preparar-nuvem.sh`, `tools/preparar-testes.sh`, `tools/testar-rhemu.sh` |
| Teste no console (único) | `rhpack/docs/teste-final.md` (detalhe em `testes.md` e `rhemu/docs/teste-final.md`) |
| Caminho tudo no GitHub | `rhpack/docs/tudo-no-github.md` |

### Workflows (`.github/workflows`)

- **build.yml** — compila o que mudou (o resto vem do cache), monta, confere (`conferir.py`, 20 itens, logs sem chave, nuvem.ini e cliente do Google fora dos zips)
  e publica: push no `main` que mude o pack → pré-release `rhpack-teste`; tag `v*` ou Run workflow com `versao` →
  release. Também roda quando o RH-Emu termina verde. **Um build por commit** (D3-6): no push e no fim do RH-Emu, não
  monta se o RH-Emu do código ainda roda (ele chama o build quando terminar) ou se um build mais velho do mesmo commit já
  montou; o Run workflow sempre monta. Sem concurrency por job; só o Publicar tem grupo (`rhpack-publicar`).
- **forwarders.yml** — os 5 `.nsp` (RH-Emu, RH Launcher, GeForce NOW, Xbox Cloud Gaming, Moonlight) com o segredo
  `PROD_KEYS`. Os `.nsp` ficam no cache do Actions (chave `forwarders` do `tools/chaves-cache.sh`, só do que muda um
  forwarder; D3-5): o build só chama este workflow quando ela muda. Artefato com nome único,
  `forwarders-v<versão>-<run>-<tentativa>`, baixado com nova tentativa (D3-4). A conferência liga cada `.nsp` ao Title
  ID lido pelo hactool no run que o gerou. Os 5 vão em `rhpack/instalar/` nos dois zips (C11-4).
- **rhemu.yml** — compila e testa o RH-Emu (PC, ARM64 pelo qemu, Windows e Switch).
- **limpeza.yml** — só manual: apaga versões antigas, artefatos e caches velhos (D2-11).

## Consoles do RH-Emu (lidos do `rhemu/consoles.json`)

- **Prontos (15):** NES, Super Nintendo, Game Boy, Game Boy Color, Game Boy Advance, Master System, Game Gear, Mega
  Drive, PlayStation, PlayStation 2, PSP, Nintendo 64, Nintendo DS, Dreamcast e Saturn.
- **(em breve) (1):** Nintendo 3DS, na v0.4.

## Pendências abertas

- **T-1** — Nada foi testado num console: o Rholow faz o teste único com `teste-final.md` e manda a lista e os logs.
- **R-1** — Cobrança do Actions (auditoria-v0.1.md): só o Rholow resolve, se voltar a faltar minuto.
- **R-2** — Repositório público: o dono decide se fica privado no fim (o RH Updater continua funcionando, C11-10).
- **E-1** — Correção emuNAND no RH Boot: **feita** (`decisoes-v0.3.md`, CE-1 a CE-7; entra na v0.3). Falta só o
  console: `teste-final.md`, parte 1, os dois itens "(novo na v0.3)", com o log `rhpack/logs/rhboot-emunand.txt`.
- **E2.4-5** — um `nyx.bin` do hekate oficial da mesma versão ainda é carregado (anotado, sem mudança).
- **E4-5** — confirmar o nome do `.nro` do OlympusPort no `pesados.txt` quando existir.
- **P-12** (RH-Emu) — **feita no Prompt 2**: RH Transfer com os destinos do RH-Emu e o "Pegar do console" (D3-12 a
  D3-14); falta só o console (`teste-final.md`, parte 6v3).
- **N-1** — O `nuvem.ini` e a tela do RH Setup só foram testados no PC (servidor de verdade, celular de mentira): falta o
  console e um celular de verdade (`teste-final.md`, partes 6v3 e 7v3, passo 7).

## Regras que valem sempre

- Nada roda no PC do Rholow; nada é testado no Switch pela nuvem: o que precisa de console vai para `teste-final.md`.
- Nunca chaves (`prod.keys` e outras), firmware, BIOS, jogos, backups da NAND, número de série nem o cliente do Google
  (ID e chave secreta) no repositório, logs, artefatos, cache, release ou zip. O `nuvem.ini` nunca entra no zip, nem
  vazio, e o RH Updater nunca mexe nele (D3-16); valores de teste do Google sempre montados em pedaços. Nunca sigpatches nem sys-patch. Nada de loja de jogos comerciais.
- Nenhum `.nsp` na release nem solto: só os 5 forwarders, dentro dos dois zips (C11-4).
- Terceiros só da página original no GitHub (os temas, do Themezer), com SHA-256 no `terceiros.lock` e licença
  conferida.
- Builds em `rhpack/build`, fora do git. Não mudar a visibilidade do repositório.
- Não pedir confirmação: decidir, anotar no `decisoes-v0.3.md` e seguir. Ao fim de cada item: `git pull --rebase`,
  commit e push no `main`.
- Depois de cada release nova, rodar o `limpeza.yml` com a versão nova.

## Próximo passo

A **v0.3**, em prompts (lista no `PLANO.md`): Correção emuNAND (feita); Prompt 1 (base e Actions; feito); Prompt 2 (terceiros, RH
Boot, RH Transfer, relatório e nuvem.ini; feito, D3-9 a D3-18); Prompt 3 (S7 inteira do RH-Emu; feito); Prompt 4 (PS2 e PSP; feito);
Prompt 5 (N64, DS, Dreamcast e Saturn; feito, e o 3DS ficou para a v0.4). **Falta o Prompt 6** (juntar e publicar a v0.3).
