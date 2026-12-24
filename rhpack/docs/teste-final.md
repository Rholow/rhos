# RH Pack v0.2 — Teste final no console (o roteiro único)

Este é o **único roteiro** do teste no Switch: o pack, o RH Boot, os apps (RH Setup, RH Launcher com o RH Updater,
RH Transfer), o RH-Emu, o GeForce NOW, o Xbox Cloud Gaming e o Moonlight, **numa ordem só**. Faça de cima para baixo:
cada parte depende das anteriores. É feito **uma vez**, com a release **v0.2** (que substitui a v0.1: a v0.1 foi
apagada quando a v0.2 saiu).

- Marque `[x]` o que passou e anote embaixo o que deu diferente. Foto da tela ajuda: no RH Boot, o botão Capture grava
  em `bootloader/screenshots/`; no sistema, vai para o Álbum.
- Os detalhes de cada item (o que cada tela mostra e o número da decisão) estão em `testes.md` (partes do pack) e em
  `rhemu/docs/teste-final.md` (RH-Emu, com as linhas exatas do log). Este roteiro diz **o que fazer e em que ordem**;
  quando um passo diz "detalhes em ...", é lá que estão as linhas para conferir.
- Nada roda no seu PC: "no leitor" é só abrir ou copiar um arquivo do microSD, num celular com adaptador ou em qualquer
  computador com leitor. **(novo na v0.3)** Os logs e relatórios não precisam mais do leitor: saem pelo **RH Transfer →
  "4. Pegar do console"**, no navegador do celular, com o microSD no console (parte 6v3).
- Nada aqui foi testado num console ainda. Tudo foi conferido só na nuvem e no GitHub Actions.
- **O que mudou desde a v0.1** está marcado com **(novo na v0.2)**: o **Desligar** no RH Boot (parte 1), os **5 temas**
  em `themes/` aplicados pelo **NXThemes** (partes 0 e 3b) e o **PlayStation 2** no RH-Emu (partes 0 e 7c). O resto é o
  mesmo roteiro da v0.1.
- **O que anotar:** o **FPS** de cada console (na tabela da parte 7e) e, de cada abertura do RH-Emu, o log
  **`sdmc:/switch/rhemu/log.txt`** (pelo RH Transfer, "Pegar do console": baixa como `rhemu-log.txt`; ele recomeça a cada
  abertura e o anterior vira `log-anterior.txt`, então baixe antes de abrir de novo quando a parte pedir).

Precisa de: o Switch (OLED ou Lite com modchip), um microSD com espaço para a emuNAND (OLED ~58 GB, Lite ~30 GB) +
1 GB, o leitor, Wi-Fi, os seus jogos (cópias dos seus cartuchos e discos) e, para o PlayStation, a BIOS do seu console
(o PlayStation 2 não precisa de BIOS).

## 0. Preparar o microSD

- [ ] Abra `github.com/Rholow/rhos/releases`, release **v0.2**, e baixe **`RH-Pack-v0.2-microSD.zip`** (o
      `RH-Pack-v0.2.zip` é o mesmo pack sem a pasta `meus-arquivos` por cima).
- [ ] Backup do microSD inteiro numa pasta fora dele. Se já houver `emuMMC/`, guarde com cuidado.
- [ ] Formate em FAT32 e copie **tudo** o que está dentro do zip para a **raiz** do microSD (`LEIA-ME.txt`, parte 1).
- [ ] No leitor, confira que existem: `payload.bin`, `bootloader/update.bin`, `bootloader/payloads/hekate_oficial.bin`,
      `hbmenu.nro`, `switch/rh-launcher/fonte-rh.ini`, `switch/rh-launcher/updater.ini`, `switch/rhemu/rhemu.nro`,
      `switch/rhemu/bios/`, `switch/rhemu/cache/`, `rhpack/licencas/CREDITOS.txt` e `rhpack/fonte/RH-Boot-src-v0.2.zip`.
- [ ] Em `rhpack/instalar/` estão os cinco forwarders (já vêm no zip; não precisa gerar nem baixar nada):

  | Ícone na tela inicial | Arquivo no microSD | Title ID | Abre |
  |---|---|---|---|
  | RH-Emu | `rhpack/instalar/RH-Emu.nsp` | `0552484C45000000` | `switch/rhemu/rhemu.nro` |
  | RH Launcher | `rhpack/instalar/RH-Launcher.nsp` | `0552484C41000000` | `hbmenu.nro` |
  | GeForce NOW | `rhpack/instalar/GeForce-NOW.nsp` | `0552484C47000000` | `switch/opennow/opennow.nro` |
  | Xbox Cloud Gaming | `rhpack/instalar/Xbox-Cloud-Gaming.nsp` | `0552484C58000000` | `switch/green-nx/green-nx.nro` |
  | Moonlight | `rhpack/instalar/Moonlight.nsp` | `0552484C4D000000` | `switch/moonlight/moonlight.nro` |

- [ ] **(novo na v0.2)** Em `themes/` estão os cinco temas do pacote "TOTK Pattern" (de Nui, do Themezer), nenhum aplicado
      ainda: `totk-home.nxtheme`, `totk-all-apps.nxtheme`, `totk-lockscreen.nxtheme`, `totk-player-select.nxtheme` e
      `totk-settings.nxtheme`.
- [ ] Em `switch/rhemu/jogos/` existem as onze pastas dos consoles prontos: `nes`, `snes`, `gb`, `gbc`, `gba`, `sms`,
      `gg`, `md`, `ps1`, `ps2` **(novo na v0.2)** e `psp` (não precisa criar nenhuma).
