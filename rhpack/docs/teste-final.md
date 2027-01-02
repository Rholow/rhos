# RH Pack v0.4.4 — Teste final no console (o roteiro único)

Este é o **único roteiro** do teste no Switch: o pack, o RH Boot, os apps do RH (RH Transfer, RH Setup, RH Launcher com
o RH Updater e os Ajustes), o RH-Emu com os 15 consoles, a nuvem, o RetroAchievements, o GeForce NOW, o Xbox Cloud
Gaming e o Moonlight, **numa ordem só**. Faça de cima para baixo: cada parte depende das anteriores. É feito **uma
vez**, com a release **v0.4.4** (a v0.4.3 foi apagada quando a v0.4.4 saiu). **Comece pelo roteiro da v0.4.4 logo abaixo**
(as novidades da v0.4.4: o login das conquistas e o PS2 saindo da tela preta, mais o PSP, que ainda falta testar); depois, se der
tempo, o roteiro inteiro da parte 0 em diante. Quase nada da v0.3 e da v0.4 foi testado no console, então o roteiro inteiro vale
todo, também o que veio antes.

- Marque `[x]` o que passou e anote embaixo o que deu diferente. Foto da tela ajuda: no RH Boot, o botão Capture grava
  em `bootloader/screenshots/`; no sistema, vai para o Álbum.
- **O que é da v0.4.4, da v0.4.3, da v0.4.2 e da v0.4.1** está no **roteiro do topo** e nas partes 2 e 7.0 a 7.0n, marcado com
  **(novo na v0.4.4)**, **(novo na v0.4.3)**, **(novo na v0.4.2)** e **(novo na v0.4.1)**.
  **O que é da v0.4** está na **parte 7.0**, logo no começo do RH-Emu, e marcado com **(novo na v0.4)**. **O que veio
  na v0.3** está marcado com **(novo na v0.3)**; o que foi consertado depois de você achar no
  console está marcado com **(corrigido na v0.3)**. O resto é o mesmo da v0.2 e só precisa continuar igual.
- Os detalhes de cada item (o que cada tela mostra e o número da decisão) estão em `testes.md` (partes do pack) e em
  `rhemu/docs/teste-final.md` (RH-Emu, com as linhas exatas do log). Este roteiro diz **o que fazer e em que ordem**.
- Nada roda no seu PC. Os logs e relatórios saem pelo **RH Transfer → "4. Pegar do console"**, no navegador do celular,
  com o microSD no console. "No leitor" (microSD num celular com adaptador ou em qualquer computador) só é preciso para
  copiar o pack, guardar o `backup/` e editar um `.ini`.
- Nada aqui foi testado num console ainda. Tudo foi conferido só na nuvem e no GitHub Actions.
- **O que anotar:** o **FPS** de cada console (tabela da parte 7j), o log do RH-Emu (`switch/rhemu/log.txt`, que o RH
  Transfer baixa como `rhemu-log.txt`; ele recomeça a cada abertura e o anterior vira `rhemu-log-anterior.txt`, então
  baixe antes de abrir de novo quando a parte pedir) e, no fim, o **Relatório do teste** do RH Launcher (parte 10).

Precisa de: o Switch (OLED ou Lite com modchip), um microSD com espaço para a emuNAND (OLED ~58 GB, Lite ~30 GB) +
1 GB, o leitor, Wi-Fi (o celular na mesma rede do console, para o passo das conquistas), os seus jogos (cópias dos seus
cartuchos e discos; para o roteiro do topo, o **Dragon Ball Z - Budokai 3** e o **God of War: Ghost of Sparta**), a BIOS do seu
PlayStation, a sua conta do Google (a nuvem entra só pelo QR, sem `nuvem.ini`) e uma conta do `retroachievements.org` (o **nome de
usuário**, não o e-mail, e a senha).

## Primeiro: o roteiro da v0.4.4 (uns 40 minutos; pode parar entre um passo e outro)

A v0.4.4 traz o **login das conquistas** (uma página de entrar mais clara, pelo teclado ou pelo celular, a mesma no RH-Emu, no RH
Setup e no RH Launcher) e o **PS2 saindo da tela preta** (o Budokai 3). Junto, o **PSP** (God of War: Ghost of Sparta), que ainda
falta testar. Faça nesta ordem. **Se um jogo não abrir, travar ou fechar, isso também é resultado:** anote o jogo, o ponto e o
texto da tela, guarde o log e siga para o próximo passo. O detalhe de cada passo está nas partes 7.0n (conquistas), 7.0m (PS2) e
7.0h (PSP); quem já fez o roteiro pula essas partes. **O log do RH-Emu (`sdmc:/switch/rhemu/log.txt`) é reescrito a cada vez que
ele abre:** baixe quando o passo pedir, antes de abrir o RH-Emu de novo. Ele sai pelo **RH Transfer → 4. Pegar do console → Ver
arquivos** com o nome **`rhemu-log.txt`**; guarde cada um com o nome que o passo diz.

1. **Pôr a v0.4.4 no microSD.** Baixe o **`RH-Pack-v0.4.4-microSD.zip`** da [release v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4),
   extraia e copie tudo **por cima** na raiz do microSD, aceitando substituir (não formate e **nunca apague a pasta
   `emuMMC`**). Se o microSD ainda não tem o pack, faça antes as partes 0 e 1. Ligue na emuNAND. No RH-Emu, o alto da lista
   mostra **RH-Emu 0.4.4**.
2. **Conquistas: sair da conta** (parte 7.0n). Abra o RH-Emu pelo app fixo (ou segurando R num jogo) → RH Launcher → **RH-Emu**.
   **−** → **Conquistas**: se a conta estiver ligada, diz "**Conectado como** <você>." e tem **Sair da conta**. **Sair da conta**.
3. **Conquistas: entrar pelo teclado.** **Conquistas** → **Entrar**: abre a página "**Entrar no RetroAchievements**", com
   **Usuário**, **Senha**, **Entrar** (apagada, dizendo o que falta) e **Digitar pelo celular**. **Usuário** → **A**: o teclado do
   Switch diz "Usuário do RetroAchievements" e "**Passo 1 de 2**: o nome da conta, não o e-mail". Digite o **nome de usuário**.
   **Senha** → **A**: "Senha do RetroAchievements", "**Passo 2 de 2**". Digite a senha e **Entrar**: "Entrando como <você>..." e
   depois "**Conectado como** <você>.". Anote se algum título ou "Passo" não apareceu.
4. **Conquistas: errar a senha de propósito.** **Sair da conta** → **Entrar**; o usuário certo e uma **senha errada** → **Entrar**:
   em amarelo, "**O site não aceitou o usuário ou a senha. Confira o nome de usuário (não o e-mail) e a senha.**", nada em inglês, e
   a mensagem **fica** na página. Corrija **só a Senha** (o usuário continua lá) e **Entrar**: "Conectado como <você>.".
5. **Conquistas: entrar pelo celular.** **Sair da conta** → **Entrar** → **Digitar pelo celular**: a tela mostra um QR, o endereço
   `http://...:8490/` e um código de 6 números. Aponte a câmera do celular (na **mesma rede Wi-Fi** do console) para o QR: abre
   uma página em português com Usuário, Senha e Código. Digite o código errado uma vez: o console diz "**Código errado (1 de 3)**".
   Depois o certo e **Entrar**: o celular diz "Recebido", a tela do console fecha sozinha e aparece "Conectado como <você>.".
6. **Conquistas: entrar pelo RH Launcher → Ajustes.** No RH-Emu, **Sair da conta** e feche o RH-Emu (**+**). No RH Launcher,
   **Ajustes** → **Conquistas do RH-Emu** → **A**: o RH-Emu abre **direto na página de entrar** (sem a lista de jogos). Entre (pelo
   teclado ou pelo celular): "Conectado como <você>. Voltando para o RH Launcher..." e o RH Launcher volta sozinho. **A** de novo:
   agora abre a página **Conquistas** com "Conectado como <você>."; **B** volta ao RH Launcher. Se der tempo: **RH Setup** (pela
   lista) → **X** até a tela **5 Conquistas**: "**Conta ligada**". Baixe o **`rhemu-log.txt`**, guardado como **`conquistas`**, e o
   **`rhsetup-log.txt`**, se abriu o RH Setup.
7. **PS2: Budokai 3 pela placa, 30 segundos** (parte 7.0m). Na barra do RH-Emu (**−** e **+** juntos), ligue **Mostrar FPS**. Abra o
   **Dragon Ball Z - Budokai 3** com **Desenho 3D** em **Placa de vídeo** (o de fábrica) e espere **30 segundos** sem fechar.
   Anote **o que aparece na tela**: nada (preto), um logotipo, um vídeo, o menu ou a luta; se aparecer imagem, siga até onde der e
   anote o **FPS**. Tire uma foto. Feche pela barra (**Voltar à biblioteca**) e baixe o **`rhemu-log.txt`** (guardado como
   **`ps2-placa`**). **Se na lista, no grupo RH-Emu, aparecer o `comparacao-ps2-preso.txt`**, baixe também: é o
   `sdmc:/switch/rhemu/ps2-preso.txt` e chega como **`rhemu-comparacao-ps2-preso.txt`** (só existe se o jogo ficou preso; se
   não está na lista, o log basta).
8. **PSP: God of War: Ghost of Sparta** (parte 7.0h), ainda não testado. Pela **placa**, 2 minutos: aparecem os logotipos e o menu?
   Guarde o `rhemu-log.txt` como **`psp-placa`**. Depois **Desenho 3D** → **Processador**, feche o jogo e abra de novo, 2 minutos;
   guarde como **`psp-processador`**. Volte para **Placa de vídeo**. **Se o RH-Emu fechar** ("O software foi fechado"): abra o
   RH-Emu mais uma vez, guarde o `rhemu-log.txt` e também o arquivo **`.log` mais novo** da pasta **`atmosphere/crash_reports`**.
9. **Guardar e mandar para o Claude ler** (RH Transfer → **4. Pegar do console** → **Ver arquivos**):
   - os **`rhemu-log.txt`** (o `sdmc:/switch/rhemu/log.txt`) guardados com nome: `conquistas`, `ps2-placa`, `psp-placa` e
     `psp-processador`;
   - **se existir**, o **`rhemu-comparacao-ps2-preso.txt`** (o `sdmc:/switch/rhemu/ps2-preso.txt`) do passo 7;
   - o **`rhsetup-log.txt`**, se abriu o RH Setup no passo 6;
   - se o RH-Emu fechou alguma vez, o `.log` mais novo de `atmosphere/crash_reports`;
   - as fotos e as anotações (o que apareceu no Budokai 3 aos 30 segundos e o FPS; o que apareceu no God of War; o que deu
     diferente no login). Mande tudo.

O que a v0.4.3 e a v0.4.2 trouxeram e você já testou (o RH Transfer mais rápido, a lista nova com a cena de fundo, a nuvem com um
login só, o Teste de velocidade, as capas, o som, os outros consoles, as Otimizações e dois jogadores) continua na parte 2 e nas
partes 7.0b a 7.0l, se quiser repetir. Depois, se der tempo, o roteiro inteiro da parte 0 em diante. Detalhes e as linhas que o
log mostra: `rhemu/docs/teste-final.md`, seção "Primeiro: o roteiro da v0.4.4". **Não é defeito:** um estado salvo de PS2 feito na
v0.4 não abre (o save de dentro do jogo continua valendo); os estados de DS e PSP da v0.4.1 abrem; o log mostra `<usuário>` no
lugar do seu nome de usuário (de propósito: ele só aparece na tela).

## 0. Preparar o microSD

- [ ] Abra `github.com/Rholow/rhos/releases`, release **v0.4.4**, e baixe **`RH-Pack-v0.4.4-microSD.zip`** (o
      `RH-Pack-v0.4.4.zip` é o mesmo pack sem a pasta `meus-arquivos` por cima).
- [ ] Backup do microSD inteiro numa pasta fora dele. Se já houver `emuMMC/` (a emuNAND da v0.2), **guarde e não
      apague**: a parte 1 sabe usar ela.
- [ ] Copie **tudo** o que está dentro do zip para a **raiz** do microSD, por cima (`LEIA-ME.txt`, parte 1). Num
      microSD novo, formate em FAT32 antes.
