# Instalação — RH Launcher, RH Updater e app fixo (RH Pack v0.1)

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
`LEIA-ME.txt` (item 10). Em resumo: **Preparar** (Atmosphère e RH Boot para o firmware novo) →
atualizar a NAND original pela Nintendo → na emuNAND, **Atualizar firmware** (o RH Boot copia para
`switch/rh-launcher/firmware/` e volta) → **Instalar** no RH Launcher, com o carregador ligado.

### Publicar uma versão do RH Pack (para quem mantém o pack)
O RH Updater procura RH Boot, RH Launcher, RH Transfer, o `hoc.kip` com os ajustes do RH e o
`rh-aprovados.ini` na **última release estável** do repositório `Rholow/rhos`.

1. Rode `python3 rhpack/build.py` (no PC ou na nuvem). Ele confere o `updater.ini` contra o
   `packages.json` e grava em `rhpack/build/release/`: `RH-Boot.zip`, `RH-Launcher.nro`,
   `rh-transfer.nro`, `hoc.kip` e `rh-aprovados.ini`.
2. No GitHub, crie uma release com a tag `v<versão do pack>` (a de `rhpack/version.json`, ex.:
   `v0.1`), **sem** marcar pre-release, e anexe os 5 arquivos (o `RH-Pack-v*.zip` também pode ir).
3. Para aprovar um Atmosphère novo: mude a versão do Atmosphère e do Horizon OC no
   `packages.json` (os dois juntos), rode o build e publique. Quem estiver na versão antiga vê
   "Atualizar" nos dois.

**Repositório privado:** enquanto o `Rholow/rhos` for privado, o console não consegue ler as
releases (o GitHub responde "não encontrado" sem login). Nesse caso RH Boot, RH Launcher e RH
Transfer aparecem com erro e Atmosphère/Horizon OC ficam **Travado**; os outros componentes
funcionam. Para liberar, publique as releases num repositório público e troque `Rholow/rhos` no
`updater.ini` (seções do RH e `aprovados=` em `[geral]`).

### Mudar a lista de componentes
`switch/rh-launcher/updater.ini` (comentado no próprio arquivo). Cada seção é um componente com
`repositorio=dono/nome` (sempre a página original no GitHub) e `arquivo=` (nome do arquivo da
release, com `*`). Se o arquivo sumir, o launcher cria de novo com a cópia que vem dentro dele.

## Dois jeitos de abrir

| Por onde | Memória | Quando usar |
|---|---|---|
| **Álbum** (sem segurar nada) | limitada (modo applet) | apps leves: NXThemes, RH Transfer, DBI… |
| **Jogo fixo segurando R** | cheia (modo aplicativo) | apps pesados: OlympusPort, RH-Emu… |
| **Ícone "RH Launcher"** (forwarder) | cheia (modo aplicativo) | o mesmo que o jogo fixo, sem segurar R |

Pelo Álbum, o topo da tela mostra "Modo Álbum: memória limitada", e abrir um app do `pesados.txt`
mostra o aviso "Este app precisa de memória cheia. Abra pelo jogo fixo segurando R." com
"Abrir mesmo assim" e "Voltar". Segurando R ao abrir o Álbum, abre o Álbum de verdade.

## Ícone "RH Launcher" no menu do Switch (forwarder)

O forwarder é um `.nsp` que põe um ícone **RH Launcher** no menu principal do Switch. Ele abre
`sdmc:/hbmenu.nro` (o próprio RH Launcher) com memória cheia, sem precisar de jogo fixo nem de segurar R.
O `.nsp` é feito com a sua chave, por isso **não** vem no zip do pack nem no GitHub: fica na pasta
`RhOS/forwarders` do Google Drive, com o nome `RH Launcher [0552484C41000000].nsp`.

Instale **só na emuNAND** (nunca na sysNAND):

1. Baixe `RH Launcher [0552484C41000000].nsp` da pasta `RhOS/forwarders` do Drive.
2. Desligue o console, coloque o microSD no PC e copie o `.nsp` para `switch/rh-launcher/`.
3. Volte o microSD, ligue o console **na emuNAND** e abra o RH Launcher e depois o **DBI**.
4. No DBI: **Browse SD Card** → `switch` → `rh-launcher` → o `.nsp` → **Install** → **SD Card**.
5. Volte ao menu do Switch: o ícone **RH Launcher** aparece. Abra-o e confira que o topo **não**
   mostra "Modo Álbum: memória limitada".
