# Instalação — RH Launcher, RH Updater e app fixo (desde o RH Pack v0.1)

A instalação do pack (backup, FAT32, cópia do zip) está no `LEIA-ME.txt` da raiz do zip e o RH Boot
em `como-instalar.md`. Este arquivo explica o **RH Launcher** (o menu de homebrew do pack) e como
escolher o **app fixo**, o jogo ou demo que abre o RH Launcher com a memória cheia.

## O RH Launcher no microSD

| Arquivo no microSD | O que é |
|---|---|
| `hbmenu.nro` (raiz) | **RH Launcher** (substitui o hbmenu oficial que vem com o Atmosphère) |
| `switch/rh-launcher/rhlauncher.ini` | favoritos e últimos 10 abertos (o app cria e grava) |
| `switch/rh-launcher/pesados.txt` | apps que precisam de memória cheia, um `.nro` por linha |
| `switch/rh-launcher/log.txt` | registro curto (para mandar junto quando algo der errado) |
| `switch/rh-launcher/updater.ini` | RH Updater: componentes e repositórios oficiais no GitHub |
| `switch/rh-launcher/versoes.ini` | RH Updater: versão instalada de cada componente (o app grava) |
| `switch/rh-launcher/sysnand_fw.txt` | firmware da NAND original, gravado pelo RH Boot |
| `switch/rh-launcher/tmp/`, `firmware/` | só durante uma atualização; apagados no fim (nunca no zip) |
| `atmosphere/config/override_config.ini` | por onde o Atmosphère abre o RH Launcher |

O RH Launcher lista os `.nro` de `switch/` e de uma pasta abaixo (`switch/<pasta>/<app>.nro`).
**NXThemes Installer** e **RH Transfer** ficam sempre fixos no topo (alfinete); depois vêm os
favoritos (estrela). Controles: **A** abre, **Y** marca/desmarca favorito, **L/R** trocam a aba
(Todos / Favoritos / Recentes / RH Updater), **+** sai.

Ao atualizar o pack, o `pesados.txt` do zip substitui o seu. Se você editou o seu, guarde uma cópia
antes e junte as linhas depois. O `rhlauncher.ini` não vem no zip: os favoritos ficam.

## RH Updater (aba do RH Launcher)

Aperte **R** até a aba **RH Updater**. Na primeira vez ela procura sozinha; **X** procura de novo.

- Cada componente mostra a versão instalada, a nova e o botão **Atualizar** (A na linha).
  **Atualizar tudo** (primeira linha) sobe todos os que têm versão nova.
- Antes de baixar: internet, espaço livre e bateria. Abaixo de 30% sem carregador aparece
  "Ligue o carregador" e segue sozinho quando você liga.
- Baixa em `switch/rh-launcher/tmp/`, confere o SHA-256 que o GitHub informa, extrai e copia por
  cima. Arquivo em uso fica como `<arquivo>.rhnovo` e é trocado na próxima vez que o launcher abre.
  Quando precisa (Atmosphère, Horizon OC, RH Boot, sysmodules), reinicia no **RH Boot** no fim.
- **Nunca** troca o `payload.bin` pelo hekate oficial: o hekate oficial só atualiza
  `bootloader/payloads/hekate_oficial.bin`. Arquivos do RH Boot só vêm da release do RH e
  precisam da marca do RH Boot.
- **Atmosphère e Horizon OC** sobem juntos e só para a versão aprovada na última release do RH
  Pack (`rh-aprovados.ini`): o Horizon OC é recompilado para cada Atmosphère. Antes, o RH Updater
  lê o firmware do console e as notas da release do Atmosphère; se não der para confirmar que o
  firmware é suportado, a linha fica amarela ("Confira") e só atualiza se você escolher
  "Atualizar mesmo assim".
- Ao trocar o `hoc.kip` (Horizon OC), o undervolt volta para "Padrão"; escolha de novo no RH Boot.
- Configurações que já existem (`hekate_ipl.ini`, `config/*.ini`, `atmosphere/config/*`, os `.ini`
  do RH Launcher) não são trocadas.
- Nunca baixa chaves, firmware, sigpatches, jogos nem `.nsp`; uma linha do `updater.ini` que aponte
  para isso aparece **Recusado**.

### Firmware da emuNAND sem refazer a emuNAND
O firmware só sai da NAND original do próprio console (nunca é baixado). Passo a passo no
`LEIA-ME.txt` (parte 8). Em resumo: **Preparar** (Atmosphère e RH Boot para o firmware novo) →
atualizar a NAND original pela Nintendo → na emuNAND, **Atualizar firmware** (o RH Boot copia para
`switch/rh-launcher/firmware/` e volta) → **Instalar** no RH Launcher, com o carregador ligado.

### NAND original e emuNAND separadas (corrigido na v0.3)
- A **NAND original** liga sem nada do pack e não é alterada: a entrada `[NAND original]` do
  `bootloader/hekate_ipl.ini` fica só com `pkg3=atmosphere/package3`, `stock=1` e `emummc_force_disable=1` (o RH Boot
  volta ela ao original se mudar) e o RH Boot só lê a memória interna (toda escrita nela é bloqueada e anotada em
  `rhpack/logs/rhboot-emunand.txt`; só o **Avançado > Nyx original** tira a trava). Na versão do sistema
  (Configurações > Sistema) não aparece "AMS".