- [ ] Copie **um jogo de cada console que tiver** para a pasta dele (não é preciso ter todos):

  | Console | Pasta no microSD | Arquivo |
  |---|---|---|
  | NES | `switch/rhemu/jogos/nes/` | `.nes` (de preferência um de mapper 4, MMC3) |
  | Super Nintendo | `switch/rhemu/jogos/snes/` | `.sfc` ou `.smc` (um jogo pesado) |
  | Game Boy | `switch/rhemu/jogos/gb/` | `.gb` |
  | Game Boy Color | `switch/rhemu/jogos/gbc/` | `.gbc` ou `.cgb` |
  | Game Boy Advance | `switch/rhemu/jogos/gba/` | `.gba` |
  | Master System | `switch/rhemu/jogos/sms/` | `.sms` |
  | Game Gear | `switch/rhemu/jogos/gg/` | `.gg` |
  | Mega Drive | `switch/rhemu/jogos/md/` | `.md`, `.gen` ou `.smd` |
  | PlayStation | `switch/rhemu/jogos/ps1/` | `.cue` (com os `.bin` ao lado), `.iso` ou `.img` |
  | PlayStation 2 **(novo na v0.2)** | `switch/rhemu/jogos/ps2/` | `.iso` (de preferência o God of War II (USA), parte 7c) |
  | PSP | `switch/rhemu/jogos/psp/` | `.iso` (veja o `EBOOT.BIN` na parte 7c) |

- [ ] BIOS do PlayStation (a do seu console, 512 KB, por exemplo `scph1001.bin`) em `switch/rhemu/bios/`. A do Game Boy
      Advance (`gba_bios.bin`, 16 KB) é opcional. O PlayStation 2 não precisa de BIOS.
- [ ] (Opcional) Instale uma demo gratuita da eShop na NAND original: ela vira o app fixo na parte 3 (`LEIA-ME.txt`,
      parte 3).
- [ ] Bateria acima de 20% ou carregador ligado. Ponha o microSD no console.

Jogos, BIOS, chaves e o `backup/` ficam só no seu cartão: **nunca** vão para o GitHub, a nuvem ou o zip.

## 1. RH Boot (detalhes em `testes.md`, partes 1 a 7)

- [ ] Ligar: aparece a tela do RH Boot (logo "RH", hora, bateria) com **NAND original** e **Criar emuNAND**, sem
      contagem. Rodapé **"RH Pack v0.2"**. Acentos certos. **(novo na v0.2)** Embaixo, à direita, os
      botões **Avançado** e **Desligar**.
- [ ] **(novo na v0.2)** **Desligar**: com o direcional para a direita (depois do cartão da emuNAND) ou para baixo, o botão
      **Desligar** fica com a borda azul; A desliga o console na hora, sem abrir o Nyx. Ligue de novo: o RH Boot volta
      igual (a caixa **Usar padrão** como estava, nada apagado). Repita sem Joy-Con: **VOL-** até o **Desligar** e
      **POWER**; e pelo toque no botão.
- [ ] Controles: toque; Joy-Con (direcional escolhe, A inicia, X marca a caixa, + abre **Avançado**, B volta); sem
      Joy-Con, VOL+/VOL- escolhem, os dois juntos abrem **Avançado** e POWER confirma.
- [ ] **NAND original** com a caixa **Usar padrão** desmarcada: "Iniciando NAND original..." e o sistema liga sem
      Atmosphère (Configurações > Sistema sem "AMS"). Desligar e ligar: o menu volta, sem contagem.
- [ ] **Criar emuNAND**: a janela mostra o tamanho, o espaço livre e o backup marcado. Iniciar: backup
      (`backup/<número>/BOOT0`, `BOOT1`, `partitions/PRODINFO`), depois a cópia com barra e porcentagem. Tempo: ____ min.
      No fim, **"emuNAND criada"** e o cartão vira **Entrar na emuNAND**.
- [ ] **(novo na v0.3)** **Criar emuNAND num microSD sem pasta emuMMC** termina em **"emuNAND criada"** (pasta
      `emuMMC/SD00`) e grava **`rhpack/logs/rhboot-emunand.txt`**. Abra o log no PC: tem a bateria, o espaço livre e o
      cluster, a NAND (BOOT0/BOOT1/GPP), o backup, "Pasta prevista: emuMMC/SD00", "Parte eMMC/00 copiada" (e 01, 02…),
      "Finished!", "emummc.ini: enabled=1, sector=0x0, path=emuMMC/SD00", as conferências com "passou" e "Na tela:
      emuNAND criada", sem o número do console (aparece `<sn>`). Se der errado, a tela diz "Parou na etapa: …" e
      "Log: rhpack/logs/rhboot-emunand.txt": mande o log.
- [ ] **(novo na v0.3)** **Com uma emuNAND antiga já no microSD** (a que a v0.2 criou e disse "Não deu certo"): se o
      cartão já mostra **Entrar na emuNAND**, entre e confira que liga (nada a fazer). Se mostra **Criar emuNAND**
      (sem `emuMMC/emummc.ini`, ou com `enabled=0`), a janela oferece primeiro **"Usar a emuNAND que já está no microSD
      (emuMMC/SDxx)"**: A grava só o `emummc.ini` ("emuNAND ligada", nada é copiado, leva segundos) e o cartão vira
      **Entrar na emuNAND**. Pastas `emuMMC/SDxx` sem `file_based` (cópias que não terminaram) aparecem em **"Apagar
      cópias incompletas"**, com o espaço que ocupam.