- [ ] No leitor, confira que existem: `payload.bin`, `bootloader/update.bin`, `bootloader/payloads/hekate_oficial.bin`,
      `hbmenu.nro`, `switch/rh-launcher/fonte-rh.ini`, `switch/rh-launcher/updater.ini`, `switch/rhemu/rhemu.nro`,
      `switch/rhemu/bios/`, `switch/rhemu/cache/`, `rhpack/licencas/CREDITOS.txt`, `rhpack/fonte/RH-Boot-src-v0.4.4.zip`,
      **(novo na v0.3)** `rhpack/licencas/FFmpeg-LGPL-2.1.txt` (a licença do som do PSP, com a linha de onde está o
      código) e **(novo na v0.4)** `rhpack/licencas/RH-Emu-GPL-3.0.txt` (a licença do RH-Emu).
- [ ] **(novo na v0.3)** O zip **não** traz `switch/rhemu/nuvem.ini` nem a pasta `switch/rhemu/conquistas/`: os dois são
      seus e entram pela parte 7g e 7h.
- [ ] **(novo na v0.3)** O zip **não** traz nenhum `.nsp` para instalar nem a pasta `rhpack/instalar/` (os forwarders
      saíram; os `.nro` continuam todos, com as cópias em `switch/MeusApps/`). Os forwarders que você já instalou
      continuam no console.

- [ ] Em `themes/` estão os cinco temas do pacote "TOTK Pattern" (de Nui, do Themezer), nenhum aplicado ainda:
      `totk-home.nxtheme`, `totk-all-apps.nxtheme`, `totk-lockscreen.nxtheme`, `totk-player-select.nxtheme` e
      `totk-settings.nxtheme`.
- [ ] Em `switch/rhemu/jogos/` existem as **15 pastas** dos consoles prontos: `nes`, `snes`, `gb`, `gbc`, `gba`, `sms`,
      `gg`, `md`, `ps1`, `ps2`, `psp` e **(novo na v0.3)** `n64`, `nds`, `dc` e `saturn`. Não há pasta do Nintendo 3DS:
      ele é o único **(em breve)**, para a v0.5.
- [ ] Os jogos vão para a pasta de cada console pelo **RH Transfer** (parte 2, destino "Jogos do RH-Emu") ou aqui, no
      leitor. Um de cada console que você tiver (não é preciso ter todos):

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
  | PlayStation | `switch/rhemu/jogos/ps1/` | `.cue` (com os `.bin` ao lado), `.chd`, `.cso`, `.iso` ou `.img` |
  | PlayStation 2 | `switch/rhemu/jogos/ps2/` | `.iso`, `.chd` ou `.cso` (de preferência o God of War II (USA)) |
  | PSP | `switch/rhemu/jogos/psp/` | `.iso`, `.cso` ou `.chd` (um com vídeo de abertura e música) |
  | Nintendo 64 **(novo na v0.3)** | `switch/rhemu/jogos/n64/` | `.z64`, `.n64` ou `.v64` |
  | Nintendo DS **(novo na v0.3)** | `switch/rhemu/jogos/nds/` | `.nds` |
  | Dreamcast **(novo na v0.3)** | `switch/rhemu/jogos/dc/` | `.chd`, ou `.gdi`/`.cue` com as faixas ao lado (o `.cdi` não abre) |
  | Saturn **(novo na v0.3)** | `switch/rhemu/jogos/saturn/` | `.chd`, ou `.cue` com os `.bin` ao lado |

- [ ] *(Opcional desde a v0.4)* BIOS do PlayStation (a do seu console, 512 KB, por exemplo `scph1001.bin`) em `switch/rhemu/bios/`; sem ela, o PS1 abre com a BIOS livre do RH-Emu. A do Game Boy
      Advance (`gba_bios.bin`) é opcional. PS2, PSP, Nintendo 64 e Nintendo DS não precisam. **(novo na v0.3)** As do
      Dreamcast e do Saturn **ainda não**: a parte 7d testa primeiro sem elas.
- [ ] (Opcional) Instale uma demo gratuita da eShop na NAND original: ela vira o app fixo na parte 3 (`LEIA-ME.txt`,
      parte 3).
- [ ] Bateria acima de 20% ou carregador ligado. Ponha o microSD no console.

Jogos, BIOS, chaves, o `nuvem.ini`, as contas e o `backup/` ficam só no seu cartão: **nunca** vão para o GitHub, a
nuvem do projeto ou o zip.

## 1. RH Boot (detalhes em `testes.md`, partes 1 a 7)

- [ ] Ligar: aparece a tela do RH Boot (logo "RH", hora, bateria) com **NAND original** e o cartão da emuNAND, sem
      contagem. Rodapé **"RH Pack v0.4.4"**. Acentos certos. Embaixo, à direita, **Avançado** e **Desligar**.
- [ ] **Desligar**: com o direcional para a direita ou para baixo, **Desligar** fica com a borda azul; A desliga na hora.
      Ligue de novo: o RH Boot volta igual. Repita sem Joy-Con (**VOL-** até ele e **POWER**) e pelo toque.
- [ ] Controles: toque; Joy-Con (direcional escolhe, A inicia, X marca a caixa, + abre **Avançado**, B volta); sem
      Joy-Con, VOL+/VOL- escolhem, os dois juntos abrem **Avançado** e POWER confirma.
- [ ] **NAND original** com a caixa **Usar padrão** desmarcada: "Iniciando NAND original..." e o sistema liga sem
      Atmosphère (Configurações > Sistema sem "AMS"). Desligar e ligar: o menu volta, sem contagem.
- [ ] **(corrigido na v0.3)** A NAND original liga sem nada do pack e não é alterada: na versão (Configurações >
      Sistema) só o número, **sem "AMS"**. No leitor, o `bootloader/hekate_ipl.ini` tem em `[NAND original]` só
      `pkg3=atmosphere/package3`, `stock=1` e `emummc_force_disable=1`. Se você mudou essa entrada, o RH Boot volta
      ela ao original ao abrir (o ini de antes fica em `bootloader/hekate_ipl-anterior.ini` e o log diz
      "[NAND original]: estava diferente").
- [ ] **(corrigido na v0.3)** Em nenhuma parte deste roteiro o log `rhpack/logs/rhboot-emunand.txt` pode ter a linha
      **"escrita na NAND original bloqueada"** (a trava do RH Boot recusou uma escrita na memória interna). Se
      aparecer, mande o log: a NAND original não foi mexida, mas algo tentou.

**emuNAND (novo na v0.3, Correção emuNAND).** Faça **um** dos dois casos, o que for o seu:

- [ ] **A. microSD sem pasta `emuMMC`** (microSD novo, ou você tirou a pasta antiga): **Criar emuNAND** mostra o tamanho,
      o espaço livre e o backup marcado. Iniciar: backup (`backup/<número>/BOOT0`, `BOOT1`, `partitions/PRODINFO`),
      depois a cópia com barra e porcentagem. Tempo: ____ min. No fim, **"emuNAND criada"** (pasta `emuMMC/SD00`) e o
      cartão vira **Entrar na emuNAND**.
- [ ] **B. microSD com a emuNAND que a v0.2 deixou** (a que disse "Não deu certo"): se o cartão já mostra **Entrar na
      emuNAND**, entre e confira que liga (nada a fazer). Se mostra **Criar emuNAND**, a janela oferece primeiro
      **"Usar a emuNAND que já está no microSD (emuMMC/SDxx)"**: A grava só o `emummc.ini` ("emuNAND ligada", nada é
      copiado, leva segundos) e o cartão vira **Entrar na emuNAND**. Pastas `emuMMC/SDxx` de cópias que não terminaram
      aparecem em **"Apagar cópias incompletas"**, com o espaço que ocupam.
- [ ] Nos dois casos fica o log **`rhpack/logs/rhboot-emunand.txt`** (baixe na parte 2 pelo RH Transfer, como
      `rhboot-emunand.txt`): bateria, espaço livre e cluster, a NAND (BOOT0/BOOT1/GPP), o backup, "Pasta prevista:
      emuMMC/SD00" (ou a usada), "Parte eMMC/00 copiada" (e 01, 02…) e "Finished!" (só no caso A), "emummc.ini:
      enabled=1, sector=0x0, path=emuMMC/SD..", as conferências com "passou" e "Na tela: emuNAND criada" (ou "emuNAND
      ligada"), sem o número do console (aparece `<sn>`). Se der errado, a tela diz "Parou na etapa: …" e "Log:
      rhpack/logs/rhboot-emunand.txt": mande o log.
- [ ] **(corrigido na v0.3)** No caso A, a janela **Criar emuNAND** tem embaixo do backup a caixa **"Copiar também os
      jogos instalados no microSD"** (Y): marcada se cabe, desmarcada com o motivo se não cabe. Marcada, a cópia vira
      "Passo 3 de 3" e o fim diz quantos arquivos foram copiados. Os jogos ficam em `emuMMC/SDxx/Nintendo`; a pasta
      `Nintendo` da raiz continua igual (mesmo tamanho e arquivos). No log: "Cópia dos jogos: copiados N arquivos" e "A
      pasta Nintendo da raiz só foi lida".
- [ ] **(corrigido na v0.3)** O `emuMMC/emummc.ini` tem `nintendo_path=emuMMC/SDxx/Nintendo` (a mesma pasta do
      `path`). Se estava `Nintendo` (o de uma emuNAND antiga), o RH Boot corrige ao entrar e guarda o de antes em
      `emuMMC/emummc-anterior.ini`.
- [ ] No leitor, guarde a pasta `backup/` num lugar seguro (é do seu console; nunca compartilhe).
- [ ] **Entrar na emuNAND**: "Iniciando emuNAND...", primeiro boot com "Horizon OC has been installed", Configurações >
      Sistema com "AMS" e "E". Ultrahand abre com L + baixo + R3; **RH Perfis** troca o perfil.
- [ ] **(corrigido na v0.3)** A emuNAND não fala com a Nintendo: **não** abra a eShop nem entre na conta Nintendo nela.
      Configurações > Internet > Testar conexão: conecta (o teste vai para o servidor do guia, `95.216.149.205`), mas
      nada da Nintendo responde. No leitor: em `atmosphere/hosts/` só o `emummc.txt` (a Atmosphère pode criar um
      `default.txt` sozinha; não há `sysmmc.txt`).
- [ ] **(corrigido na v0.3)** Nas duas (NAND original e emuNAND): Configurações > Gerenciamento de dados, desligue
      **"Arquivar software automaticamente"** (o sistema da Nintendo pode arquivar jogos sozinho quando falta espaço).
- [ ] **(corrigido na v0.3)** **Avançado > Copiar jogos do microSD para a emuNAND**: a janela mostra quantos arquivos há
      na raiz e quantos faltam na emuNAND e diz "A cópia é uma foto de agora."; **Copiar** termina em "Jogos copiados"
      (o que já estava fica e é pulado). VOL+ e VOL- juntos cancelam ("Cópia cancelada").
- [ ] **Usar padrão** marcada: "Liga sozinho em 3 s. Segure VOL- para voltar aqui."; no boot seguinte, "Iniciando
      emuNAND em 3...", e segurar **VOL-** abre o menu. Deixe no fim como preferir.
- [ ] **Avançado > Nyx original**: abre o Nyx; aba **About** com a linha "RH Boot (RH Pack), baseado no hekate do
      CTCaer"; **Home > Reload > Reload** volta ao RH Boot. Não abra o `hekate_oficial.bin`.
- [ ] **(novo na v0.3)** (Só OLED/Lite) **Avançado > Undervolt**: os seis (Padrão e Níveis 1 a 5) aparecem liberados,
      sem "Bloqueado", com **Em uso** no atual. Escolha direto o **Nível 2** (A): aparece "**Nível 2 não testado**" com
      "Este nível não foi testado neste console. Se ele travar, o RH Boot volta sozinho para o último nível que
      funcionou." **B** volta à lista; **A** de novo e **A** em "Continuar e iniciar": a emuNAND liga. Espere o menu
      inicial do console por **mais de 1 minuto** e desligue. Ligue de novo: o RH Boot abre o menu (o "Usar padrão" fica
      desligado até aqui) e, em Avançado > Undervolt, o Nível 2 está **Em uso**, sem "conferindo".
- [ ] **(novo na v0.3)** Segure **VOL-** ao ligar: no rodapé da tela inicial aparece **Y Voltar o undervolt para
      Padrão**; **Y** → "O undervolt da emuNAND voltou para o Padrão".
- [ ] (Só OLED/Lite) **Testar estabilidade** (Y na lista) no Nível 1, jogar 10–15 min, responder "O nível 1 ficou
      estável?" (detalhes em `testes.md`, parte 7).

## 2. RH Transfer 0.2.4 (antes do RH Setup, para mandar um tema e os jogos)

- [ ] Na emuNAND, abra o **Álbum**: abre o **RH Setup** sozinho (é a primeira vez). Aperte **+** > **Sair** só para
      chegar ao RH Launcher agora; o RH Setup é testado na parte 3. Abra **RH Transfer** (fixo no topo da lista).