- A **emuNAND** usa `emuMMC/SDxx/Nintendo` (nunca a pasta `Nintendo` da raiz, que é da NAND original) e não fala com a
  Nintendo: os servidores ficam bloqueados pelo `atmosphere/hosts/emummc.txt`. Na versão aparecem "AMS" e "E". Nada
  de eShop nem login da conta Nintendo nela.
- Os jogos que a NAND original instalou no microSD podem ir para a emuNAND pela caixa "Copiar também os jogos
  instalados no microSD" (janela **Criar emuNAND**) ou por **Avançado > Copiar jogos do microSD para a emuNAND**. A
  cópia é uma foto de agora; a pasta da raiz só é lida.
- O sistema da Nintendo pode arquivar jogos sozinho: desligue "Arquivar software automaticamente" em Configurações >
  Gerenciamento de dados, nas duas.

### Publicar uma versão do RH Pack (para quem mantém o pack)
O RH Updater procura RH Boot, RH Launcher, RH Transfer, RH Setup, RH-Emu, o `hoc.kip` com os ajustes do RH e o
`rh-aprovados.ini` na **última release estável** do repositório do `fonte-rh.ini` (hoje `Rholow/rhos`).

1. Tudo no GitHub, nada no PC: **Actions → build → Run workflow**, com `versao` = `v0.3` (ou um push
   da tag `v0.3`). O workflow compila os apps, roda o `build.py` (que confere o `updater.ini` contra o
   `packages.json`), confere os zips e cria a release sozinho, com a tag, sem marcar pre-release.
2. A release leva o `RH-Pack-<versão>.zip`, o `RH-Pack-<versão>-microSD.zip` e os arquivos do RH Updater:
   `RH-Boot.zip`, `RH-Launcher.nro`, `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip` e
   `rh-aprovados.ini`.
3. Para aprovar um Atmosphère novo: mude a versão do Atmosphère e do Horizon OC no
   `packages.json` (os dois juntos), fixe os arquivos (`rhpack/tools/terceiros.py fixar`, C9-8) e rode o workflow. Quem estiver na versão antiga vê
   "Atualizar" nos dois.

**Se o repositório estiver privado,** o console não enxerga as releases: o GitHub responde "não encontrado" sem login. RH Boot,
RH Launcher, RH Transfer, RH Setup e RH-Emu mostram **Pelo zip** ("Atualize pelo zip da release"); o
Atmosphère e o Horizon OC mostram a versão instalada, **Em dia**, ou **Travado** com o motivo quando já saiu um
mais novo que não pode entrar sozinho; os outros componentes funcionam normal.

**Repositório só de releases:** o endereço fica num arquivo só, `switch/rh-launcher/fonte-rh.ini`
(`repositorio=dono/nome`; também aceita o link colado do GitHub). No microSD, basta trocar a linha. Para
todos os próximos zips, troque em `rhpack/sd-overlay/switch/rh-launcher/fonte-rh.ini`. As releases desse
repositório precisam dos mesmos arquivos do passo 2.

### Mudar a lista de componentes
`switch/rh-launcher/updater.ini` (comentado no próprio arquivo). Cada seção é um componente com
`repositorio=dono/nome` (sempre a página original no GitHub) e `arquivo=` (nome do arquivo da
release, com `*`). Se o arquivo sumir, o launcher cria de novo com a cópia que vem dentro dele.

## Dois jeitos de abrir

| Por onde | Memória | Quando usar |
|---|---|---|
| **Álbum** (sem segurar nada) | limitada (modo applet) | apps leves: NXThemes, RH Transfer, DBI… |
| **App fixo** (escolhido no RH Setup, sem segurar nada) | cheia (modo aplicativo) | apps pesados: OlympusPort, RH-Emu… |
| **Ícone "RH Launcher"** (forwarder) | cheia (modo aplicativo) | o mesmo que o app fixo |

Pelo Álbum, o topo da tela mostra "Modo Álbum: memória limitada", e abrir um app do `pesados.txt`
mostra o aviso "Este app precisa de memória cheia. Abra pelo app fixo (escolhido no RH Setup)." com
"Abrir mesmo assim" e "Voltar". Segurando R ao abrir o Álbum ou o app fixo, abre o Álbum ou o jogo
de verdade.

## Ícone "RH Launcher" no menu do Switch (forwarder)

> **Desde a v0.1 refeita em 23/12/2026 (C11-4 do `rhpack/docs/decisoes-v0.1.md`), os cinco `.nsp` já vêm nos zips,
> em `rhpack/instalar/`:** não precisa do segredo, do workflow nem do RH Transfer; vá direto ao DBI (Browse SD Card →
> `rhpack` → `instalar`). O passo a passo abaixo fica para gerar de novo, se um dia precisar.