- [ ] No leitor, guarde a pasta `backup/` num lugar seguro (é do seu console; nunca compartilhe).
- [ ] **Entrar na emuNAND**: "Iniciando emuNAND...", primeiro boot com "Horizon OC has been installed", Configurações >
      Sistema com "AMS" e "E". Ultrahand abre com L + baixo + R3; **RH Perfis** troca o perfil.
- [ ] **Usar padrão** marcada: "Liga sozinho em 3 s. Segure VOL- para voltar aqui."; no boot seguinte, "Iniciando
      emuNAND em 3...", e segurar **VOL-** abre o menu. Deixe no fim como preferir.
- [ ] **Avançado > Nyx original**: abre o Nyx; aba **About** com a linha "RH Boot (RH Pack), baseado no hekate do
      CTCaer"; **Home > Reload > Reload** volta ao RH Boot. Não abra o `hekate_oficial.bin`.
- [ ] (Só OLED/Lite) **Avançado > Undervolt**: Nível 1 **Testar e iniciar**, jogar 10–15 min, responder "O nível 1 ficou
      estável?" (detalhes em `testes.md`, parte 7).

## 2. RH Transfer (antes do RH Setup, para mandar um tema)

- [ ] Na emuNAND, abra o **Álbum**: abre o **RH Setup** sozinho (é a primeira vez). Aperte **+** > **Sair** só para
      chegar ao RH Launcher agora; o RH Setup é testado na parte 3. Abra **RH Transfer** (fixo no topo da lista).
- [ ] A tela mostra o QR Code, o link e o código de 4 números. Com o celular na mesma Wi-Fi, abra o link (ou a câmera
      no QR), digite o código se pedir.
- [ ] Destino **Temas**: mande um `.nxtheme` → chega em `themes/`.
- [ ] Destino **Homebrew**: mande um `.nro` qualquer → chega em `switch/` e aparece na lista do RH Launcher.
- [ ] Destino **Jogos para instalar**: mande um `.nsp` seu (jogo ou demo) → chega em `rhpack/instalar/`; instale pelo
      **DBI**: **Browse SD Card** > `rhpack` > `instalar` > o arquivo > **Install** > **SD Card**.
- [ ] **Y** gera um código novo (o antigo deixa de valer); **B** sai e volta ao RH Launcher.
- [ ] Se algo der errado: mande `switch/rh-transfer/log.txt` (na próxima abertura, Pegar do console:
      `rh-transfer-log.txt`) e a foto da tela.

> Como o RH Setup saiu com **Sair**, ele não abre mais sozinho: abra-o pela lista do RH Launcher na parte 3.

## 3. RH Setup (detalhes em `testes.md`, parte 12)

- [ ] Abra **RH Setup** pela lista do RH Launcher: começa no passo **"1 Tema"**; o canto de cima mostra o modelo certo
      (Switch OLED ou Switch Lite).
- [ ] **Tema:** com o `.nxtheme` da parte 2 (a lista também mostra os cinco `totk-...`), A > **Abrir o
      NXThemes** abre já na tela de instalar; instalar e sair volta ao RH Setup no passo 2 com "Voltou do NXThemes".
- [ ] **Perfil:** **Desempenho** (no Status Monitor, num jogo: OLED portátil 1963/768 MHz; Lite 1785/614 MHz); voltar
      com B e escolher **Original** volta ao de fábrica.
- [ ] **App fixo:** a lista mostra jogos e apps com nome e ID, demos primeiro com a etiqueta **"Demo"**. Escolha a
      demo (ou um jogo que você não use). A tela **Fim** pede para reiniciar; reinicie.
- [ ] Abrir o app fixo **sem segurar R**: abre o RH Launcher **sem** a pílula "Modo Álbum: memória limitada".
      Segurando **R**: abre a demo/jogo normal. O Álbum abre o RH Launcher com "Modo Álbum"; segurando R, o Álbum de
      verdade.

## 3b. NXThemes: aplicar os 5 temas (novo na v0.2)

O pack não aplica nenhum tema; aqui você aplica os cinco, um de cada tela, na emuNAND.
- [ ] Abra o **NXThemes Installer** (fixo no topo do RH Launcher). Em **Themes**, aparecem os cinco `totk-...`.
- [ ] Instale um de cada vez: `totk-home` (Home Menu), `totk-all-apps` (Todos os apps), `totk-lockscreen` (tela de
      bloqueio), `totk-player-select` (escolher usuário) e `totk-settings` (Configurações). Cada um instala sem erro.
- [ ] Reinicie (o NXThemes pede) e confira as cinco telas com o desenho "TOTK Pattern": a tela inicial, **Todos os
      apps**, a tela de bloqueio (aperte o botão POWER e volte), a escolha de usuário (abra um jogo) e as Configurações.
- [ ] Se uma tela ficar estranha ou o console travar no boot: no NXThemes, **Uninstall theme** volta ao tema de fábrica.
      Anote qual tema deu problema.
- [ ] Na NAND original nada muda (os temas são só da emuNAND).

## 4. RH Launcher (detalhes em `testes.md`, parte 9)

- [ ] Pelo Álbum: título "RH Launcher", pílula amarela **"Modo Álbum: memória limitada"** no topo.
- [ ] Os dois primeiros são **NXThemes Installer** e **RH Transfer**, com o alfinete e "Fixo". `hbmenu.nro` não aparece.
- [ ] Rodapé: **A Abrir · Y Favorito · L R Aba · + Sair**. Y num app comum (DBI): "DBI entrou nos favoritos"; Y no RH
      Transfer: "RH Transfer é fixo e não pode ser desfixado". Abas **Favoritos** e **Recentes** com L/R.