- [ ] A tela mostra o QR Code, o link e o código de 4 números. Com o celular na mesma Wi-Fi, abra o link (ou a câmera
      no QR), digite o código se pedir.
- [ ] Destino **Temas**: mande um `.nxtheme` → chega em `themes/`.
- [ ] Destino **Homebrew**: mande um `.nro` qualquer → chega em `switch/` e aparece na lista do RH Launcher.
- [ ] Destino **Jogos para instalar**: mande um `.nsp` seu (jogo ou demo) → chega em `rhpack/instalar/`; instale pelo
      **DBI**: **Browse SD Card** > `rhpack` > `instalar` > o arquivo > **Install** > **SD Card**.
- [ ] **(novo na v0.3)** Destino **Jogos do RH-Emu**: a lista de consoles da página tem os **15 prontos** e o **Nintendo
      3DS (em breve)**. Mande um `.gba` → chega em `switch/rhemu/jogos/gba/`; um `.cue` com os `.bin` dele juntos → os
      dois em `jogos/ps1/`; um `.iso` → a página pergunta **"Qual console?"** (PlayStation, PlayStation 2, PSP, Dreamcast
      ou Saturn) e grava na pasta escolhida; um `.z64` vai sozinho para `jogos/n64/` e um `.nds` para `jogos/nds/`. Um
      `.3ds` aparece com o aviso de que o RH-Emu ainda não roda esse console. Mande assim os jogos que faltam da parte 0.
- [ ] **(novo na v0.4.3)** A página tem só **quatro destinos**: Jogos para instalar, Homebrew, Temas e Jogos do RH-Emu.
      **BIOS do RH-Emu** e **Nuvem do RH-Emu** saíram: a BIOS (se quiser usar a do seu console) vai direto no cartão, em
      `switch/rhemu/bios/`, com o microSD no PC; a nuvem do RH-Emu não precisa de arquivo (só o QR Code, parte 7.0g).
- [ ] **(novo na v0.4.3) Velocidade:** ponha o console e o celular (ou o PC) no **Wi-Fi de 5 GHz** do roteador, perto dele.
      Mande **um jogo de uns 1 GB** pelo navegador (destino **Jogos para instalar**). Durante o envio, a tela do console
      mostra, embaixo da barra, os **MB/s** (em azul, a velocidade dos últimos segundos) e **"falta ..."**; a página mostra
      os mesmos números. **Anote os MB/s** da tela no meio do envio e o que aparece no **"Concluído"** (a média do arquivo,
      ex.: "em /rhpack/instalar/ (9,8 MB/s)"). Na v0.4.2 eram uns 0,9 MB/s. A tela não apaga e o console não dorme
      enquanto o arquivo chega. Depois, **Pegar do console** → `rh-transfer-log.txt` e guarde para o Claude ler: as
      linhas `rede: configuração ...` (qual buffer o Switch aceitou), `rede: Wi-Fi com prioridade`, `processador: rápido`,
      `thread de rede: núcleo 1`, `thread de gravação: núcleo 2` e a `envio: medição "<jogo>": ...` (quanto foi rede,
      quanto foi cartão e quanto a rede ficou parada esperando o cartão). Se der, repita no Wi-Fi de 2,4 GHz e anote também.
- [ ] **(novo na v0.3)** **4. Pegar do console** → **Ver arquivos**: aparecem os logs do RH-Emu, do RH Boot
      (`rhboot-emunand.txt`, baixe agora) e dos apps do RH, o Relatório do teste (depois de gerado) e os relatórios de
      erro do Atmosphère. Baixar um abre ou salva o arquivo no celular. O `nuvem.ini`, `nuvem/conta.txt`,
      `conquistas/` (a fila e a conta do RetroAchievements), BIOS e jogos **nunca** aparecem.
- [ ] **+** sai e volta ao RH Launcher (durante um envio, o primeiro **+** só avisa; o segundo cancela e apaga o incompleto).
- [ ] Se algo der errado: na próxima abertura, Pegar do console → `rh-transfer-log.txt`, e a foto da tela.

> Como o RH Setup saiu com **Sair**, ele não abre mais sozinho: abra-o pela lista do RH Launcher na parte 3.

## 3. RH Setup 0.4.1 (detalhes em `testes.md`, parte 12)

- [ ] Abra **RH Setup** pela lista do RH Launcher: começa no passo **"1 Tema"**; o canto de cima mostra o modelo certo
      (Switch OLED ou Switch Lite). **(novo na v0.3)** São **4 telas** e o fim: 1 Tema · 2 Perfil · 3 App fixo · **4
      Nuvem do RH-Emu**. **(novo na v0.4.4)** Agora são **5 telas**: a 5 é **Conquistas**.
- [ ] **(novo na v0.3) Instalar todos os temas (primeiro boot):** na tela 1, a primeira opção é **"Instalar todos os
      temas (TOTK Pattern)"**, já marcada ("Atual"), com "5 temas de uma vez". A > **Abrir o NXThemes**: o NXThemes abre
      com os 5 na lista ("Install theme(s) from external source"); aperte **+**. Se ele perguntar dos patches do menu,
      anote a pergunta e escolha continuar. No fim, "Installation completed." (anote se aparecer "failed to install" e
      qual) > **Exit to homebrew launcher**: o RH Launcher abre o RH Setup no passo 2 com **"Voltou do NXThemes: os 5
      temas entraram. O tema aparece depois de reiniciar o console"** (ou "k de 5 ... não entrou: ..."; anote). Siga as
      telas; o **Fim** mostra "Temas: Os 5 temas entraram". Reinicie (a tela Fim já pede) e confira as **5 telas** com o
      desenho TOTK Pattern: Home, Todos os apps, tela de bloqueio, escolher usuário e Configurações. Mande o
      `switch/rhsetup/log.txt` (linhas "tema totk-...: entrou" e "instalar todos: 5 de 5 temas entraram").
- [ ] **Tema (um só):** abra o RH Setup de novo pela lista; na tela 1, desça até o `.nxtheme` da parte 2, A > **Abrir o
      NXThemes** abre já na tela de instalar; instalar e sair volta ao RH Setup no passo 2 com "Voltou do NXThemes".
      X na tela 1 pula sem abrir o NXThemes.
- [ ] **Perfil:** **Desempenho** (no Status Monitor, num jogo: OLED portátil 1963/768 MHz; Lite 1785/614 MHz); voltar
      com B e escolher **Original** volta ao de fábrica.
- [ ] **App fixo:** a lista mostra jogos e apps com nome e ID, demos primeiro com a etiqueta **"Demo"**. Escolha a
      demo (ou um jogo que você não use).
- [ ] **(novo na v0.4.3)** **Nuvem do RH-Emu:** "Nuvem dos saves: entre com a sua conta do Google pelo QR", um item
      **Entrar com a conta do Google** com **"Não ligada"**, e nada de ID, chave, `.json` ou QR do próprio RH Setup. Aperte
      **X** para pular (a nuvem é feita na parte 7.0k): o fim mostra "Nuvem dos saves: Não ligada (depois: RH-Emu, − →
      Nuvem, ou RH Launcher → Ajustes)".
- [ ] **(novo na v0.4.4)** **Conquistas:** "Conquistas: entre com a sua conta do RetroAchievements", um item **Entrar no
      RetroAchievements** com **"Não ligada"**, sem teclado nem senha no RH Setup. Aperte **X** para pular (o login é feito na
      parte 7.0n): o fim mostra **Conquistas** com "Não ligada (depois: RH-Emu, − → Conquistas, ou RH
      Launcher → Ajustes)".
- [ ] A tela **Fim** pede para reiniciar; reinicie.
- [ ] Abrir o app fixo **sem segurar R**: abre o RH Launcher **sem** a pílula "Modo Álbum: memória limitada".
      Segurando **R**: abre a demo/jogo normal. O Álbum abre o RH Launcher com "Modo Álbum"; segurando R, o Álbum de
      verdade.
- [ ] **(corrigido na v0.3)** Segure R ao abrir qualquer jogo para abrir o RH Launcher com a memória cheia; abrir o
      Álbum abre o RH Launcher em modo applet; segurando R no Álbum, abre o Álbum de verdade. Confira: abra **outro
      jogo** (não o app fixo) **segurando R** → abre o RH Launcher **sem** a pílula "Modo Álbum"; nele, abra o
      **RH-Emu** → abre **sem** o aviso "Aberto pelo Álbum"; feche. Pelo RH Transfer ("4. Pegar do console"), o
      `switch/rhemu/log.txt` começa com **`RH-Emu 0.3.0 — modo ..., memória ...`**, **sem** "APPLET" (fora do modo
      applet): anote essa linha. Abra o mesmo jogo **sem** segurar R: o jogo abre normal. (D3-29)

## 3b. NXThemes: os 5 temas pelo próprio NXThemes

O pack não aplica nenhum tema sem você mandar; os cinco já entraram pela parte 3 ("Instalar todos os temas"). Aqui só
o caminho de dentro do NXThemes, na emuNAND.
- [ ] Abra o **NXThemes Installer** (fixo no topo do RH Launcher). Em **Themes**, aparecem os cinco `totk-...`.
- [ ] **(novo na v0.3)** **Y** liga a seleção de vários; marque os cinco com A (o topo mostra "(5 selected)") e aperte
      **+**: instala os cinco por cima dos da parte 3, sem erro.
- [ ] Reinicie (o NXThemes pede) e confira as cinco telas com o desenho "TOTK Pattern".
- [ ] Se uma tela ficar estranha ou o console travar no boot: no NXThemes, **Uninstall theme** volta ao tema de fábrica.
      Anote qual tema deu problema. Na NAND original nada muda.

## 4. RH Launcher 0.3.5 (detalhes em `testes.md`, parte 9)

- [ ] Pelo Álbum: título "RH Launcher", pílula amarela **"Modo Álbum: memória limitada"** no topo.
- [ ] Os dois primeiros são **NXThemes Installer** e **RH Transfer**, com o alfinete e "Fixo". `hbmenu.nro` não aparece.
- [ ] Rodapé: **A Abrir · Y Favorito · L R Aba · + Sair**. Y num app comum (DBI): "DBI entrou nos favoritos"; Y no RH
      Transfer: "RH Transfer é fixo e não pode ser desfixado". Abas **Favoritos** e **Recentes** com L/R.
- [ ] Pelo Álbum, **RH-Emu**, **GeForce NOW**, **Xbox Cloud Gaming** e **Moonlight (streaming do PC)** têm a etiqueta
      **"Pesado"**; A abre a caixa "Este app precisa de memória cheia. Abra pelo app fixo (escolhido no RH Setup)." com
      **Voltar** marcado. Pelo app fixo, abrem direto.
- [ ] **(novo na v0.3)** Aba **Ajustes** (L/R, depois do RH Updater), com **Relatório do teste** e **Nuvem do RH-Emu**.
      **Relatório do teste** → A: o rodapé diz "Relatório gravado. Baixe pelo RH Transfer: Pegar do console.". **Nuvem
      do RH-Emu** → A: **(novo na v0.4.3)** abre o **RH-Emu** direto na tela da nuvem (não mais o RH Setup); B volta ao RH
      Launcher (o resto na parte 7.0k). **(novo na v0.4.4)** O terceiro item, **Conquistas do RH-Emu**, abre o RH-Emu na página
      de entrar no RetroAchievements; B volta (o resto na parte 7.0n). (O relatório é baixado e conferido nas partes 7h e 10.)
- [ ] **(novo na v0.3)** **Cópias em `switch/MeusApps/`.** Abra a pasta pelo **DBI** (Browse SD Card → `switch` →
      `MeusApps`; o RH Transfer não navega em pastas, ele só manda e pega arquivos): estão as 17 cópias
      `RH-Launcher.nro`, `RH-Emu.nro`, `RH-Transfer.nro`, `RH-Setup.nro`, `GeForce-NOW.nro`, `Xbox-Cloud-Gaming.nro`,
      `Moonlight.nro`, `DBI.nro`, `JKSV.nro`, `Homebrew-App-Store.nro`, `NXThemes-Installer.nro`, `PortNX.nro`,
      `SysDVR-Config.nro`, `Ultrahand-Reload.nro`, `Daybreak.nro`, `Haze.nro` e `Reboot-to-Payload.nro`, e o
      `LEIA-ME.txt`, que diz onde fica cada original. O tamanho de cada cópia é o do original (ex.: `DBI.nro` e
      `switch/DBI/DBI.nro`).
- [ ] **(novo na v0.3)** A lista do RH Launcher (aba Todos) **não** mostra os apps duas vezes: nenhum aparece em dobro
      e nada de `MeusApps` entra na lista.