O forwarder é um `.nsp` que põe um ícone **RH Launcher** no menu principal do Switch. Ele abre
`sdmc:/hbmenu.nro` (o próprio RH Launcher) com memória cheia, sem precisar de app fixo.
O `.nsp` é feito com a sua chave pelo GitHub Actions, por isso **não** vem no zip do pack, na release
nem no repositório: sai só como artefato do workflow **forwarders**, guardado por 1 dia, com o nome
`RH-Launcher.nsp` (junto com `RH-Emu.nsp`, `GeForce-NOW.nsp`, `Xbox-Cloud-Gaming.nsp` e
`Moonlight.nsp`, num artefato só, `forwarders-v0.1`, se você escolher "todos").

Ele **só instala e abre num console que já tenha sigpatches**, que **não fazem parte do RH Pack**.
Sem eles, use o app fixo.

Instale **só na emuNAND** (nunca na sysNAND). Passo a passo completo, só pelo celular (criar o segredo
`PROD_KEYS` uma vez, rodar o workflow, baixar o artefato, mandar pelo RH Transfer e instalar pelo DBI):
`rhemu/docs/teste-final.md`, seção 10. Em resumo:

1. GitHub → **Actions** → **forwarders** → **Run workflow** → **todos**; baixe o artefato
   `forwarders-v0.1` no celular e extraia o zip.
2. RH Transfer → destino **Jogos para instalar** → o `.nsp` (fica em `rhpack/instalar/`).
3. No DBI: **Browse SD Card** → `rhpack` → `instalar` → o `.nsp` → **Install** → **SD Card**.
4. Volte ao menu do Switch: o ícone **RH Launcher** aparece. Abra-o e confira que o topo **não**
   mostra "Modo Álbum: memória limitada".
5. Depois de instalado, o `.nsp` em `rhpack/instalar/` pode ser apagado.

Se o ícone abrir e fechar na hora, confira que `hbmenu.nro` está na raiz do microSD.

## Escolher o app fixo

O jeito normal é o **RH Setup** (abre sozinho na primeira vez do RH Launcher; depois, pela lista do
RH Launcher): tela "App fixo", escolha o jogo ou demo e reinicie o console. Ele grava o
`atmosphere/config/override_config.ini` assim (E6-3 em `decisoes-v0.1.md`):

```ini
[hbl_config]
program_id_0=0100ABCD12340000
override_key_0=!R
program_id_1=010000000000100D
override_key_1=!R
override_any_app=false
```

- `program_id_0` é o app fixo: **abrir** ele abre o RH Launcher com a memória cheia; **segurando R**
  abre o jogo normal.
- `program_id_1` é o Álbum: abrir o Álbum abre o RH Launcher com a memória limitada ("Modo Álbum");
  segurando R abre o Álbum de verdade.
- Sem app fixo (como vem no zip, ou "Nenhum" no RH Setup): só `program_id_0=010000000000100D` (o
  Álbum) com `override_key_0=!R`.

Escolha um jogo ou demo **instalado** (não cartucho que você tira). Uma demo grátis é a melhor
escolha: fica só para isso.

### À mão, editando um arquivo do microSD (se o RH Setup não abrir)

1. Descubra o ID (16 dígitos, começa por `01`, termina quase sempre em `000`): no DBI, lista de
   programas instalados; ou no nome do `.nsp`, entre colchetes. Confira que é o ID do **jogo**
   (termina em `000`) e não de uma atualização (termina em `800`).
2. Com o microSD num leitor (celular ou computador, só para editar o arquivo), abra `atmosphere/config/override_config.ini` num editor de texto simples e
   deixe a seção `[hbl_config]` como o exemplo acima, com o seu ID em `program_id_0`.
3. Salve (no Windows, confira que não virou `override_config.ini.txt`), ponha o microSD no console
   e ligue.

### Confira

- Abra o app fixo: abre o RH Launcher **sem** o aviso "Modo Álbum" no topo.
- Segure **R** e abra o app fixo (segure até o jogo começar): o jogo abre normal.
- O Álbum continua abrindo o RH Launcher (com o aviso "Modo Álbum").

### Se não funcionar

- O jogo abriu sem segurar R: o ID está errado, o arquivo não foi salvo ou o console não foi
  reiniciado depois da mudança.
- Para desfazer: RH Setup > App fixo > "Nenhum" (ou, à mão, volte ao que vem no zip).
- Atualizar o pack copiando o zip por cima troca o `override_config.ini` pelo do zip (sem app
  fixo): abra o RH Setup de novo e escolha o app. O RH Updater não troca esse arquivo.
- Não use `override_any_app=true`: ele transforma **todos** os jogos em menu de homebrew.

## Se o RH Launcher não abrir

Copie o `hbmenu.nro` do zip do Atmosphère da mesma versão (página original:
github.com/Atmosphere-NX/Atmosphere/releases, versão em `rhpack/terceiros.lock`) para a raiz do
microSD. É o hbmenu oficial; os seus apps continuam em `switch/`. Mande o
`switch/rh-launcher/log.txt` junto com a descrição do problema.