- [ ] Pelo Álbum, **RH-Emu**, **GeForce NOW**, **Xbox Cloud Gaming** e **Moonlight (streaming do PC)** têm a etiqueta
      **"Pesado"**; A abre a caixa "Este app precisa de memória cheia. Abra pelo app fixo (escolhido no RH Setup)." com
      **Voltar** marcado. Pelo app fixo, abrem direto.
- [ ] Sair de um app volta ao RH Launcher; **+** no RH Launcher sai.

## 5. RH Updater (aba do RH Launcher; detalhes em `testes.md`, parte 10)

- [ ] Com Wi-Fi, **R** até a aba **RH Updater**: procura sozinha ("Procurando ..."). Com o zip recém-instalado, tudo
      **"Em dia"**. Atmosphère e Horizon OC: **Em dia**, ou **Travado** com o motivo (A mostra o texto).
- [ ] RH Boot, RH Launcher, RH Transfer, RH Setup e RH-Emu: **Em dia**; se aparecer **Pelo zip** ("Atualize pelo zip da
      release"), o console não enxergou as releases (repositório privado): não é erro.
- [ ] No leitor, `switch/rh-launcher/fonte-rh.ini` tem `repositorio=Rholow/rhos`.
- [ ] Wi-Fi desligado + **X**: "Sem internet", nada quebra.
- [ ] **Um app:** no leitor, `switch/rh-launcher/versoes.ini` com `NXThemes Installer=nxt-3.0.0`; X, a linha fica
      **Atualizar**; A: janela "Atualizando" e "Pronto"; o NXThemes abre.
- [ ] **Atualizar tudo:** no leitor, `DBI=900`, `Hekate oficial=v6.5.5`, `MissionControl=v0.16.0`; X, **Atualizar tudo
      (3)**, A; no fim "Reiniciando no RH Boot em 5 s" e o console volta **no RH Boot** (o `payload.bin` continua o RH
      Boot). Os 3 ficam **Em dia**.
- [ ] **Recusa:** `[Teste]` com `repositorio=shchmue/Lockpick_RCM` e `arquivo=Lockpick_RCM.bin` no fim do
      `updater.ini` → **Recusado**. Apague depois.
- [ ] **Firmware:** a linha "Firmware" mostra "emuNAND X · NAND original X". Com as duas iguais, **Preparar** abre
      "Pronto para a NAND original". O teste completo de **Atualizar firmware da emuNAND** espera sair um firmware novo
      (`testes.md`, partes 8 e 10, "Firmware da emuNAND (Parte B)").

## 6. Extras (detalhes em `testes.md`, parte 13)

- [ ] Homebrew App Store (`switch/appstore/`) carrega a lista; JKSV lista os saves; SysDVR Settings
      (`switch/SysDVR-conf.nro`) abre; Ultrahand > **Status Monitor** mostra CPU/GPU/RAM/temperatura; um controle USB
      funciona pelo sys-con.
- [ ] PortNX só depois de copiar a sua `prod.keys` para `switch/prod.keys` (opcional).

## 6v3. Novidades dos apps do RH na v0.3 (Prompt 2)

**Terceiros.** Nenhum programa de terceiros trocou de versão nesta parte da v0.3: todos os do pack já estavam na última
versão estável da página original (Atmosphère 1.12.3, Horizon OC 2.6.2, Ultrahand v2.6.5, nx-ovlloader v2.0.4, hekate
oficial v6.5.6, DBI 921, MissionControl v0.16.2, NXThemes nxt-3.0.2...; decisão D3-9). Então não há nada novo a conferir por
troca de terceiros: só que nada regrediu.
- [ ] No **RH Updater**, Atmosphère **1.12.3** e Horizon OC **2.6.2** aparecem **em dia** (nada "Travado" por versão
      nova), e o RH Boot continua o `payload.bin` (o hekate oficial só em `bootloader/payloads/hekate_oficial.bin`).
- [ ] O Ultrahand abre (**L + baixo + R3**) com o **RH Perfis** e o **Status Monitor**, como na v0.2.

**RH Transfer 0.2.0** (abra pelo topo do RH Launcher; código de 4 números no celular):
- [ ] Destino **Jogos do RH-Emu**: mande um `.gba` → chega em `switch/rhemu/jogos/gba/`. Mande um `.cue` com os `.bin`
      dele (do PlayStation) juntos → os dois em `switch/rhemu/jogos/ps1/`. Mande um `.iso`: a página pergunta **"Qual
      console?"** (PlayStation, PlayStation 2, PSP, Dreamcast ou Saturn) e grava na pasta escolhida. Um jogo de um console "(em breve)"
      aparece com o aviso de que o RH-Emu ainda não roda esse console.
- [ ] Destino **BIOS do RH-Emu**: a BIOS do seu PlayStation chega em `switch/rhemu/bios/`; no RH-Emu, o PlayStation abre.
- [ ] Destino **Nuvem do RH-Emu** e a tela do RH Setup estão na parte 7v3, passo 7.
- [ ] **4. Pegar do console** → **Ver arquivos**: aparecem os logs do RH-Emu, do RH Boot e dos apps do RH, o Relatório do
      teste (depois de gerado) e os relatórios de erro do Atmosphère (`atmosphere/crash_reports`, `fatal_errors`). Baixar
      um abre ou salva o arquivo no celular. O `nuvem.ini`, `nuvem/conta.txt`, `conquistas/conta.txt`, BIOS e jogos
      **nunca** aparecem.

**RH Launcher 0.3.0 — aba Ajustes** (L/R até ela):
- [ ] **Relatório do teste** → A: o rodapé diz "Relatório gravado. Baixe pelo RH Transfer: Pegar do console.". Baixe e
      abra no celular: versões do pack e de cada app, firmware, Atmosphère, emuNAND ou NAND original, o `nuvem.ini` só como
      "sim/não", a lista dos relatórios de erro e o fim dos logs. **Não** tem número de série, chave, conta, Wi-Fi nem
      senha.
- [ ] **Nuvem do RH-Emu** → A: abre o RH Setup direto na tela da nuvem (só **A Concluir** e **+ Sair**); sair volta ao
      RH Launcher.

**RH Setup 0.2.0:** a primeira vez agora tem **4 telas** e o fim (a 4ª é **Nuvem do RH-Emu**; **X** pula). Na tela: QR
Code, endereço e o código de 4 números; "Ainda não configurado" ou "Já configurado: ID terminando em ......".
- [ ] Sem Wi-Fi, a tela explica e lembra do RH Transfer; ligando o Wi-Fi, o endereço aparece sozinho.

**O `nuvem.ini` nunca se perde** (D3-16):
- [ ] Depois de configurar a nuvem (parte 7v3), **Atualizar tudo** no RH Updater: o `switch/rhemu/nuvem.ini` continua
      o mesmo (o RH-Emu continua entrando no Drive sem pedir o cliente de novo).
- [ ] Copiar o zip de uma release nova por cima (quando houver) não troca nem apaga o `nuvem.ini`: o zip nunca traz um.

## 7. RH-Emu, um console de cada vez (detalhes e linhas do log em `rhemu/docs/teste-final.md`)

O RH-Emu é sempre aberto pelo **app fixo**: na tela inicial, abra o app fixo **sem segurar R** → RH Launcher →
**RH-Emu**. O menu de pausa abre com **−** e **+** juntos. A ordem abaixo deixa os logs certos: o `log.txt` recomeça a
cada abertura e o anterior vira `log-anterior.txt`.

**7a. O aviso do Álbum** (`rhemu/docs/teste-final.md`, seção 3)
- [ ] **Álbum** → **RH-Emu** (se o RH Launcher mostrar a caixa "Pesado", escolha **Abrir mesmo assim**): aparece
      **"Aberto pelo Álbum (modo applet)"**. **+** sai.

**7b. O teste principal, numa abertura só** (seção 4: uns 35 minutos sem fechar o RH-Emu)
- [ ] No portátil, abra pelo app fixo. A lista mostra cada jogo com a sigla (**NES**, **SNES**, **GB**, **GBC**, **GBA**,
      **SMS**, **GG**, **MD**, **PS1**, **PS2**, **PSP**), sem "(em breve)".
- [ ] **NES:** Pausa → **Teste de 10 minutos** → A ("Teste: falta 9:59"). No meio, **Salvar estado (slot 1)** e
      **Carregar estado (slot 1)**. No fim: **"Teste de 10 minutos terminou"** com **"Nenhuma diferença entre o tradutor
      e o interpretador."**. A, Pausa → **Voltar à lista de jogos**.
- [ ] **Cache:** abra o mesmo jogo de NES de novo, 1 minuto, Pausa → **Voltar à lista de jogos**.
- [ ] **Biblioteca no portátil:** **X** na lista, A no NES (`[x]`), **X** (Pré-converter): barra **amarela** e "Em pausa:
      o Switch não está no dock nem carregando". **B** volta.
- [ ] **SNES:** Pausa → **Teste de 10 minutos**; 5 minutos no portátil e, sem pausar, os outros 5 na base com a TV.
      No fim, A, Pausa → **Voltar à lista de jogos**. Continue na base.
- [ ] **Biblioteca na base:** **X**; a barra do NES fica **azul**, depois **verde** com "pré pronto". **R** (Otimizar
      jogos): "otim pronto" ou "nada a otimizar". **L** duas vezes: **Continuar** e **Pausar**. **+** sai do RH-Emu.

**7c. Os outros consoles prontos** (seção 6: "Consoles 2D e PS1 (S4)" e "Consoles 3D (S5)"), uma abertura por console,
uns 5 minutos cada, no portátil. Em cada um: abre com imagem e som certos, anote o FPS, salve dentro do jogo, feche,
abra de novo e o save continua; Pausa → salvar e carregar estado funciona.
- [ ] **Game Boy** e **Game Boy Color** (≥ 59 FPS; GBC com cores, GB em tons de cinza; saves em `saves/gb`, `saves/gbc`).
- [ ] **Game Boy Advance** (≥ 59 FPS; `Status` diz `BIOS: do dono (gba_bios.bin)` ou `BIOS: livre (Cult-of-GBA)` e o
      tipo de save; `saves/gba`).
- [ ] **Master System** e **Game Gear** (≥ 59 FPS, europeu 50; no SMS B = 1, A = 2; o GG com a tela pequena cheia).
- [ ] **Mega Drive** (botões Y = A, B = B, A = C, L = X, X = Y, R = Z; som FM, vozes e PSG juntos; `saves/md`).
- [ ] **PlayStation**: sem BIOS, erro que fala da BIOS e o app não fecha; com a BIOS, a abertura do PlayStation e o
      jogo (≥ 59 FPS americano/japonês, ≥ 49 europeu); vídeo de abertura com som; cartão de memória do slot 1
      (`saves/ps1`); B = X, A = círculo, Y = quadrado, X = triângulo; `.chd` abre (novo na v0.3, D-120 do RH-Emu); `.pbp` dá erro claro (não é defeito).
- [ ] **PSP**: jogo em 3D chega ao jogo; `Status` diz **`Vídeo 3D: placa de vídeo (deko3d)`**; save em
      `switch/rhemu/dados/psp/ms/PSP/SAVEDATA`; analógico esquerdo e B = X, A = círculo, Y = quadrado, X = triângulo.
      Se aparecer **`o executável está criptografado (~PSP)`**, ponha o `EBOOT.BIN` descriptografado ao lado da ISO como
      `<nome do jogo>.EBOOT.BIN`. Sem música ATRAC3/MP3 e sem vídeos de abertura: não é defeito nesta versão.
- [ ] **PlayStation 2 (novo na v0.2)** (detalhes em `rhemu/docs/teste-final.md`, seção 6, "PS2 (S6)"): nenhum jogo
      comercial de PS2 rodou ainda; **se não abrir, anote a mensagem: também é resultado**. Abra o God of War II (USA) no
      portátil, chegue ao começo da primeira fase (o vídeo de abertura não aparece nesta versão: espere ou pule com
      **+**), jogue 1 minuto e, na Pausa, **Medir 3 minutos (FPS e som)**; faça duas medidas. Anote o FPS médio, o 1%
      pior, as travadas e as falhas de som da linha `RESUMO portátil` do log. O `Status` deve dizer
      **`GS: placa de vídeo (deko3d), VU1 e GS na thread deles`**. Save do jogo em `saves/ps2/cartao`; B = X, A = círculo,
      Y = quadrado, X = triângulo, L/R = L1/R1, ZL/ZR = L2/R2. Sem vídeos dos jogos e sem salvar estado pela pausa: não é
      defeito nesta versão. Antes de abrir o RH-Emu de novo, no **RH Transfer → Pegar do console** baixe o
      **`rhemu-log.txt`** e guarde como **`log-ps2.txt`**.
- [ ] **"(em breve)"**: se tiver jogos de Nintendo 3DS,
      ponha em `jogos/` (soltos, por exemplo): aparecem com **3DS** e
      "(em breve)", em cor apagada; ao escolher, uma mensagem diz o que falta e o app **não fecha**.

**7d. Pegar os arquivos** (seção 5)
- [ ] Feche o RH-Emu, abra o **RH Transfer**, digite o código no celular e, em **4. Pegar do console**, toque em
      **Ver arquivos** e baixe `rhemu-log.txt`, `rhemu-log-anterior.txt` e `rhemu-comparacao-<jogo>.txt` (só se existir).
      O `rhemu.ini` não precisa: o log já diz o que ele tem ("rhemu.ini lido: ..."). A lista é fixa: `bios/`, `cache/`,
      `jogos/`, `saves/`, `estados/`, o `nuvem.ini` e as contas nunca aparecem nela.
- [ ] Confira as linhas do log com a seção 6 do `rhemu/docs/teste-final.md` (S1, S2, Cache, Pré-converter e Otimizar,
      Consoles 2D e PS1, Consoles 3D, PS2).

**7e. O que anotar: FPS de cada console** (o RH-Emu escreve tudo em `sdmc:/switch/rhemu/log.txt`)

| Console | Jogo | FPS (portátil) | Observação |
|---|---|---|---|
| NES | | | |
| Super Nintendo | | | |
| Game Boy / Game Boy Color | | | |
| Game Boy Advance | | | |
| Master System / Game Gear | | | |
| Mega Drive | | | |
| PlayStation | | | |
| **PlayStation 2 (novo na v0.2)** | | médio ____ · 1% pior ____ | travadas ____ · falhas de som ____ |
| PSP | | | |

## 7v3. Novidades do RH-Emu na v0.3

O que conferir está em `rhemu/docs/teste-final.md`, partes **"S7 parte 1"** (barra lateral, velocidade, vídeo, FSR, voltar no
tempo, pré-converter) e **"S7 parte 2"** (Google Drive e RetroAchievements).
**"PS2 e PSP na v0.3 (Prompt 4)"**: vídeos, músicas, estado salvo do PS2, `.chd`/`.cso` e overclock pelo Horizon OC; vale no lugar do "sem vídeos, sem música e sem salvar estado" da 7c.
**"Nintendo 64 (Prompt 5)"**, **"Nintendo DS (Prompt 5)"**, **"Dreamcast (Prompt 5)"** e **"Saturn (Prompt 5)"**: os consoles novos da v0.3; dois jogos seus de cada, uns 15 minutos por console.
**"Conquistas sem internet (Prompt 5B)"**, logo abaixo: ganhar uma conquista sem internet, fechar, abrir com internet e ver ela no site.

Na v0.3 o menu de pausa virou a **barra lateral** (os mesmos **−** e **+** juntos). Nas partes acima, "Pausa → Teste de 10
minutos" e "Medir 3 minutos" ficam em **Medir**, e "Voltar à lista de jogos" agora é **Voltar à biblioteca**.

### Conquistas sem internet (Prompt 5B)

Depois da "S7 parte 2" do RH-Emu, com a mesma conta do RetroAchievements e um jogo que tenha conquistas fáceis. Uns 15 minutos.
Na nuvem do projeto isto só foi conferido com um site de mentira; aqui é a primeira vez com o site de verdade.

- [ ] **Uma vez com internet:** abra o jogo com o Wi-Fi ligado até o aviso com o nome dele e volte à biblioteca. (É assim que o
      RH-Emu guarda no microSD a lista de conquistas do jogo; um jogo que nunca abriu com internet não tem conquistas sem ela.)
- [ ] **Sem internet:** ponha o Switch em **modo avião** e abra o mesmo jogo. Em **−** → **Conquistas** aparece "**· sem
      internet**". Ganhe uma conquista que você **ainda não tem** no site: o aviso dela aparece e, logo depois, "**Sem internet: 1
      conquista guardada no microSD, vão quando ela voltar**". Anote a hora do relógio do console.
- [ ] No mesmo menu, **Enviar agora** mostra "**1 esperando**".
- [ ] Feche o RH-Emu (**Sair do RH-Emu**): a tela diz "**1 conquista ficou guardada no microSD para enviar depois.**" No lugar
      do antigo "elas se perdem".
- [ ] **Com internet:** desligue o modo avião, abra o RH-Emu e espere na lista de jogos: a linha de baixo diz "**1 conquista
      guardada foi enviada ao site**" (até uns 30 s). No perfil do site, a conquista está lá em modo **casual**, com a **hora em
      que foi ganha**, e não a hora em que subiu (o site aceita até 14 dias de atraso).
- [ ] Ganhe outra sem internet, **não feche** o jogo e desligue o modo avião: em até 2 minutos ela sobe sozinha (o aviso diz
      "enviada ao site").
- [ ] Com **Enviar ao site → Não**, uma conquista ganha sem internet **não** fica guardada (nada em "esperando").
- [ ] O Relatório do teste (RH Launcher) mostra, se o Prompt 6 tiver incluído, só a **quantidade** de conquistas guardadas,
      nunca o seu usuário.
- [ ] `log.txt` não tem o token nem a senha. O arquivo da fila (`switch/rhemu/conquistas/fila.json`) é seu: tem o seu usuário;
      não mande para ninguém. O RH Transfer não mostra essa pasta no "Pegar do console", e o RH Updater não mexe nela.

### Criar o seu cliente do Google (uma vez só, pelo navegador do celular)

Já tem o cliente do RhOS antigo? Pule os passos 1 a 6: use o projeto RhOS no Google Cloud, em APIs e serviços → Credenciais, o cliente do tipo TVs e dispositivos de entrada limitada, e confira que a Google Drive API está ativada e a tela de permissão está Em produção.

O RH-Emu guarda os saves no **seu** Google Drive. Para isso o Google pede um "cliente", que só o dono da conta pode criar. É
de graça e não pede cartão. O app só enxerga os arquivos que ele mesmo criar no Drive.

Antes de começar: no navegador do celular, abra o menu dele e marque **Versão para computador** (as telas do Google Cloud
ficam apertadas sem isso). Os nomes abaixo estão em português, com o inglês entre parênteses, porque o Google às vezes mostra
uma parte em inglês. Os marcados com ¹ não puderam ser conferidos em português; se o seu estiver diferente, vale o do mesmo lugar.

1. **Projeto.** Abra `console.cloud.google.com` e entre com a sua conta. Aceite os termos, se pedir. Abra
   `console.cloud.google.com/projectcreate`. Em **Nome do projeto** (Project name) escreva `RH-Emu` e toque em **Criar**
   (Create). Espere o aviso e confira se o nome `RH-Emu` aparece no alto da tela; se não, toque no nome que está lá e escolha ele.
2. **Ligar o Drive.** Abra `console.cloud.google.com/apis/library/drive.googleapis.com`. A tela é a da **Google Drive API**.
   Toque em **Ativar**¹ (Enable).
3. **Apresentar o app.** Abra `console.cloud.google.com/auth/overview` (é a **Google Auth Platform**). Toque em
   **Vamos começar**¹ (Get started) e preencha:
   - **Informações do app**¹ (App information): **Nome do app** (App name) `RH-Emu`; **E-mail para suporte do usuário** (User
     support email): o seu. **Próxima** (Next).
   - **Público-alvo** (Audience): **Externo** (External). **Próxima**.
   - **Informações de contato**¹ (Contact information): o seu e-mail. **Próxima**.
   - Marque que concorda com a política, toque em **Continuar** (Continue) e em **Criar** (Create).
4. **Publicar.** No menu da Google Auth Platform toque em **Público-alvo** (Audience). Em **Status da publicação**¹ (Publishing
   status) toque em **Publicar aplicativo**¹ (Publish app) e confirme. O status passa de **Testando**¹ (Testing) para **Em
   produção**¹ (In production). **Não pule este passo:** em teste, o Google desliga o login a cada 7 dias. Não envie o app para
   verificação: não precisa, porque só você vai usar.
5. **Criar o cliente.** No menu, toque em **Clientes** (Clients) e em **Criar cliente** (Create client). Em **Tipo de aplicativo**
   (Application type) escolha **TVs e dispositivos de entrada limitada** (TVs and Limited Input devices); com outro tipo o login não
   funciona. Em **Nome** escreva `RH-Emu` e toque em **Criar**.
6. **Copiar os dois textos, na hora.** A janela mostra o **ID do cliente** (Client ID), que termina em
   `.apps.googleusercontent.com`, e a **Chave secreta do cliente**¹ (Client secret). **A chave aparece uma vez só.** Copie os dois
   para uma nota do celular. Se a janela fechar antes, abra o cliente na lista e crie outra chave (Add secret).
7. **Mandar para o console (escolha uma das duas formas).** O ID e a chave vão para o arquivo `switch/rhemu/nuvem.ini`; o
   console confere o formato antes de gravar (o ID termina em `.apps.googleusercontent.com` e a chave começa com `GOCSPX-`).
   - **Colar pelo celular (mais fácil):** no console abra **RH Launcher** → **Ajustes** (L/R até a aba) → **Nuvem do RH-Emu**
     (ou o passo 4 do RH Setup, na primeira vez). Leia o **QR Code** com o celular (ou abra o endereço da tela e digite o
     código de 4 números), cole o **ID do cliente** e a **Chave secreta** (ou cole o `.json` que o Google oferece para baixar,
     ou escolha esse arquivo) e toque em **Gravar no console**. A tela do console diz "Nuvem do RH-Emu configurada: ID
     terminando em ......" (só os 6 últimos caracteres). Se já havia um cliente, o console pergunta **Trocar a nuvem do
     RH-Emu?**: só troca se você escolher **Trocar**.
   - **Mandar o `nuvem.ini` pelo RH Transfer:** num bloco de notas do celular, faça um arquivo `nuvem.ini` com estas duas linhas
     (ou use o `.json` do Google como ele vem):

     ```
     identificador=COLE AQUI O ID DO CLIENTE
     segredo=COLE AQUI A CHAVE SECRETA
     ```

     Com o **RH Transfer** aberto no console, escolha o destino **Nuvem do RH-Emu** e mande o arquivo. Se já houver um
     cliente válido, a página pergunta antes de trocar.
8. **Entrar.** No RH-Emu, na lista de jogos: **−** → **Nuvem** → **Entrar com o Google**. Aponte o celular para o QR, digite o
   código e permita. Se aparecer que o Google não verificou o app, é o seu próprio: toque em **Avançado** e continue.

O `nuvem.ini` é só seu: não mande para ninguém nem para o repositório. O login fica em `switch/rhemu/nuvem/conta.txt`, sem a sua
senha; para desligar, **Nuvem** → **Desligar esta conta**.

## 8. GeForce NOW, Xbox Cloud Gaming e Moonlight (detalhes em `testes.md`, parte 14)

Abra sempre pelo **app fixo** (RH Launcher pelo app fixo → o app), nunca pelo Álbum.
- [ ] **GeForce NOW** (`switch/opennow/opennow.nro`): entrar na conta da NVIDIA, rodar um jogo gratuito alguns minutos
      com imagem, som e controle.
- [ ] **Xbox Cloud Gaming** (`switch/green-nx/green-nx.nro`): entrar na conta da Microsoft pelo código em
      `microsoft.com/link`, rodar um jogo (gratuito com anúncios, se não houver Game Pass) alguns minutos.
- [ ] **Moonlight (streaming do PC)** (`switch/moonlight/moonlight.nro`): com o Sunshine no PC, achar o PC, parear com o
      PIN e rodar um jogo ou a área de trabalho.
- [ ] No **RH Updater**, as três linhas ("GeForce NOW", "Xbox Cloud Gaming", "Moonlight (streaming do PC)") com a versão
      instalada.

## 9. Forwarders (opcional, por último; detalhes em `testes.md`, parte 15)

> Os cinco `.nsp` já estão no microSD, em `rhpack/instalar/` (parte 0). Eles só instalam num console com
> sigpatches, que **não** vêm no pack; sem eles, o app fixo faz a mesma coisa. Se o DBI recusar, anote o erro e pare
> aqui.

- [ ] Na emuNAND, **RH Launcher** → **DBI** → **Browse SD Card** → `rhpack` → `instalar` → cada um dos cinco →
      **Install** → **SD Card**.
- [ ] **HOME**: os ícones **RH-Emu**, **RH Launcher**, **GeForce NOW**, **Xbox Cloud Gaming** e **Moonlight**. Cada um
      abre direto, sem "Modo Álbum" nem o aviso do app fixo. No RH-Emu, 1 minuto de NES e **+**: o `log.txt` não diz
      "APPLET" e o `Status` diz `Motor: tradutor (ARM64); memória executável: jitCreate`. Baixe esse log pelo
      RH Transfer (Pegar do console, `rhemu-log.txt`) e guarde como `log-forwarder.txt`.
- [ ] **Ícones na tela inicial:** os cinco aparecem com o nome certo (RH-Emu, RH Launcher, GeForce NOW, Xbox Cloud
      Gaming, Moonlight) e cada um com o seu desenho: o RH Launcher com o ícone do RH, o GeForce NOW, o Xbox Cloud Gaming
      e o Moonlight com o ícone do próprio programa, e o RH-Emu com o ícone padrão do homebrew. Nenhum fica em branco ou
      com o desenho de outro. Foto da tela inicial.
- [ ] Na NAND original nenhum desses ícones aparece.

## 10. O que mandar de volta

- [ ] Esta lista marcada, com o que deu diferente e as fotos.
- [ ] A tabela da parte 7e (jogo e FPS de cada console).
- [ ] `log-ps2.txt` e, se fez a parte 9, `log-forwarder.txt` (os dois baixados pelo RH Transfer).
- [ ] Nada de `backup/`, `emuMMC/`, `switch/rh-launcher/firmware/`, BIOS, jogos, chaves ou o `nuvem.ini` foi para a
      nuvem ou para o repositório.
- [ ] **Último passo (novo na v0.3):** gere o **Relatório do teste** no RH Launcher (**L/R** até a aba **Ajustes** →
      **Relatório do teste** → **A**; o rodapé diz "Relatório gravado. Baixe pelo RH Transfer: Pegar do console.") e
      baixe pelo **RH Transfer** (**4. Pegar do console** → **Ver arquivos**): o `relatorio-<data>.txt` e, na mesma lista,
      os logs que aparecerem (`rhemu-log.txt`, `rhemu-log-anterior.txt`, `rhemu-comparacao-*.txt`, `rhboot-emunand*.txt`,
      `rh-launcher-log.txt`, `rhsetup-log.txt`, `rh-transfer-log.txt` e os relatórios de erro do Atmosphère). Mande o
      relatório e esses arquivos.