- [ ] **(novo na v0.3)** **Trocar um .nro à mão:** baixe no celular o `NXThemesInstaller.nro` de outra versão (ex.:
      `nxt-3.0.0`, na página github.com/exelix11/SwitchThemeInjector/releases). Pelo **RH Transfer**, destino
      **Homebrew**, mande esse arquivo e aceite **substituir** (vai para `switch/NXThemesInstaller.nro`). Saia com **B**,
      e o RH Launcher abre de novo. Abra o RH Transfer outra vez, **4. Pegar do console** → `rh-launcher-log.txt` e
      confira a linha **"MeusApps: NXThemes-Installer.nro trocada (diferente do original; ...)"**. No DBI, a
      `switch/MeusApps/NXThemes-Installer.nro` fica com o tamanho do novo. Depois, o RH Updater (parte 5) devolve a
      versão do pack e troca a cópia de novo.
- [ ] Sair de um app volta ao RH Launcher; **+** no RH Launcher sai.

## 5. RH Updater (aba do RH Launcher; detalhes em `testes.md`, parte 10)

- [ ] Com Wi-Fi, **R** até a aba **RH Updater**: procura sozinha ("Procurando ..."). Com o zip recém-instalado, tudo
      **"Em dia"**. Atmosphère **1.12.3** e Horizon OC **2.6.2**: **Em dia** (nenhum terceiro trocou de versão na v0.3).
- [ ] RH Boot, RH Launcher, RH Transfer, RH Setup e RH-Emu: **Em dia** (a release mais nova é a **v0.3**); se aparecer
      **Pelo zip** ("Atualize pelo zip da release"), o console não enxergou as releases: não é erro.
- [ ] No leitor, `switch/rh-launcher/fonte-rh.ini` tem `repositorio=Rholow/rhos`.
- [ ] Wi-Fi desligado + **X**: "Sem internet", nada quebra.
- [ ] **Um app:** no leitor, `switch/rh-launcher/versoes.ini` com `NXThemes Installer=nxt-3.0.0`; X, a linha fica
      **Atualizar**; A: janela "Atualizando" e "Pronto"; o NXThemes abre. **(novo na v0.3)** No `rh-launcher-log.txt`
      (Pegar do console) aparece "MeusApps: NXThemes-Installer.nro trocada": o RH Updater troca a cópia junto.
- [ ] **Atualizar tudo:** no leitor, `DBI=900`, `Hekate oficial=v6.5.5`, `MissionControl=v0.16.0`; X, **Atualizar tudo
      (3)**, A; no fim "Reiniciando no RH Boot em 5 s" e o console volta **no RH Boot** (o `payload.bin` continua o RH
      Boot). Os 3 ficam **Em dia**.
- [ ] **Recusa:** `[Teste]` com `repositorio=shchmue/Lockpick_RCM` e `arquivo=Lockpick_RCM.bin` no fim do
      `updater.ini` → **Recusado**. Apague depois.
- [ ] **Firmware:** a linha "Firmware" mostra "emuNAND X · NAND original X". Com as duas iguais, **Preparar** abre
      "Pronto para a NAND original". O teste completo espera sair um firmware novo (`testes.md`, partes 8 e 10).

## 6. Extras (detalhes em `testes.md`, parte 13)

- [ ] Homebrew App Store (`switch/appstore/`) carrega a lista; JKSV lista os saves; SysDVR Settings
      (`switch/SysDVR-conf.nro`) abre; Ultrahand > **Status Monitor** mostra CPU/GPU/RAM/temperatura; um controle USB
      funciona pelo sys-con.
- [ ] PortNX só depois de copiar a sua `prod.keys` para `switch/prod.keys` (opcional).
- [ ] **(novo na v0.3) Mods (na emuNAND, com internet):** na lista do RH Launcher aparecem **"Baixar mods e traduções"**
      e **"Gerenciar mods"** (e as cópias `SimpleModDownloader.nro` e `SimpleModManager.nro` em `switch/MeusApps/`,
      pelo DBI). Abra **Baixar mods e traduções**, escolha um jogo que você tem instalado, um mod pequeno (de
      preferência uma tradução ou uma textura) e baixe: termina sem erro e o mod fica em `mods/<jogo>/<mod>/`. Abra
      **Gerenciar mods** (pela lista ou pelo botão do próprio downloader): o jogo aparece com o mod; **ligue** o mod
      (aplicar) → o jogo abre com o mod (anote o que mudou); volte, **desligue** o mod → o jogo abre como antes. Anote
      o jogo, o mod e se algum dos dois apps fechou sozinho. Na NAND original o jogo continua sem mod.

## 7. RH-Emu 0.4.4 (detalhes e linhas do log em `rhemu/docs/teste-final.md`)

O RH-Emu é sempre aberto com a memória cheia: na tela inicial, abra o app fixo **sem segurar R** (ou qualquer jogo
**segurando R**) → RH Launcher → **RH-Emu**. **(novo na v0.3)** O menu de pausa virou a **barra lateral** (os mesmos **−** e **+** juntos): "Teste de 10
minutos" e "Medir 3 minutos" ficam em **Medir**, e "Voltar à lista de jogos" agora é **Voltar à biblioteca**.

**7.0. Primeiro: o que é novo na v0.4** (uns 90 minutos; detalhes, mensagens e linhas do log em `rhemu/docs/teste-final.md`,
seção "Novo na v0.4"). Nesta ordem. **Se um jogo não abrir ou parar, isso também é resultado:** anote o jogo, o ponto e o
texto da tela e siga.
- [ ] **(novo na v0.4.1; pule se já fez o roteiro do topo) PS2: Budokai 3 e mais um jogo de PS2**, com **Mostrar FPS** ligado: cada um 1 minuto com **Desenho 3D** →
      **Placa de vídeo** e depois 1 minuto com **Processador**. Se a tela ficar preta, **foto** (com o aviso que aparece embaixo). O
      `log.txt` é reescrito a cada abertura: **logo depois de fechar cada jogo**, baixe o **`rhemu-log.txt`** pelo RH Transfer e
      guarde com o nome do jogo e "placa" ou "processador". Passo a passo em `rhemu/docs/teste-final.md`, "Novo na v0.4.1".
- [ ] **Teste de velocidade:** lista do RH-Emu → **−** → **Teste de velocidade**, uma vez **no portátil** e uma **na TV**
      (uns 2 minutos cada; **B** cancela). As duas rodadas ficam no mesmo arquivo.
- [ ] **PS2: Dragon Ball Z - Budokai 3, pela placa de vídeo** (o de fábrica): o RH-Emu não fecha mais. Anote até onde vai,
      se aparece imagem e o FPS. Depois, na barra, **Desenho 3D** → **Processador**, e anote os dois outra vez.
- [ ] Logo depois do Budokai 3, pelo **RH Transfer** (**4. Pegar do console** → **Ver arquivos**), baixe o
      **`rhemu-log.txt`** e o **`rhemu-log-anterior.txt`** e guarde com "budokai" no nome: o log recomeça a cada abertura.
- [ ] **PSP: um `.cso` comercial** (o que dizia "o executável está criptografado"): abre, chega ao jogo, salva; feche,
      abra de novo e o save continua lá.
- [ ] **PlayStation sem a BIOS:** tire a sua de `switch/rhemu/bios/` e abra um jogo: chega ao jogo e salva no cartão.
- [ ] **Fechar pelo HOME:** no mesmo jogo de PlayStation, salve e aperte **HOME** → **Fechar**. Abra de novo: o save está
      lá e **R** na lista ("continuar") volta ao ponto. No **Status Monitor** (Ultrahand: **L + baixo + R3**) a CPU estava
      a 1785 MHz no jogo e voltou ao normal depois de fechar. HOME sem fechar e o sono no meio do jogo: o jogo para e volta.
- [ ] **Um jogo de dois discos** (PS1, PS2, Saturn ou Dreamcast): barra → **Trocar disco** quando o jogo pedir.
- [ ] **Um jogo de Windows CE no Dreamcast** (Sega Rally 2, por exemplo) e, se tiver, **GoldenEye 007** no N64: anote até
      onde vão.
- [ ] **SNES com chip:** Star Fox, Yoshi's Island, Super Mario RPG ou Star Ocean. Anote o FPS.
- [ ] **NES** com um cartucho que antes era recusado (Castlevania III, Punch-Out!!...), **um jogo dentro de um `.zip`** e,
      se tiver, um `.pbp` de PS1, um `.cdi` de Dreamcast ou um `.zso`.
- [ ] **Mais leves:** um jogo de GBA, DS, N64, Dreamcast, Saturn, PS1 e PSP que você já conhece, 3 minutos cada com
      **Mostrar FPS**: imagem, som e velocidade certos; anote o "núcleo N ms" (e o "placa Y ms" nos 3D).
- [ ] **Voltar no tempo** no PS2, no PSP e no Dreamcast (5 s e 10 s): anote se o jogo engasga a cada 4 segundos.
- [ ] **Um jogo 3D aberto pelo Álbum:** aviso de memória antes, **Abrir assim mesmo**, e o app não fecha.
- [ ] **Antes de seguir para a 7a**, pelo **RH Transfer** baixe e guarde para o Claude ler: **`rhemu-teste-velocidade.txt`**,
      **`rhemu-medidas.txt`** e **`rhemu-log.txt`** (o RH-Emu grava `switch/rhemu/teste-velocidade.txt`,
      `switch/rhemu/medidas.txt` e `switch/rhemu/log.txt`).

**7.0b. (novo na v0.4.1) Som sem ruído** (uns 15 minutos; detalhes em `rhemu/docs/teste-final.md`, seção "Novo na v0.4.1"). Só vale com
a v0.4.1 ou mais nova: a v0.4 tinha o ruído. **Se já fez o roteiro do topo, pule esta parte.**
- [ ] **Teste de som**, uma vez: lista do RH-Emu → **−** → **Teste de som**. O apito de 5 s sai liso, sem chiado nem estalo.
- [ ] **Um jogo de NES, um de SNES e um de GBA**, 3 minutos cada, **no portátil** e **na TV**: o ruído sumiu? Anote "limpo", "chiado" ou
      "estalo" em cada um.
- [ ] Um jogo pesado, abaixo de 60 FPS: o som fica mais grave, mas não picota.
- [ ] Pelo **RH Transfer**, baixe e guarde para o Claude ler: **`rhemu-log.txt`**, **`rhemu-teste-som.txt`** e **`rhemu-teste-som.wav`**.

