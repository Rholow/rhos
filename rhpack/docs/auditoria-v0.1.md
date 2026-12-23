# Auditoria da v0.1 (Prompt A, 23/12/2026)

Feita na nuvem sobre o commit `e4faa69`: apps compilados com o devkitPro, pack montado com o `build.py`,
`conferir.py`, testes dos apps e a árvore do zip olhada arquivo por arquivo. Os números de linha são desse commit.
Nada foi testado num console. Situação: **A** = aberto, **OK (item N)** = corrigido no item N deste prompt,
**B** = fica para o Prompt B (pasta `rhemu`, que este prompt só lê), **R** = só o Rholow resolve.

## O que está certo

| Pedido | Conferido |
|---|---|
| `payload.bin` = RH Boot | sim (marca `RHBT`, 111.832 bytes), igual em `bootloader/update.bin` e `atmosphere/reboot_payload.bin` |
| hekate oficial de reserva | `bootloader/payloads/hekate_oficial.bin`, igual ao da release v6.5.6 |
| Menu do RH Boot | NAND original, Criar emuNAND / Entrar na emuNAND, Usar padrão (3 s, VOL- cancela) e Avançado |
| Bloqueio da Nintendo só na emuNAND | `atmosphere/hosts/emummc.txt` (sem `default.txt`) e `blank_prodinfo_emummc=1` no `exosphere.ini` |
| Horizon OC | perfil Original com o UV do pack, um `hoc.kip` para OLED e Lite, RAM em 1600 MHz |
| MissionControl e sys-con | ligados (`boot2.flag` presente) |
| sys-ftpd-light | desligado, sem usuário nem senha |
| NXThemes e RH Transfer | fixos no topo do RH Launcher |
| `override_config.ini` | `!R` |
| RH-Emu | `rhemu.nro`, `rhemu.ini` e pastas vazias (falta a do PSP, achado 1) |
| OpenNOW, green-nx, Moonlight | no pack, no RH Launcher e no RH Updater |
| Proibidos | nenhuma chave, firmware, BIOS, jogo, sigpatch ou sys-patch; os 8 `.nsp` são os do Atmosphère e dos sysmodules |
| Segredos no git | nenhum, em nenhum branch nem no histórico (nomes de arquivo e conteúdo) |

Testes: RH Launcher 36/36, RH Updater 79/79, RH Setup e RH Transfer certos, telas dos três geradas, compilação dos
cinco apps sem erro. O RH Boot não tinha teste automático no repositório (achado 20, resolvido no item 8).

## Achados

