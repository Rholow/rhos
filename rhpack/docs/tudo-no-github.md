# Tudo no GitHub

Regra: **nada roda no PC do Rholow**. Instalar ferramentas, compilar, testar, montar o pack e publicar são feitos
só no GitHub (Claude Code na nuvem e GitHub Actions). O único passo dele é baixar o zip da release e copiar na
raiz do microSD.

## O caminho no GitHub

| Para fazer | Onde |
|---|---|
| Gerar e testar o pack | push no `main` que mude algo do pack → workflow **build** → pré-release `rhpack-teste` |
| Publicar uma versão | tag `v0.3` (ou **Actions → build → Run workflow**, `versao` = `v0.3`) → release `v0.3`; depois, **limpeza** com `manter` = a versão nova |
| Os forwarders | já vêm nos dois zips, em `rhpack/instalar/`. Ficam no cache do Actions e só são feitos de novo quando algo deles muda (D3-5); aí o **build** chama o **forwarders** (só ele usa o segredo `PROD_KEYS`), baixa o artefato pelo nome devolvido (`forwarders-v<versão>-<run>-<tentativa>`, D3-4), guarda no cache e apaga o artefato depois de publicar (C11-4, C11-5) |
| Gerar os forwarders de novo, à parte | **Actions → forwarders → Run workflow → todos** → artefato `forwarders-v<versão>-<run>-<tentativa>` (baixe logo: um build seguinte apaga artefatos com mais de 2 horas) |
| Testar o RH-Emu | push em `rhemu/` → workflow **RH-Emu**; verde, ele chama o **build**, que só monta se o que vai no pack mudou e ainda não há build desse commit (D3-6) |
| Pôr arquivos seus no microSD | `rhpack/meus-arquivos/` no repositório (pelo site do GitHub: Add file → Upload files) → entram no `-microSD.zip`. Chaves, firmware, BIOS e jogos são recusados |

## Minutos do Actions

| Mudou | O que roda |
|---|---|
| só textos `.md`, `rhsteam/` | nada |
| só `rhemu/` | **RH-Emu** (testes, ~25 a 35 min); depois **um** **build** (~3 min) se o `rhemu.nro` mudou. Vários pushes seguidos no `rhemu/` dão um build só, no fim, quando o RH-Emu do último código termina verde (D3-6) |
| `rhpack/` | **build** (~3 min): compila só o app que mudou, o resto vem do cache, e os forwarders vêm do cache (D3-5) |
| `rhpack/` e `rhemu/` no mesmo push | **RH-Emu**; o build espera por ele e sai um só, já publicando a pré-release (D3-6) |
| `forwarders.yml` ou o que muda um forwarder | **build** com os forwarders de novo (~2 min a mais), uma vez; depois voltam a vir do cache |
| versão nova (tag ou Run workflow) | **build** (sempre monta); os testes do RH-Emu só se esse código ainda não passou |

Aceitar um arquivo de terceiros que mudou, ou subir a versão de um: `rhpack/tools/terceiros.py` (decisões C9-7 e C9-8).

## O que era feito no PC e o que ficou no lugar

| Onde estava | Passo antigo | Caminho novo |
|---|---|---|
| `rhpack/docs/instalacao.md`, "Publicar uma versão" | rodar `python3 rhpack/build.py` no PC e criar a release à mão, anexando 5 arquivos | workflow **build**, que cria a tag, a release e anexa tudo |
| `rhpack/docs/instalacao.md`, "À mão, pelo PC" | editar o `override_config.ini` no PC | o RH Setup faz; à mão, só edita um arquivo de texto no microSD (celular com leitor serve) |
| `rhpack/docs/PLANO.md`, próximo passo 2 | rodar o `build.py` à mão para gravar os SHA-256 | o workflow baixa das releases e confere os SHA-256 do `terceiros.lock` |
| `rhpack/docs/testes.md`, partes 9, 10 e 12 | compilar com `compilar.sh`, rodar `updater-pc.sh`, `logica-pc.sh` e `tela-pc.sh` no PC | os apps são compilados e os testes de lógica rodam no workflow **build** |
| `rhpack/docs/testes.md`, demais partes | "no PC" para olhar ou editar arquivo do microSD | "no leitor": só abrir ou copiar arquivo, nada é instalado nem rodado |
| `rhpack/docs/testes.md`, parte 11 | `RH Launcher [0552484C41000000].nsp` | `RH-Launcher.nsp`, já no zip em `rhpack/instalar/` |
| `rhpack/docs/teste-final.md`, parte 9 | rodar o workflow **forwarders**, baixar o artefato no mesmo dia e mandar pelo RH Transfer | nada: os cinco `.nsp` vêm no zip; só instalar pelo DBI |
| `rhpack/docs/como-instalar.md`, volta ao hekate oficial | "pelo PC" | só copiar e renomear arquivos no microSD, em qualquer leitor |
| `rhpack/docs/rhtransfer-notas.md` | extrair o `servir.rs` do backup no PC | não é necessário; app escrito do zero |
| `rhpack/docs/decisoes-v0.1.md`, E5b-3 e Pendências | gerar o forwarder no PC e enviar para `RhOS/forwarders` no Drive | workflow **forwarders** |
| `rhpack/tools/forwarder.py` | script para rodar no PC com a `prod.keys` | histórico: só avisa e sai; vale o `forwarders_ci.py` no Actions |
| `rhpack/build.py` | "Rode no PC (com API)", "no PC, instale pelo dkp-pacman", pasta `build/microsd` no PC | mensagens trocadas; gera o `-microSD.zip` no Actions |
| `rhpack/apps/rhlauncher/compilar.sh`, `rhsetup/compilar.sh` | "instale o switch-dev (PC)" | imagem oficial `devkitpro/devkita64` no Actions |
| `rhemu/docs/PLANO.md`, regras | "o código vai para `C:\RhOS\rhemu` no PC do dono" | o código fica no `main` |
| `rhemu/docs/compilar.md` | compilar em `C:\RhOS\rhemu` no Windows; Switch pelo `teste-s1.md` | Actions (PC, ARM64 pelo qemu, Windows pelo MinGW e Switch); os comandos do Windows ficam só de referência |
| `rhemu/docs/pendencias.md`, P-1, P-7, P-8 e P-9 | "no PC, à noite", `ctest` no Windows do dono, God of War no PC, `teste-s1.md` | P-1 fechada; P-7 espera um executor Windows no Actions; P-8 e P-9 ficam para o `teste-final.md` |
| `rhemu/docs/teste-fase1.md`, `teste-s1.md` | passo a passo em `C:\RhOS\rhemu`, com nxlink | histórico (aviso no topo); vale o `teste-final.md` |
| `rhemu/docs/medir-fps.md` | "Pegar os números no PC" | opcional; só abrir um texto do cartão |

Continuam citando PC, e está certo: o **Sunshine** do Moonlight (é o PC que transmite os jogos; o Rholow instala por
conta própria se quiser usar) e o programa de PC do SysDVR, também opcional.