**7.0c. (novo na v0.4.2) Consoles 3D em mais um núcleo do Switch** (pule se já fez o roteiro do topo; uns 25 minutos; detalhes em `rhemu/docs/teste-final.md`, seção "Novo na
v0.4.2"). Só vale com a v0.4.2 ou mais nova. Ligue **Mostrar FPS**.
- [ ] **Um jogo seu de Saturn, um de Dreamcast, um de DS e um de PSP**, 3 minutos cada, no meio do jogo. Anote o **FPS**, o **"núcleo N
      ms"** e a espera da placa (**"placa Y ms"**). A imagem é a mesma de antes, sem piscar nem pedaço faltando.
- [ ] Os mesmos quatro com **`video_thread=0`** no `switch/rhemu/rhemu.ini` (pelo leitor; abra de novo o RH-Emu), no mesmo ponto do jogo. Anote e volte para `1`.
- [ ] Num deles: **voltar no tempo**, **salvar e carregar estado**, **HOME** e sono. O jogo segue do ponto certo.
- [ ] Pelo **RH Transfer**, baixe e guarde para o Claude ler o **`rhemu-log.txt`** depois de cada jogo, com o nome do console.

**7.0d. (novo na v0.4.2) N64, Game Boy Color e chips do SNES** (pule se já fez o roteiro do topo; uns 20 minutos; detalhes em `rhemu/docs/teste-final.md`, seção "Novo na v0.4.2: N64,
Game Boy Color e chips do SNES mais rápidos"). Só vale com a v0.4.2 ou mais nova. Ligue **Mostrar FPS**, no portátil.
- [ ] **Um jogo seu de N64**, 5 minutos: anote o **FPS**, o **"núcleo N ms"** e o **"placa Y ms"**. Imagem e som certos. Depois, o mesmo lugar com
      **`video_thread=0`** no `rhemu.ini`; anote e volte para `1`.
- [ ] **Um jogo seu de Game Boy Color**, 3 minutos: FPS e "núcleo N ms".
- [ ] **Um jogo seu de SNES com SA-1** (Super Mario RPG, Kirby Super Star) **ou SuperFX** (Star Fox, Yoshi's Island), 5 minutos: FPS e "núcleo N ms".
- [ ] **Teste de velocidade** (agora com 13 programas) e, pelo **RH Transfer**, baixe o **`rhemu-teste-velocidade.txt`** e o **`rhemu-log.txt`**.

**7.0e. (novo na v0.4.2) PlayStation 2 mais rápido: o Budokai 3 de novo** (pule se já fez o roteiro do topo; uns 20 minutos; detalhes em `rhemu/docs/teste-final.md`, seção "Novo na
v0.4.2: PlayStation 2 mais rápido"). Só vale com a v0.4.2 ou mais nova. Ligue **Mostrar FPS**, no portátil.
- [ ] **Budokai 3 pela placa** (o de fábrica), até uma luta: a imagem aparece? Anote o **FPS**, o **"núcleo N ms"** e o **"placa Y ms"**. Na v0.4 foram 17,6 FPS
      e 56,4 ms.
- [ ] Pelo **RH Transfer**, baixe o **`rhemu-log.txt`** e guarde com o nome **`placa`**.
- [ ] **A mesma luta pelo processador** (barra lateral → **Desenho 3D** → **Processador**): os mesmos números, e o **`rhemu-log.txt`** guardado como
      **`processador`**. Volte para **Placa**.
- [ ] Imagem sem faixas nem pedaço faltando, dos dois jeitos. **Salvar e carregar estado** e **HOME** no meio da luta: segue do ponto certo.

**7.0f. (novo na v0.4.2) A lista nova do RH-Emu e as capas** (pule se já fez o roteiro do topo; uns 25 minutos; detalhes em `rhemu/docs/teste-final.md`, seção "Novo na
v0.4.2: a lista nova, a letra lisa e as capas"). Só vale com a v0.4.2 ou mais nova. Pelo menos 5 jogos de 3 consoles no cartão.
- [ ] **No portátil e na TV:** os consoles numa linha em cima, os jogos numa coluna, letra lisa, e **a barra de baixo inteira** (A, Y, ←→,
      L R, X, − e +), nada cortado nem por cima de outro texto. Esquerda e direita trocam o console, cima e baixo o jogo, L e R a letra.
- [ ] **Capas baixando com internet:** sem internet aparece o quadro do console; com internet as capas chegam uma por vez, sem travar a lista,
      e um jogo aberto no meio abre normal.
- [ ] **"Escolher capa" num jogo sem capa:** Y no jogo → **Escolher capa** → escolha um dos nomes: a capa aparece e continua depois de fechar e
      abrir o RH-Emu. Teste também **Buscar pelo nome** e **Apagar capa**.
- [ ] Depois de um **RH Updater** (parte 5), as capas continuam em `switch/rhemu/capas/`.

**7.0g. (novo na v0.4.2) Nuvem só com o QR Code** (pule se já fez o roteiro do topo; uns 15 minutos; detalhes em `rhemu/docs/teste-final.md`, seção "Novo na v0.4.2: a
nuvem só com o QR"). Só vale com a v0.4.2 ou mais nova: o RH-Emu dela já traz o cliente do Google dentro (os dois secrets foram gravados e o app do
Google está "Em produção", D42-24). Não precisa de `nuvem.ini`: tire o seu do cartão para este teste.
- [ ] **Entrar pelo QR:** no RH-Emu, na lista, **−** → **Nuvem**: o QR e o código aparecem na hora. Câmera do celular no QR, digite o
      código, escolha a sua conta e **Permitir**. A tela do console fecha sozinha.
- [ ] **Enviar um save:** jogue um jogo, salve dentro dele e **Voltar à biblioteca**. **−** → **Nuvem** → **Arquivos na nuvem** → o save
      do jogo → **Enviar** (ou ele já aparece "iguais", porque subiu sozinho ao fechar).
- [ ] **Apagar do cartão:** no mesmo save, **Apagar do cartão** e A de novo: a lista diz "só na nuvem".
- [ ] **Baixar de volta:** **Baixar para o cartão**: "iguais" de novo, e o jogo abre com o save.
- [ ] **Sair da conta:** **B** → **Sair da conta**. **−** → **Nuvem** volta a mostrar o QR.
- [ ] Anote qualquer mensagem com **"Em produção"** (não devia aparecer: o app do Google já foi publicado) e mande o `rhemu-log.txt` (a linha "cliente do
      Google: o embutido no RH-Emu").

**7.0h. (novo na v0.4.2) Budokai 3 e God of War: Ghost of Sparta com imagem** (pule se já fez o roteiro do topo; uns 20 minutos; detalhes em `rhemu/docs/teste-final.md`,
seção "Novo na v0.4.2: PS2 e PSP abrindo e com imagem"). Só vale com a v0.4.2 ou mais nova, com o `rhemu.ini` como veio.
- [ ] **Budokai 3 (PS2) pela placa**, 1 minuto: aparece a abertura e o RH-Emu não fecha. Pelo **RH Transfer**, guarde o **`rhemu-log.txt`** como
      **`ps2-placa`**.
- [ ] **Budokai 3 pelo processador** (barra lateral → **Desenho 3D** → **Processador**), 1 minuto. Guarde como **`ps2-processador`**. Volte para **Placa**.
- [ ] **God of War: Ghost of Sparta (PSP) pela placa**, 2 minutos: aparecem os logotipos e o menu. Guarde como **`psp-placa`**.
- [ ] **O mesmo pelo processador.** Guarde como **`psp-processador`**.
- [ ] Com a tela preta, espere **35 segundos** antes de sair (o log escreve onde o jogo parou).
- [ ] **Se fechar com "O software foi fechado":** abra o RH-Emu mais uma vez, guarde o `rhemu-log.txt` e também o arquivo **`.log` mais novo**
      da pasta **`atmosphere/crash_reports`** do cartão.

**7.0i. (novo na v0.4.2) Dois jogadores, vibração, trapaças e patches** (pule se já fez o roteiro do topo; uns 25 minutos; detalhes em `rhemu/docs/teste-final.md`,
seção "Novo na v0.4.2: dois jogadores, vibração, trapaças e patches").
- [ ] **Dois controles num jogo de dois:** menu do jogo → **Controles** → **Trocar controles**, um Joy-Con de lado para cada pessoa:
      cada um mexe o seu personagem.
- [ ] **Vibração num jogo de PS1 ou N64** (no N64, **Controles → Acessório do controle: Rumble Pak**): vibra quando o jogo manda; na
      pausa para; **Vibração: Desligada** não vibra.
- [ ] **Uma trapaça ligada e desligada:** menu → **Trapaças** → **Baixar trapaças deste jogo**, ligue uma e veja mudar no jogo,
      desligue e veja voltar.
- [ ] **Uma tradução de fã num jogo seu:** o patch em `switch/rhemu/patches/<console>/<nome do jogo>/`, menu → **Patches** → ligar,
      fechar e abrir o jogo: vem traduzido, e o save é outro.

**7.0j. (novo na v0.4.2) Um jogo pesado em Exato, Equilibrado e Rápido** (pule se já fez o roteiro do topo; uns 20 minutos; detalhes em `rhemu/docs/teste-final.md`, seção
"Novo na v0.4.2: otimizações de velocidade"). Um jogo seu que fica lento, sempre no mesmo ponto, com **Mostrar FPS** ligado.
- [ ] Barra lateral → **Otimizações** → **Modo de velocidade**: **Exato**, 1 minuto. Anote FPS e "núcleo N ms" (e "placa Y ms", se aparecer).
- [ ] O mesmo em **Equilibrado**: o som continua sem falha.
- [ ] O mesmo em **Rápido**: anote se a imagem ficou com defeito ou se o jogo falhou (pode acontecer).
- [ ] **Voltar ao padrão**.

**7.0k. (novo na v0.4.3) A nuvem com um login só: o QR do RH-Emu também pelo RH Launcher e pelo RH Setup** (uns 15 minutos;
detalhes em `rhemu/docs/teste-final.md`, seção "Novo na v0.4.3"). O RH Setup e o RH Launcher não pedem mais ID nem chave: os dois
abrem a mesma tela do QR do RH-Emu e voltam sozinhos. Sem `nuvem.ini` no cartão.
- [ ] **Entrar pelo RH Launcher:** sem conta ligada (se tiver, RH-Emu → **−** → **Nuvem** → **Sair da conta** antes), **RH
      Launcher** → **Ajustes** → **Nuvem do RH-Emu** → **A**: o RH-Emu abre **direto na tela do QR** (sem a lista de jogos). O
      rodapé diz "**B** voltar para o RH Launcher". Câmera do celular no QR, digite o código, escolha a conta e **Permitir**: o
      console diz "Conta do Google ligada. Voltando para o RH Launcher..." e o RH Launcher aparece sozinho.
- [ ] **Ver que o RH-Emu já mostra a conta ligada:** **Ajustes** → **Nuvem do RH-Emu** → **A** de novo: agora abre a **página
      Nuvem** do RH-Emu (com **Arquivos na nuvem** e **Sair da conta**, sem QR). **B** volta ao RH Launcher. Abra o RH-Emu
      pela lista: no alto, "Nuvem em dia" (ou "trabalhando").
- [ ] **Pelo Álbum:** abra o RH Launcher pelo **Álbum** e faça **Ajustes** → **Nuvem do RH-Emu**: abre a página Nuvem **sem** o
      aviso "Aberto pelo Álbum". **B** volta.
- [ ] **O RH Setup mostra "Conta ligada":** abra o **RH Setup** pela lista do RH Launcher, **X** até a tela 4: o item diz
      **"Ver a conta no RH-Emu"** com **"Conta ligada"**, e o botão é **A Ver no RH-Emu**.
- [ ] **Sair da conta no RH-Emu e ver o RH Setup mostrar "Não ligada":** na tela 4 do RH Setup, **A**: abre a página Nuvem do
      RH-Emu; **Sair da conta**: a página fica, agora com **Entrar com o Google**. **B**: volta ao **RH Setup**, na tela 4, com
      "Voltou do RH-Emu: a conta não foi ligada" e o item com **"Não ligada"**.
- [ ] **Entrar pelo RH Setup:** na mesma tela 4, **A**: o QR aparece; entre pelo celular. O RH-Emu volta sozinho para o **RH
      Setup**, que já está no **Fim**, com "Voltou do RH-Emu: conta do Google ligada" e **"Nuvem dos saves: Conta ligada"**.
      **A** conclui.
- [ ] **B no QR:** abra a tela 4 de novo (RH Setup pela lista), saia da conta (como acima) e, no QR, aperte **B** sem entrar:
      volta ao RH Setup, tela 4, com **"Não ligada"**. **X** pula.
- [ ] Mande o `rhsetup-log.txt` (linhas "abrindo o RH-Emu na tela da nuvem" e "voltou do RH-Emu: conta ligada"/"não ligada") e o
      `rhemu-log.txt` (linhas "Aberto só para a nuvem (--nuvem)" e "Volta para ...").

**7.0o. (novo na v0.4.5) PS2 passando do quadro 1** (uns 5 minutos; só com a v0.4.5 instalada; detalhes e as linhas do log em
`rhemu/docs/teste-final.md`, "Novo na v0.4.5: PS2 passando do quadro 1"). Não depende de nenhuma outra parte e substitui a 7.0m.
- [ ] Abra o **Dragon Ball Z - Budokai 3** com **Desenho 3D** em **Placa de vídeo**, espere **60 segundos** e anote **o que aparece na
      tela** (nada, logotipo, vídeo, menu ou uma mensagem de parada, com o título dela).
- [ ] Feche e, antes de abrir o RH-Emu de novo, no **RH Transfer → 4. Pegar do console**, baixe e mande o log do RH-Emu
      (`sdmc:/switch/rhemu/log.txt`), o `comparacao-<jogo>.txt` (só existe se o jogo parou) e, **se existir**, o
      `comparacao-ps2-preso.txt`.

**7.0m. (novo na v0.4.4) PS2 saindo da tela preta** (uns 5 minutos; só com a v0.4.4 instalada; detalhes em `rhemu/docs/teste-final.md`,
"Novo na v0.4.4: PS2 saindo da tela preta"). Não depende de nenhuma outra parte.
- [ ] Abra o **Dragon Ball Z - Budokai 3** com **Desenho 3D** em **Placa de vídeo**, espere **30 segundos** e anote **o que aparece**.
- [ ] Feche pela barra (**Voltar à biblioteca**) e, no **RH Transfer → 4. Pegar do console**, baixe o log do RH-Emu (`sdmc:/switch/rhemu/log.txt`)
      e, **se existir**, o `sdmc:/switch/rhemu/ps2-preso.txt`, que na lista aparece como `comparacao-ps2-preso.txt` e chega como
      `rhemu-comparacao-ps2-preso.txt`. Mande os dois.

**7.0n. (novo na v0.4.4) Login das conquistas** (uns 15 minutos; detalhes em `rhemu/docs/teste-final.md`, "Novo na v0.4.4:
login das conquistas"). Precisa do Wi-Fi e da conta do `retroachievements.org` (o **nome de usuário**, não o e-mail, e a senha).
O RH Setup e o RH Launcher não têm login próprio: os dois abrem a mesma página do RH-Emu e voltam sozinhos.
- [ ] **Sair da conta:** se já estiver ligada, RH-Emu → **−** → **Conquistas**: diz "**Conectado como** <você>." e tem **Sair da
      conta** (não mais "Desligar esta conta"). **Sair da conta**.
- [ ] **O teclado:** **Conquistas** → **Entrar**: abre a página "**Entrar no RetroAchievements**", com a frase "Use o nome de
      usuário e a senha... nunca a senha." e as linhas **Usuário**, **Senha**, **Entrar** (apagada) e **Digitar pelo celular**.
      **Usuário** → A: o teclado do Switch tem o título "Usuário do RetroAchievements" e, embaixo, "**Passo 1 de 2**: o nome da
      conta, não o e-mail". **Senha** → A: "Senha do RetroAchievements" com "**Passo 2 de 2**" (se o subtexto não aparecer, o
      campo diz "Passo 2 de 2: sua senha"). Anote se algum dos dois não aparecer.
- [ ] **Senha errada de propósito:** digite o usuário certo e uma senha errada, **Entrar**: a mensagem em amarelo "**O site não
      aceitou o usuário ou a senha. Confira o nome de usuário (não o e-mail) e a senha.**", nada em inglês. Corrija **só a
      Senha** (o usuário continua lá) e **Entrar**: "Entrando como <você>..." e depois "**Conectado como** <você>.".
- [ ] **Pelo celular com o QR:** **Sair da conta** de novo → **Entrar** → **Digitar pelo celular**: a tela mostra um QR, o
      endereço `http://...:8490/` e um código de 6 números. Câmera do celular (na **mesma rede Wi-Fi**) no QR: a página em
      português, com Usuário, Senha e Código. Digite um código errado uma vez: o console diz "Código errado (1 de 3)". Depois o
      certo e **Entrar**: o celular diz "Recebido", a tela do console fecha sozinha e aparece "Conectado como <você>.".
- [ ] **RH Launcher → Ajustes → Conquistas do RH-Emu** → **A**: o RH-Emu abre direto na página **Conquistas** ("Conectado
      como <você>.", sem a lista de jogos). **B** volta ao RH Launcher. (Sem conta, abriria na página de entrar e, ao entrar,
      voltaria sozinho.)
- [ ] **RH Setup:** abra pela lista, **X** até a tela **5 Conquistas**: o item diz "**Ver a conta no RH-Emu**" com "**Conta
      ligada**". **A** abre a página do RH-Emu; **B** volta ao RH Setup, no passo 5, com "Conta ligada".
- [ ] **Mande o `log.txt`:** pelo **RH Transfer → 4. Pegar do console**, baixe o `rhemu-log.txt` (as linhas "o site recusou o
      login (Invalid user/password)", "celular: código errado" e "celular: recebido", **sem** o seu usuário nem a senha: no
      lugar do usuário está `<usuário>`) e o `rhsetup-log.txt` ("voltou do RH-Emu (conquistas): conta ligada").

**7.0l. (novo na v0.4.3) O jogo escolhido bem marcado e a cena do jogo de fundo** (uns 15 minutos; detalhes em
`rhemu/docs/teste-final.md`, seção "Novo na v0.4.3: o jogo escolhido marcado e a cena de fundo"). Com internet, `capas=1` e
`fundo_jogo=cena` (os de fábrica no `rhemu.ini`), pelo menos 10 jogos de 3 consoles.
- [ ] **No portátil:** abra o RH-Emu. O jogo escolhido fica numa **faixa clara de ponta a ponta**, com borda, o nome em letra
      forte e maior e a capa maior; os outros ficam menores e mais apagados. Dá para ver de relance qual jogo o **A** abre.
- [ ] **Rolar devagar** (cima e baixo): a troca de um jogo para outro é uma passagem curta, sem tranco. Em poucos segundos o
      **fundo da tela inteira vira uma cena do jogo escolhido** (ou a tela de título, se não houver cena), escura e desfocada,
      com o texto legível por cima; ao trocar de jogo, o fundo esmaece para a cena do outro. Um jogo sem cena nem título fica
      com o fundo do console (as ondas).
- [ ] **Rolar rápido** (segure para baixo uns 3 segundos e depois **L** e **R**): a lista não trava nem fica pesada; o fundo
      não pisca, e quando você para, a cena do jogo parado aparece.
- [ ] **Na TV (dock):** o mesmo, olhando de longe: a faixa e o jogo escolhido ficam óbvios, e a cena aparece no fundo.
- [ ] **Y** num jogo → **Escolher fundo**: aparecem nomes parecidos; escolha outro e veja o fundo trocar. **Apagar fundo**: volta o
      fundo do console.
- [ ] **Sua imagem:** ponha um PNG ou JPG em `switch/rhemu/capas/<console>/cenas/<nome do arquivo do jogo>.png`; abra o RH-Emu:
      o fundo daquele jogo é a sua imagem (escurecida e desfocada). **Apagar fundo** não apaga o arquivo.
- [ ] **Sem internet** (modo avião): a lista abre igual; os jogos que já tinham cena continuam com ela; os outros ficam com o fundo
      do console.
- [ ] **`fundo_animado=0`** no `rhemu.ini`: a lista troca de jogo sem passagem e o fundo troca sem esmaecer. **`fundo_jogo=console`**:
      volta o fundo de antes (as ondas). Volte os dois ao de fábrica.

**7a. O aviso do Álbum** (`rhemu/docs/teste-final.md`, seção 3)
- [ ] **Álbum** → **RH-Emu** (se o RH Launcher mostrar a caixa "Pesado", escolha **Abrir mesmo assim**): aparece
      **"Aberto pelo Álbum (modo applet)"**. **+** sai.

**7b. O teste principal, numa abertura só** (seção 4: uns 35 minutos sem fechar o RH-Emu)
- [ ] No portátil, abra pelo app fixo. A biblioteca mostra cada jogo com a sigla (**NES**, **SNES**, **GB**, **GBC**,
      **GBA**, **SMS**, **GG**, **MD**, **PS1**, **PS2**, **PSP** e **(novo na v0.3)** **N64**, **DS**, **DC**, **SAT**),
      sem "(em breve)".
- [ ] **NES:** barra → **Medir** → **Teste de 10 minutos** ("Teste: falta 9:59"). No meio, salvar e carregar estado
      (slot 1). No fim: **"Teste de 10 minutos terminou"** com **"Nenhuma diferença entre o tradutor e o
      interpretador."**. Barra → **Voltar à biblioteca**.
- [ ] **Cache:** abra o mesmo jogo de NES de novo, 1 minuto, **Voltar à biblioteca**.
- [ ] **Biblioteca no portátil:** **(novo na v0.3)** o rodapé da lista é **branco** e diz **"X: Pré-converter"**; abra
      também pela barra lateral (**−**), item **"Pré-converter jogos"** (a ajuda diz que tira as travadas da primeira vez
      e não aumenta o FPS). A no NES (`[x]`), **X** (Pré-converter): agora roda **também na bateria** (barra azul, depois
      verde com "pré pronto"; antes ficava amarela, "Em pausa"). **B** volta.
- [ ] **SNES:** **Teste de 10 minutos**; 5 minutos no portátil e, sem pausar, os outros 5 na base com a TV.
      No fim, **Voltar à biblioteca**. Continue na base.
- [ ] **Biblioteca na base:** **X**; o NES já está "pré pronto". **R** (Otimizar
      jogos): "otim pronto" ou "nada a otimizar". **L** duas vezes: **Continuar** e **Pausar**. Saia do RH-Emu.

**7b2. (novo na v0.3) Velocidade e som: SNES, GB e GBA a 60 FPS** (`rhemu/docs/teste-final.md`, seção 6, "Velocidade
e som (Prompt 9B)"; uns 10 minutos, no portátil, aberto pelo app fixo ou segurando R ao abrir um jogo, nunca pelo Álbum)
- [ ] Barra lateral → **Mostrar FPS: Sim**. O contador mostra **FPS**, **núcleo N ms** e **CPU 1785 MHz** (com o Horizon
      OC, que vem no pack; sem ele, nos 2D, o modo rápido do sistema dá os mesmos 1785 MHz).
- [ ] **SNES** (um jogo seu de ação, 3 minutos), **Game Boy** (ou GBC) e **Game Boy Advance** (o Rayman, se tiver),
      3 minutos cada: **60 FPS** quase o tempo todo (59,x vale) e **som sem chiado nem pulos**.
- [ ] Pause pela barra: o contador do clock volta ao normal na pausa (o Horizon OC devolve o clock); ao voltar, 1785.
- [ ] Mande o `log.txt`: em cada jogo, "CPU: pedido 1785 MHz, real 1785 MHz" e "Neste jogo: N quadro(s) lento(s) ...,
      M falta(s) de som; aberto como aplicativo". No GBA, o `Status` traz "Invalidações do tradutor: ... por segundo".

**7b3. (novo na v0.3) Controles e filtros** (`rhemu/docs/teste-final.md`, seção 6, "Controles e filtros (Prompt U1)";
uns 15 minutos, com um jogo de SNES e **Mostrar FPS: Sim**)
- [ ] **Trocar o A e o B num jogo de SNES:** barra lateral → **Controles** → **Vale para: Este jogo** → **A** e aperte o
      **B** (confirme a troca), depois **B** e aperte o **A**. No jogo os dois ficam trocados; fechando e abrindo, continua.
- [ ] **Abrir o menu pelos 3 segundos de − e +:** ponha **Atalho: Abrir o menu** em **ZL e ZR**; − e + rápidos não abrem
      mais, mas **segurar − e + por 3 segundos** abre. **Voltar ao padrão** (Este jogo e Este console) desfaz tudo.
- [ ] **Cada filtro com o contador de FPS ligado** (portátil e TV): **Sem filtro**, **Nítido**, **Suave**, **FSR 1**,
      **Linhas de TV**, **TV de tubo**, **TV de tubo leve** e, num jogo de Game Boy, **Tela de portátil**: **60 FPS** em
      todos; o jogo atrás da barra já mostra a troca. Anote o que tirar FPS.

**7c. Os consoles da v0.2** (seção 6: "Consoles 2D e PS1 (S4)", "Consoles 3D (S5)", "PS2 (S6)" e "PS2 e PSP na v0.3"),
uma abertura por console, uns 5 minutos cada, no portátil. Em cada um: abre com imagem e som certos, anote o FPS, salve
dentro do jogo, feche, abra de novo e o save continua; **salvar e carregar estado** pela barra funciona.
- [ ] **Game Boy** e **Game Boy Color** (≥ 59 FPS; GBC com cores, GB em tons de cinza; saves em `saves/gb`, `saves/gbc`).
- [ ] **Game Boy Advance** (≥ 59 FPS; `Status` diz `BIOS: do dono (gba_bios.bin)` ou `BIOS: livre (Cult-of-GBA)`).
- [ ] **Master System** e **Game Gear** (≥ 59 FPS, europeu 50; no SMS B = 1, A = 2; o GG com a tela pequena cheia).
- [ ] **Mega Drive** (botões Y = A, B = B, A = C, L = X, X = Y, R = Z; som FM, vozes e PSG juntos; `saves/md`).
- [ ] **PlayStation**: abre sem BIOS (a livre, OpenBIOS) ou com a sua em `bios/`, e chega ao
      jogo (≥ 59 FPS americano/japonês, ≥ 49 europeu); cartão de memória do slot 1 (`saves/ps1`); B = X, A = círculo,
      Y = quadrado, X = triângulo. **(novo na v0.3)** O `.chd`, o `.cso` e o `.pbp` abrem como o `.cue`.
- [ ] **PSP**: jogo em 3D chega ao jogo; `Status` diz **`Vídeo 3D: placa de vídeo (deko3d)`**; save em
      `switch/rhemu/dados/psp/ms/PSP/SAVEDATA`. **(novo na v0.4)** O programa criptografado (`~PSP`)
      abre sozinho. **(novo na v0.3)** O **vídeo de
      abertura** (PMF) aparece com as cores certas e junto com o som; **música e vozes** (ATRAC3, ATRAC3+, MP3) tocam sem
      picotar; anote o FPS durante o vídeo; estado salvo no meio do vídeo continua do mesmo ponto.
- [ ] **PlayStation 2** (seção "PS2 (S6)"): nenhum jogo comercial de PS2 rodou ainda; **se não abrir, anote a
      mensagem: também é resultado**. Abra o God of War II (USA) no portátil, chegue ao começo da primeira fase, jogue
      1 minuto e, na barra, **Medir → Medir 3 minutos (FPS e som)**; duas medidas. Anote o FPS médio, o 1% pior, as
      travadas e as falhas de som da linha `RESUMO portátil`. O `Status` diz **`GS: placa de vídeo (deko3d), VU1 e GS
      na thread deles`**. Save em `saves/ps2/cartao`. **(novo na v0.3)** Os **vídeos dos jogos** aparecem e o **estado
      salvo** pela barra funciona. Sem vibração e sem multitap. Antes de abrir o RH-Emu de novo, no **RH
      Transfer → Pegar do console** baixe o **`rhemu-log.txt`** e guarde como **`log-ps2.txt`**.

**7d. Os consoles novos (novo na v0.3)** (seções "Nintendo 64", "Nintendo DS", "Dreamcast" e "Saturn (Prompt 5)").
Nenhum jogo comercial desses quatro rodou ainda: **se não abrir, anote a mensagem**. Um jogo de cada (dois, se tiver
tempo), uns 15 minutos por console, no portátil e uns minutos na TV. Em cada um: chega ao jogo com imagem e som certos,
anote o FPS do `RESUMO`, salve dentro do jogo, feche, abra de novo e o save continua; **salvar e carregar estado** pela
barra funciona, e `Voltar no tempo` também. Se a imagem sair errada, ponha `video3d=processador` no
`rhemu.ini`, abra o mesmo jogo, anote o que mudou e volte para `video3d=auto`.
- [ ] **Nintendo 64** (sem BIOS): `Status` com **`Vídeo: placa de vídeo (deko3d)`**. Analógico esquerdo = o do N64;
      A = A, B = B, ZL ou ZR = Z, + = Start; botões C no analógico direito (X = C↑, Y = C←). Save em `saves/n64` (e o
      Controller Pak). Sem Rumble Pak e sem Transfer Pak.
- [ ] **Nintendo DS** (sem BIOS nem firmware): abre direto, com as **duas telas**; `Status` com **`3D: placa de vídeo
      (deko3d)`**. No portátil, o dedo na tela de baixo faz a caneta (teste nos cantos); na TV, o analógico direito move
      o cursor e ZR encosta. Na barra, **Lado a lado** e **Uma sobre a outra**. + = Start, − = Select. Save em
      `saves/nds`. Sem Wi-Fi e sem microfone.
- [ ] **Dreamcast, primeiro sem BIOS:** abre direto do disco; o `Status` diz **`BIOS: livre (RH-Emu); vídeo: placa de
      vídeo (deko3d)`**. Olhe a névoa, as sombras e as transparências. B = A, A = B, Y = X, X = Y, + = Start, ZL e ZR
      são os gatilhos. A música do disco toca. Save na VMU (`saves/dc`). Sem segundo
      controle.
- [ ] **Dreamcast com a BIOS do seu console (opcional):** feche o RH-Emu, mande o `dc_boot.bin` (e o `dc_flash.bin`, se
      tiver) pelo RH Transfer, destino **BIOS do RH-Emu**, e abra o mesmo jogo: o `Status` passa a dizer **`BIOS: livre
      (RH-Emu), fonte do dono`** (o código continua o nosso; da sua só entram a fonte e os ajustes). Anote se algo mudou
      (letras de jogo japonês, idioma, hora).
- [ ] **Saturn, primeiro sem BIOS:** abre direto do disco; o `Status` diz **`BIOS: livre (RH-Emu); vídeo: placa de vídeo
      (deko3d) e placa de vídeo (deko3d)`** (VDP2 e VDP1). Olhe o chão que gira, as sombras e as transparências. B, A e R
      = A, B e C; Y, X e L = X, Y e Z; ZL e ZR = L e R; + = Start. A música do disco toca. Save em `saves/saturn`. Sem
      segundo controle.
- [ ] **Saturn com a BIOS do seu console (opcional):** mande a sua (`mpr-17933.bin` americana ou europeia,
      `sega_101.bin` japonesa) pelo RH Transfer, destino **BIOS do RH-Emu**, e abra o mesmo jogo: o `Status` diz
      **`BIOS: a do dono`**. Anote se mudou (jogo que não abria passa a abrir, por exemplo).
- [ ] **"(em breve)"**: se tiver um jogo de Nintendo 3DS, ponha em `jogos/` (solto): aparece com **3DS** e "(em breve)",
      em cor apagada; ao escolher, uma mensagem diz o que falta e o app **não fecha**.

**7e. Barra lateral, velocidade, vídeo e voltar no tempo (novo na v0.3)** (seção "S7 parte 1", uns 15 minutos, com um
jogo de SNES e um de PlayStation)
- [ ] A barra abre à **esquerda**, com o jogo parado atrás; abrir e fechar dez vezes com música: o som volta **sem
      estalo**.
- [ ] **Velocidade** 2× (jogo e música em dobro, sem picotar), **Máximo** (sem som), 1× volta ao normal. **Os ajustes
      valem para → Este jogo**: outro jogo continua em 1×.
- [ ] `log.txt` diz **`Vídeo: deko3d, tela ...`**. Se a tela ficar preta, feche e abra **segurando L e R** (vídeo
      antigo) e mande o log.
- [ ] **Filtro da tela**: **Nítido**, **Suave** e **FSR 1** trocam sem travar; anote o FPS com o FSR na TV, no
      PlayStation (os filtros de TV e o de portátil estão no 7b3).
- [ ] **Voltar no tempo** 5 s, 10 s e 30 s: volta sem travar e sem estalo, em todos os consoles.
- [ ] **Voltar à biblioteca** e **continuar de onde parei** (**R**) volta ao mesmo ponto.

**7f. Overclock do RH-Emu pelo Horizon OC (novo na v0.3, opcional)** (seção "PS2 (S6)", fim)
- [ ] O padrão é **desligado**: o `switch/rhemu/rhemu.ini` tem `overclock=0` e os jogos rodam nos clocks do perfil do
      RH Setup. Todas as medidas acima são com ele assim.
- [ ] Se quiser testar: com o RH-Emu fechado, no leitor, troque para `overclock=1`, abra o mesmo jogo de PS2 e faça a
      mesma **Medir 3 minutos**. Anote: o FPS médio e o 1% pior **com e sem** overclock (na tabela da 7j), a linha do
      log `overclock pedido ao Horizon OC: cpu ... gpu ... mem ...` e `clocks devolvidos ao Horizon OC` (na pausa e ao
      sair), a temperatura no **Status Monitor** depois de 10 minutos e se a bateria caiu muito mais rápido. Se o log
      disser `Uncapped Clocks`, essa opção está ligada no Horizon OC e o RH-Emu não mexe no vídeo: anote. Volte para
      `overclock=0` no fim.

**7g. Nuvem do RH-Emu: saves no seu Google Drive (novo na v0.3)** (seção "S7 parte 2", Google Drive; uns 20 minutos)

Você já tem o `nuvem.ini` pronto: é o cliente do projeto **RhOS** no Google Cloud, e o arquivo está na **raiz da pasta
RhOS** do seu Google Drive. Não precisa criar nada no Google Cloud.
- [ ] Sem o `nuvem.ini`, no RH-Emu, **−** na biblioteca mostra **"Nuvem desligada: falta configurar"**, e tudo o mais
      funciona.
- [ ] No celular, abra o app do Google Drive, pasta **RhOS**, e baixe o `nuvem.ini` (Fazer download). Mande para o
      console de **um** dos dois jeitos:
  - **(mudou na v0.4.3)** O RH Transfer e o RH Setup não recebem mais o `nuvem.ini` (desde a v0.4.2 ele é opcional: o
    RH-Emu já traz o cliente do Google). Se quiser testar um cliente seu, copie o `nuvem.ini` direto no cartão, em
    `switch/rhemu/nuvem.ini`, com o microSD no PC.
- [ ] **Entrar com o Google:** no RH-Emu, na biblioteca: **−** → **Nuvem** → **Entrar com o Google**. Aparece o QR e um
      código; o celular lê o QR, digite o código e permita. O console mostra a conta ligada sozinho. Se o Google avisar
      que não verificou o app, é o seu próprio: **Avançado** e continue. Anote os nomes de botão que estavam diferentes.
- [ ] Jogue, salve **dentro do jogo**, **Voltar à biblioteca**: "Nuvem: trabalhando" e depois **"Nuvem em dia"**. No
      Drive, pelo celular, existe a pasta **RH-Emu** com `saves`, `estados` e `ajustes`.
- [ ] Feche o RH-Emu, apague (no leitor) `saves/<console>/<jogo>.srm` e `estados/<console>/<jogo>.auto.state`, abra de
      novo: a biblioteca ainda oferece **continuar de onde parei**, e o save volta.
- [ ] **−** → **Nuvem** → **Desfazer a última troca** (com esse jogo escolhido) termina sem erro.
- [ ] Modo avião: o jogo abre em poucos segundos e joga normal. Com o Wi-Fi de volta, o save sobe sozinho.
- [ ] Depois de tudo configurado, **RH Updater → Atualizar tudo** (parte 5) não mexe no `nuvem.ini`: o RH-Emu continua
      entrando no Drive sem pedir de novo.
- [ ] Oito dias depois, a nuvem continua ligada. Se pedir para entrar de novo, anote (é o caso da reserva, no fim).
- [ ] Se o Google recusar o cliente (erro de cliente inválido, apagado ou desativado), siga a **Reserva: criar um
      cliente novo do Google**, no fim deste roteiro.

O `nuvem.ini` é só seu: não mande para ninguém nem para o repositório. O login fica em `switch/rhemu/nuvem/conta.txt`,
sem a sua senha; para desligar, **Nuvem** → **Desligar esta conta** (na v0.4.2, **Sair da conta**). Da v0.4.2 em diante o
`nuvem.ini` é opcional: o RH-Emu já traz o cliente e o login é só pelo QR (parte 7.0g).

**7h. RetroAchievements e conquistas sem internet (novo na v0.3)** (seções "S7 parte 2", RetroAchievements, e
"Conquistas sem internet" do `rhemu/docs/teste-final.md`; uns 30 minutos, com a sua conta do `retroachievements.org` e
um jogo que tenha conquistas fáceis lá)

*Conta e modo normal (com Wi-Fi):*
- [ ] **Relatório antes:** feche o RH-Emu, **RH Launcher → Ajustes → Relatório do teste** → A. (É o relatório "antes";
      ele baixa na parte 10 junto com os outros.)
- [ ] No RH-Emu: **−** → **Conquistas** → **Entrar** → **Usuário** e **Senha** (o nome de usuário, não o e-mail) → **Entrar**.
      Aparece "Conectado como <você>." (**(novo na v0.4.4)**; a parte 7.0n testa o login com calma).
- [ ] Abra o jogo: um aviso diz o nome dele e quantas conquistas tem. Ganhe uma fácil: o aviso aparece, e ela está no
      seu perfil no site em modo **casual** (softcore).
- [ ] Barra → **Conquistas** → **Ver as conquistas**: a lista, com as ganhas em verde.
- [ ] **Modo hardcore** e os **placares** aparecem **desligados**, com o motivo embaixo (o site só aceita hardcore de
      emulador aprovado). Um aviso "Unknown Emulator" na lista também é esperado.
- [ ] O FPS com as conquistas ligadas é o mesmo de antes (anote um de PlayStation).

*Sem internet:*
- [ ] **Uma vez com internet:** escolha um jogo com conquistas que você ainda não tem, abra com o Wi-Fi ligado até o
      aviso com o nome dele e **Voltar à biblioteca** (é assim que o RH-Emu guarda no microSD a lista de conquistas do
      jogo).
- [ ] Ponha o Switch em **modo avião** e abra o mesmo jogo. Em **−** → **Conquistas** aparece "**· sem internet**". Ganhe
      uma conquista: o aviso aparece e, logo depois, "**Sem internet: 1 conquista guardada no microSD, vão quando ela
      voltar**". **Anote a hora do relógio do console.** **Enviar agora** mostra "**1 esperando**".
- [ ] Feche o RH-Emu (**Sair do RH-Emu**): a tela diz "**1 conquista ficou guardada no microSD para enviar depois.**"
- [ ] **Relatório no meio** (ainda em modo avião): **RH Launcher → Ajustes → Relatório do teste** → A.
- [ ] Desligue o modo avião, abra o RH-Emu e espere na biblioteca: "**1 conquista guardada foi enviada ao site**" (até
      uns 30 s). No perfil do site, a conquista está lá, em modo casual, com a **hora em que foi ganha** (a que você
      anotou), e não a hora em que subiu.
- [ ] Ganhe outra sem internet, **não feche** o jogo e desligue o modo avião: em até 2 minutos ela sobe sozinha.
- [ ] Feche o RH-Emu e gere o **Relatório depois**: **RH Launcher → Ajustes → Relatório do teste** → A.
- [ ] Abra o **RH Transfer → Pegar do console** e baixe os relatórios (`relatorio-<data>.txt`, um por hora). Na seção
      **"Nuvem e conquistas do RH-Emu"**:
      antes: `Conquistas guardadas no microSD esperando o RetroAchievements: 0` e `Login no RetroAchievements feito
      (conquistas/conta.txt existe): não`;
      no meio: **`... esperando o RetroAchievements: 1`** e **`... (conquistas/conta.txt existe): sim`**;
      depois: **`... esperando o RetroAchievements: 0`** e `sim`.
      Nenhum relatório tem o seu usuário, a sua senha ou o token.
- [ ] Com **Enviar ao site → Não**, uma conquista ganha sem internet **não** fica guardada (nada em "esperando"), e os
      avisos dizem **"(sem envio)"**.
- [ ] Um jogo traduzido ou modificado: "não reconheceu este arquivo" → **Escolher o jogo à mão** → a lista do site. Fica
      sem envio.
- [ ] `log.txt` **não** tem a sua senha, o token nem os textos do `nuvem.ini`. A pasta `switch/rhemu/conquistas/` é
      sua (a fila tem o seu usuário): não mande para ninguém. O RH Transfer não mostra essa pasta, e o RH Updater não
      mexe nela.

**7i. Pegar os arquivos** (seção 5)
- [ ] Feche o RH-Emu, abra o **RH Transfer** e, em **4. Pegar do console** → **Ver arquivos**, baixe `rhemu-log.txt`,
      `rhemu-log-anterior.txt` e `rhemu-comparacao-<jogo>.txt` (só se existir). A lista é fixa: `bios/`, `cache/`,
      `jogos/`, `saves/`, `estados/`, o `nuvem.ini`, `nuvem/` e `conquistas/` nunca aparecem nela.
- [ ] Confira as linhas do log com a seção 6 do `rhemu/docs/teste-final.md`.

**7j. O que anotar: FPS de cada console** (o RH-Emu escreve tudo em `switch/rhemu/log.txt`)

| Console | Jogo | FPS (portátil) | FPS (TV) | Observação |
|---|---|---|---|---|
| NES | | | | |
| Super Nintendo | | | | |
| Game Boy / Game Boy Color | | | | |
| Game Boy Advance | | | | |
| Master System / Game Gear | | | | |
| Mega Drive | | | | |
| PlayStation | | | | com FSR na TV: ____ |
| PlayStation 2 | | médio ____ · 1% pior ____ | | travadas ____ · falhas de som ____ |
| PlayStation 2 com overclock (7f, opcional) | | médio ____ · 1% pior ____ | | temperatura ____ |
| PSP | | | | durante o vídeo: ____ |
| Nintendo 64 **(novo na v0.3)** | | | | |
| Nintendo DS **(novo na v0.3)** | | | | |
| Dreamcast **(novo na v0.3)** | | | | sem BIOS / com BIOS: ____ |
| Saturn **(novo na v0.3)** | | | | sem BIOS / com BIOS: ____ |

## 8. GeForce NOW, Xbox Cloud Gaming e Moonlight (detalhes em `testes.md`, parte 14)

Abra sempre pelo **app fixo** (RH Launcher pelo app fixo → o app), nunca pelo Álbum.
- [ ] **GeForce NOW** (`switch/opennow/opennow.nro`): entrar na conta da NVIDIA, rodar um jogo gratuito alguns minutos
      com imagem, som e controle.
- [ ] **Xbox Cloud Gaming** (`switch/green-nx/green-nx.nro`): entrar na conta da Microsoft pelo código em
      `microsoft.com/link`, rodar um jogo (gratuito com anúncios, se não houver Game Pass) alguns minutos.
- [ ] **Moonlight (streaming do PC)** (`switch/moonlight/moonlight.nro`): com o Sunshine no PC, achar o PC, parear com o
      PIN e rodar um jogo ou a área de trabalho.
- [ ] No **RH Updater**, as três linhas com a versão instalada.

## 9. Memória cheia sem forwarders (novo na v0.3)

- [ ] Na emuNAND, segure **R** ao abrir qualquer jogo da tela inicial: abre o **RH Launcher** com a memória cheia; abra
      o RH-Emu por ele, 1 minuto de NES e saia: o `log.txt` não diz "APPLET".

## 10. O que mandar de volta

- [ ] Esta lista marcada, com o que deu diferente e as fotos.
- [ ] **(novo na v0.4.4) Primeiro, os do roteiro do topo** (passo 9): os `rhemu-log.txt` com nome (`conquistas`, `ps2-placa`,
      `psp-placa` e `psp-processador`), o `rhemu-comparacao-ps2-preso.txt` se existir (o `sdmc:/switch/rhemu/ps2-preso.txt`), o
      `rhsetup-log.txt` se abriu o RH Setup e, se fechou, o `.log` mais novo de `atmosphere/crash_reports`. As linhas abaixo são
      os mesmos, por parte.
- [ ] **(novo na v0.4.5)** Os da parte 7.0o: o que apareceu no Budokai 3 aos 60 segundos, o `rhemu-log.txt`, o `comparacao-<jogo>.txt` e, se
      existir, o `comparacao-ps2-preso.txt`.
- [ ] **(novo na v0.4.4)** Os da parte 7.0m: o que apareceu no Budokai 3 aos 30 segundos, o `rhemu-log.txt` e, se existir, o
      `rhemu-comparacao-ps2-preso.txt`.
- [ ] **(novo na v0.4.4)** Os da parte 7.0n: o que deu diferente em cada tela do login e o `rhemu-log.txt` e o `rhsetup-log.txt`.
- [ ] A tabela da parte 7j (jogo e FPS de cada console).
- [ ] **(novo na v0.4)** Os da parte 7.0: o `rhemu-teste-velocidade.txt` (portátil e TV), o `rhemu-medidas.txt`, o
      `rhemu-log.txt` e os dois logs do Budokai 3.
- [ ] **(novo na v0.4.1)** Os da parte 7.0b: o `rhemu-teste-som.txt`, o `rhemu-teste-som.wav` e o que você ouviu em cada jogo.
- [ ] **(novo na v0.4.2)** Os da parte 7.0c: FPS, "núcleo N ms" e "placa Y ms" dos quatro consoles, com `video_thread` 1 e 0, e os logs.
- [ ] **(novo na v0.4.2)** Os da parte 7.0d: FPS e "núcleo N ms" do N64 (com `video_thread` 1 e 0), do Game Boy Color e do SNES com chip.
- [ ] **(novo na v0.4.2)** Os da parte 7.0e: FPS, "núcleo N ms" e "placa Y ms" do Budokai 3, pela placa e pelo processador, e os dois logs.
- [ ] **(novo na v0.4.2)** Os da parte 7.0f: o que ficou cortado ou por cima (com foto, se houver), quantas capas vieram e quantas não, e o `rhemu-log.txt`.
- [ ] **(novo na v0.4.2)** Os da parte 7.0g: se entrou pelo QR, o que apareceu em Arquivos na nuvem e o `rhemu-log.txt`.
- [ ] **(novo na v0.4.2)** Os da parte 7.0j: o nome do jogo, FPS e "núcleo N ms" nos três modos, e o que saiu errado no Rápido.
- [ ] **(novo na v0.4.3)** Os da parte 7.0k: por onde entrou (RH Launcher e RH Setup), se voltou sozinho para o app certo, o
      `rhsetup-log.txt` e o `rhemu-log.txt`.
- [ ] **(novo na v0.4.3)** Os da parte 7.0l: se o jogo escolhido ficou óbvio no portátil e na TV, se rolar rápido pesou, quantos
      jogos ficaram com cena, com tela de título e com o fundo do console, uma foto da lista na TV e o `rhemu-log.txt` (linha
      "Fundo da lista: ...").
- [ ] **(novo na v0.4.2)** Os da parte 7.0i: o que vibrou e o que não, qual trapaça e qual patch (nome do arquivo) e o `rhemu-log.txt`.
- [ ] **(novo na v0.4.3)** Os da parte 2 (velocidade do RH Transfer): os MB/s da tela no meio do envio e os do "Concluído",
      o tamanho do jogo, se era Wi-Fi de 5 GHz ou 2,4 GHz, e o `rh-transfer-log.txt`.
- [ ] **(novo na v0.4.2)** Os da parte 7.0h: os quatro logs (PS2 e PSP, pela placa e pelo processador) e, se fechou, o `.log` mais novo de `atmosphere/crash_reports`.
- [ ] **Último passo:** gere o **Relatório do teste** do fim (**RH Launcher** → **Ajustes** → **Relatório do teste** →
      **A**) e baixe pelo **RH Transfer** (**4. Pegar do console** → **Ver arquivos**): todos os `relatorio-<data>.txt`
      (o do fim e os três da parte 7h) e, na mesma lista, os logs que aparecerem (`rhemu-log.txt`,
      `rhemu-log-anterior.txt`, `rhemu-comparacao-*.txt`, `rhboot-emunand.txt`, `rh-launcher-log.txt`,
      `rhsetup-log.txt`, `rh-transfer-log.txt` e os relatórios de erro do Atmosphère), mais o `log-ps2.txt`. Mande tudo.
- [ ] Nada de `backup/`, `emuMMC/`, `switch/rh-launcher/firmware/`, BIOS, jogos, chaves, o `nuvem.ini` ou a pasta
      `conquistas/` foi para a nuvem do projeto ou para o repositório.

## Reserva: criar um cliente novo do Google (só se o `nuvem.ini` da pasta RhOS não funcionar)

Use só se, na parte 7g, o Google recusou o cliente (inválido, apagado ou desativado). Primeiro tente consertar o
antigo: no navegador do celular, em **Versão para computador**, abra `console.cloud.google.com`, escolha o projeto
**RhOS**, **APIs e serviços → Credenciais**: o cliente do tipo **TVs e dispositivos de entrada limitada** tem de estar
lá, a **Google Drive API** ativada e a tela de permissão **Em produção**. Se não der, crie um novo (de graça, sem
cartão). Os marcados com ¹ não puderam ser conferidos em português.

1. **Projeto.** Abra `console.cloud.google.com/projectcreate`. Em **Nome do projeto** (Project name) escreva `RH-Emu` e
   toque em **Criar** (Create). Confira se o nome `RH-Emu` aparece no alto da tela.
2. **Ligar o Drive.** Abra `console.cloud.google.com/apis/library/drive.googleapis.com` e toque em **Ativar**¹ (Enable).
3. **Apresentar o app.** Abra `console.cloud.google.com/auth/overview` (Google Auth Platform), **Vamos começar**¹ (Get
   started): **Nome do app** `RH-Emu` e o seu e-mail; **Público-alvo** **Externo** (External); o seu e-mail de contato;
   concorde e **Criar**.
4. **Publicar.** Em **Público-alvo** (Audience), **Publicar aplicativo**¹ (Publish app): o status passa de **Testando**¹
   para **Em produção**¹. **Não pule:** em teste, o Google desliga o login a cada 7 dias. Não envie para verificação.
5. **Criar o cliente.** **Clientes** (Clients) → **Criar cliente**: tipo **TVs e dispositivos de entrada limitada** (TVs
   and Limited Input devices), nome `RH-Emu`, **Criar**.
6. **Copiar os dois textos, na hora.** O **ID do cliente** (termina em `.apps.googleusercontent.com`) e a **Chave
   secreta do cliente**¹, que aparece uma vez só. Copie para uma nota do celular.
7. **Mandar para o console:** num arquivo `nuvem.ini` com as duas linhas abaixo, copiado direto no cartão em
   `switch/rhemu/nuvem.ini` (com o microSD no PC; desde a v0.4.3 o RH Setup e o RH Transfer não recebem mais o arquivo):

   ```
   identificador=COLE AQUI O ID DO CLIENTE
   segredo=COLE AQUI A CHAVE SECRETA
   ```

8. Guarde o `nuvem.ini` novo na pasta **RhOS** do seu Drive, no lugar do antigo, e volte à parte 7g, "Entrar com o
   Google".