6. Depois de instalado, o `.nsp` em `switch/rh-launcher/` pode ser apagado.

Se o ícone abrir e fechar na hora, confira que `hbmenu.nro` está na raiz do microSD.

### Gerar o `.nsp` de novo (para quem mantém o pack)

No PC, com devkitPro instalado e a sua `prod.keys` **fora** do repositório:

```bash
python3 rhpack/tools/forwarder.py --keyset /caminho/da/prod.keys
```

O script baixa o nx-hbloader (switchbrew) e o hacBrewPack (The-4n) das páginas originais no GitHub,
compila tudo em `/tmp/rhforwarder`, salva o `.nsp` em `~/RH-forwarders` e apaga `/tmp/rhforwarder`
(com a cópia da chave) no fim, mesmo se der erro. Depois envie o `.nsp` para `RhOS/forwarders` no
Drive. `--so-compilar` testa as ferramentas sem chave e sem gerar `.nsp`.

## Escolher o app fixo (passo a passo)

O pack vem **sem** app fixo: no `override_config.ini`, a linha `program_id_1=` está vazia e o Álbum
continua funcionando. Até você pôr um ID, só o Álbum abre o RH Launcher. (O RH Setup, prompt 6, vai
fazer isto sozinho; até lá, é à mão.)

### 1. Escolha o jogo ou demo

Qualquer jogo ou demo **instalado** (não cartucho que você tira) que você não precisa abrir com
frequência. Uma demo grátis da eShop é a melhor escolha: fica só para isso. Ele continua abrindo
normal quando você **não** segura R.

### 2. Descubra o ID do título (16 dígitos)

Jeito mais fácil, no console, pelo DBI (já vem no pack):

1. Abra o RH Launcher e depois o **DBI**.
2. Entre na lista de programas instalados (no DBI em inglês: "Browse installed applications").
3. Escolha o jogo/demo: o ID aparece na tela, com 16 dígitos, começando por `01` e terminando
   quase sempre em `000`. Exemplo: `0100ABCD12340000`. Anote.

As Configurações do sistema não mostram o ID; use o DBI. Pelo PC, o nome do arquivo `.nsp` costuma trazer o ID entre colchetes, como
`[0100ABCD12340000]`. Confira que é o ID do **jogo** (termina em `000`) e não de uma atualização
(termina em `800`).

### 3. Ponha o ID no `override_config.ini`

1. Desligue o console, tire o microSD e coloque no PC.
2. Abra `atmosphere/config/override_config.ini` num editor de texto simples (Bloco de Notas no
   Windows, TextEdit em "texto simples" no Mac).
3. Ache a linha `program_id_1=` e escreva o ID logo depois do `=`, sem espaços:

   ```ini
   program_id_1=0100ABCD12340000
   override_key_1=R
   ```

4. **Não mude** `program_id_0` (é o Álbum) nem `override_key_1=R`.
5. Salve, ejete o microSD com segurança, coloque no console e ligue.

### 4. Confira

- Segure **R** e abra o jogo fixo (continue segurando até a tela do RH Launcher aparecer): abre o
  RH Launcher **sem** o aviso "Modo Álbum" no topo.
- Abra o jogo fixo **sem** segurar R: o jogo abre normal.
- O Álbum continua abrindo o RH Launcher (com o aviso "Modo Álbum").

### Se não funcionar

- Abriu o jogo mesmo segurando R: o ID está errado (confira os 16 dígitos e se não é o da
  atualização) ou o arquivo não foi salvo como `.ini` (no Windows, veja se não virou
  `override_config.ini.txt`).
- Para desfazer, apague o ID e deixe só `program_id_1=`.
- Não use `override_any_app=true`: ele transforma **todos** os jogos em menu de homebrew com R.

## Se o RH Launcher não abrir

Copie o `hbmenu.nro` do zip do Atmosphère da mesma versão (página original:
github.com/Atmosphere-NX/Atmosphere/releases, versão em `packages.lock.json`) para a raiz do
microSD. É o hbmenu oficial; os seus apps continuam em `switch/`. Mande o
`switch/rh-launcher/log.txt` junto com a descrição do problema.