| # | Onde | O que está errado, falta ou dá para melhorar | Situação |
|---|---|---|---|
| 1 | `rhemu/src/core/sistemas.cpp:46`, `rhpack/packages.json:5`, `rhpack/sd-overlay/LEIA-ME.txt:210` | O PSP já roda, mas o pack não traz `switch/rhemu/jogos/psp`, o LEIA-ME diz "(em breve)" e a conferência não cobra. N64, DS e 3DS nem aparecem no texto. | OK (item 6) |
| 2 | `rhpack/tools/conferir.py:129` | A leitura da tabela de consoles não vê o Nintendo DS (`arm946e-s` tem hífen). | OK (item 6) |
| 3 | `rhpack/packages.json:5`, `rhpack/tools/conferir.py:122`, `LEIA-ME.txt:203-223` | A lista de consoles está escrita à mão em três lugares; foi assim que o PSP ficou para trás. | OK (item 6) |
| 4 | `rhlauncher/source/updater.c:495`, `github.c:75` | Sem enxergar as releases do RH Pack, os cinco componentes do RH dão erro. | OK (item 2) |
| 5 | `rhlauncher/source/updater.c:509-514` | Atmosphère e Horizon OC ficam "Travado" pelo mesmo motivo, sem mostrar que já estão certos. | OK (item 2) |
| 6 | `sd-overlay/switch/rh-launcher/updater.ini` | O endereço das releases do RH está repetido em cada seção e o `build.py` o exige fixo. Trocar para um repositório só de releases exigiria mexer em tudo. | OK (item 2) |
| 7 | `updater.ini:47` | O `hoc.kip` novo só ia para `atmosphere/kips/`. A cópia de `rhpack/recuperar-oc/` ficava velha: usá-la depois de atualizar poria um `hoc.kip` de outra versão. | OK (item 2) |
| 8 | `rhlauncher/source/updater.c:1387` | "Preparar" diz que tudo já está na versão mais nova mesmo quando a consulta falhou. | OK (item 2) |
| 9 | `rhlauncher/source/updater.c` (`fazer_procurar`) | A mesma release do RH é pedida uma vez por componente; gasta o limite de 60 pedidos por hora do GitHub. | OK (item 2) |
| 10 | `.github/workflows/forwarders.yml:142` | Com a cota de artifacts cheia, o erro é genérico; nada apaga os artifacts velhos antes. | OK (item 3) |
| 11 | `rhpack/tools/forwarders_ci.py:53,98` | O `hactool` (que recebe o caminho da chave) e o `nx-hbloader` vêm do último commit, sem versão fixa. | OK (item 5) |
| 12 | `rhpack/tools/forwarders_ci.py:179` | Os ícones de streaming vêm da última release, não da versão que está no pack. | OK (item 5) |
| 13 | `.github/workflows/build.yml:15`, `rhemu.yml` | Todo push no RH-Emu dispara o build do pack, e os testes do RH-Emu (~26 min) rodam nos dois workflows. | OK (item 4) |
| 14 | `build.yml:59,80`, `forwarders.yml:29`, `rhemu.yml:41` | Imagens do devkitPro em `:latest`: o compilador pode mudar sozinho. | OK (item 5) |
| 15 | `rhpack/build.py` (`conferir_lock`) | Um item fora do `packages.lock.json` é aceito calado, e o build regrava o próprio lock: não é uma trava de verdade. | OK (item 5) |
| 16 | `rhpack/packages.json` (`nomes_conhecidos`) | O nome do arquivo está em dois lugares (aqui e no lock). | OK (item 5) |
| 17 | `rhpack/packages.json:21` | A nota diz que o `payload.bin` vira o hekate oficial se o RH Boot não compilar. Hoje o build para. | OK (item 5) |
| 18 | `docs/como-instalar.md:21`, `docs/instalacao.md:56` | "O RH Boot ainda funciona igual ao hekate" e "LEIA-ME item 10" (é a parte 8): textos velhos. | OK (item 7) |
| 19 | `LEIA-ME.txt:24,124,211`, `instalacao.md:74`, `testes.md:176` | Falam do repositório como privado. Desde 23/12/2026 a API do GitHub o mostra como **público**. | OK (item 7) |
| 20 | `rhpack/apps/rhboot` | Sem teste automático: o simulador da tela usado nas etapas 2.x não foi guardado. | OK (item 8) |
| 21 | `rhtransfer/testes/tela-pc.sh:6` | O teste da tela precisa do OpenCV, que nem o `preparar-nuvem.sh` nem o `build.yml` instalam; os `tela-pc.sh` não rodam no Actions. | OK (item 8) |
| 22 | `sd-overlay/rhpack/recuperar-oc/LEIA-ME.txt:1` | Título "pelo PC": serve qualquer leitor de microSD. | OK (item 7) |
| 23 | `LEIA-ME.txt`, parte 1 | Não explica por que os dois zips saem iguais (`meus-arquivos` vazia). | OK (item 7) |
| 24 | `rhpack/apps/rhboot/nyx/nyx_gui/frontend/gui_rhboot.c:203` | Comparava o nome da seção antes do tipo: linha em branco do ini não tem nome (lia o endereço 0; sem efeito no console). Achado pelo teste novo. | OK (item 8) |
| 25 | `.github/workflows/build.yml`, Publicar | Apagava os arquivos da pré-release antes de mover a tag; se o GitHub recusava a tag, ela ficava vazia. | OK (item 7) |
| 26 | `rhpack/apps/rhtransfer/testes/servidor-pc.sh:189` | Falhava de vez em quando (401): o teste lia o código da tela com o arquivo vazio ou do servidor anterior. O servidor estava certo; o teste agora troca o arquivo de uma vez e espera o servidor. | OK (item 8) |

## Para o Prompt B (pasta `rhemu`)
- **B-1.** *(Feito no Prompt B, item 2: C10-1.)* Criar `rhemu/consoles.json`, gerado pelo build do RH-Emu a partir de `sistemas.cpp`. O formato que o pack
  lê está em `rhpack/consoles-reserva.json` (`"formato": 1`; por console: `id`, `nome`, `pasta`, `extensoes`, `pronto` e,
  se quiser, `aviso`, que sai no LEIA-ME). Em `extensoes`, só os formatos que abrem: a tabela do `sistemas.cpp` também lista
  `.chd`, `.pbp` e `.cso`, que hoje dão erro (P-16). Precisa estar no git e um teste do CI deve falhar se ele não bater
  com a tabela. O pack passa a usar sozinho; depois disso a reserva pode sair.
- **B-2.** *(Feito no Prompt B, item 4.)* `rhemu/docs/teste-final.md`, passo 1: a tabela de pastas só tem NES e SNES e manda criar as pastas. O pack já
  traz as pastas prontas, e hoje rodam dez consoles.
- **B-3.** *(Feito no Prompt B, item 4.)* `rhemu/docs/teste-final.md`, título e linhas 4 e 10: mandam testar "a release v0.1". A v0.1 publicada
  (`f401256`) não tem o PSP nem as correções do Prompt A; trocar pela versão que sair depois dos dois prompts. O resto do
  arquivo (nomes do RH Setup, RH Transfer, DBI, forwarders e do menu do RH-Emu) foi conferido e bate com o pack.

## Só o Rholow resolve
- **R-1. Cobrança do Actions.** Em 23/12/2026, 13:27, o GitHub não iniciou o job "Montar e conferir o pack" do run
  51343058571: "recent account payments have failed or your spending limit needs to be increased". Antes das 14h o
  repositório apareceu como público, e em repositório público o Actions não cobra minutos.
- **R-2. Repositório público.** Com ele público, qualquer pessoa com conta no GitHub pode baixar o artefato dos
  forwarders durante o dia em que ele existe, e esses `.nsp` são feitos com a chave do Rholow. Veja o item 3.
