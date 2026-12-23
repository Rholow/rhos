# RH Pack v0.1 — Testes no console (RH Boot, RH Launcher e RH Updater)

> **O roteiro a seguir é o único: `teste-final.md`** (nesta pasta), que junta o pack, os apps, o RH-Emu e o streaming
> numa ordem só. Este arquivo fica como o detalhe de cada parte do pack, com o número da decisão.

Checklist na ordem em que os testes devem ser feitos. Cada item depende do anterior.
Marque `[x]` o que passou e anote embaixo o que deu diferente (foto da tela ajuda: o botão
Capture do Joy-Con grava um print em `bootloader/screenshots/`).

Nada aqui foi testado num console ainda: tudo foi conferido só na nuvem e no GitHub Actions
(simulador da tela e, no Atualizar firmware, chaves de teste falsas). Nada roda no seu PC: onde está
"no leitor", é só abrir ou copiar um arquivo do microSD (celular com leitor ou qualquer computador). As decisões de cada item estão em
`decisoes-v0.1.md` (número entre parênteses).

## 0. Antes de começar
- [ ] Backup do microSD inteiro numa pasta fora dele (se já houver `emuMMC/`, guardar com cuidado).
- [ ] microSD em FAT32 com espaço para a emuNAND (OLED ~58 GB, Lite ~30 GB) + 1 GB de folga.
- [ ] `RH-Pack-v0.1-microSD.zip` (da release v0.1 no GitHub) extraído e copiado para a raiz do microSD.
- [ ] Conferir no microSD: existem `payload.bin`, `bootloader/update.bin`,
      `bootloader/payloads/hekate_oficial.bin`, `rhpack/licencas/CREDITOS.txt` e
      `rhpack/fonte/RH-Boot-src-v0.1.zip`.
- [ ] Bateria acima de 20% (ou carregador ligado).

## 1. Menu abre
- [ ] Ligar o console: aparece a tela do RH Boot (logo "RH", hora, bateria) com
      "NAND original" e "Criar emuNAND" (ainda não há emuNAND). (E2.2-2)
- [ ] Letras com acento certas (é, ã, ç, ó…), sem quadradinhos nem símbolos trocados. (E2.2-1)
- [ ] Rodapé mostra "RH Pack v0.1".
- [ ] Toque: tocar num cartão escolhe; tocar em "Avançado" abre a janela, "Voltar" fecha.
- [ ] Joy-Con (OLED com Joy-Con ou Lite): direcional/analógico esquerda/direita escolhe, A
      inicia (não iniciar ainda), X marca a caixa, + abre "Avançado", B volta.
- [ ] Sem Joy-Con (OLED solto): VOL+/VOL- escolhem, VOL+ e VOL- juntos abrem o "Avançado"
      (e lá dentro voltam), POWER confirma. (E2.7-4)
- [ ] O autoboot vem desligado no pack: a tela abre sem contagem.

## 2. NAND original
- [ ] Caixa "Usar padrão" **desmarcada**. Escolher "NAND original": aparece
      "Iniciando NAND original..." e o sistema original liga (sem Atmosphère, sem overclock).
      (E2.4-2)
- [ ] Em Configurações > Sistema: versão normal, sem "AMS". Desligar.
- [ ] Ligar de novo: o menu do RH Boot abre (sem contagem, porque a caixa estava desmarcada).

## 3. Criar emuNAND (backup, aviso de espaço, progresso)
- [ ] "Criar emuNAND" abre a janela com o tamanho da emuNAND, o espaço livre e a caixa do
      backup marcada. (E2.3-1)
- [ ] **Aviso de espaço** (se der, com um microSD cheio ou um arquivo grande de enchimento):
      aparece "Faltam X GB" em vermelho e, ao iniciar, a criação para sem copiar. (E2.3-3)
      Depois liberar o espaço.
- [ ] "Iniciar": primeiro o **backup** — `backup/<número>/BOOT0`, `BOOT1` e
      `partitions/PRODINFO`, com barra e conferência. (E2.3-2)
- [ ] **Progresso** da cópia da NAND: barra, porcentagem e o aviso "Não desligue o console nem
      tire o microSD até terminar". Anotar quanto tempo levou: ______ min.
- [ ] (Opcional, num segundo teste) segurar VOL+ e VOL- juntos cancela; a pasta `emuMMC/SDxx`
      incompleta é apagada e nada é ativado. (E2.3-4)
- [ ] No fim aparece "emuNAND criada" e o cartão vira "Entrar na emuNAND".
- [ ] No leitor: copiar a pasta `backup/` para um lugar seguro (é do console; nunca compartilhar).

## 4. Entrar na emuNAND
- [ ] Caixa desmarcada. "Entrar na emuNAND": inicia com "Iniciando emuNAND...". (E2.3-5)
- [ ] Primeiro boot mostra "Horizon OC has been installed".
- [ ] Configurações > Sistema mostra a versão com "AMS" (Atmosphère) e "E" (emuNAND).
- [ ] Ultrahand abre (L + baixo + R3); RH Perfis troca o perfil.
- [ ] Desligar pelo menu do sistema.

## 5. Usar padrão e pulo da contagem
- [ ] Marcar "Usar padrão" e iniciar a emuNAND: a linha "Liga sozinho em 3 s. Segure VOL- para
      voltar aqui." aparece ao lado da caixa. (E2.4-1)
- [ ] Desligar e ligar: tela escura com "Iniciando emuNAND em 3...", "2...", "1..." (texto
      deitado certo, legível) e "Segure VOL- para abrir o menu"; liga a emuNAND sozinho. (E2.4-2)
- [ ] Desligar e ligar segurando **VOL-** durante a contagem: abre o menu do RH Boot com a
      caixa marcada e o cartão da emuNAND selecionado.
- [ ] Desmarcar a caixa e iniciar a NAND original: o autoboot é desligado (próximo boot abre
      o menu sem contagem).
- [ ] Marcar a caixa com a NAND original: o próximo boot conta "Iniciando NAND original em 3...".
      Deixar no fim com o padrão que preferir.

## 6. Avançado > Nyx original
- [ ] Avançado > "Nyx original": a tela do RH Boot fecha e aparece o Nyx completo (em inglês),
      com barra de status. (E2.2-2)
- [ ] Aba "About": créditos do hekate/CTCaer completos e a linha "RH Boot (RH Pack), baseado no
      hekate do CTCaer" entre o polvo e os logos, sem cobrir nada. (E2.7-3)
- [ ] Joy-Con volta a ser o cursor normal; Launch/Options funcionam.
- [ ] Payloads: existe `hekate_oficial.bin` (reserva). **Não** abrir nesse teste (ele trocaria
      o `update.bin`; ver `como-instalar.md`).
- [ ] Aba "Home" do Nyx, botão "Reload" (embaixo à direita) > "Reload": volta à tela do RH Boot.

## 7. Teste de um nível de undervolt (só OLED/Lite)
- [ ] Avançado > Undervolt: lista com Padrão ("Em uso") e Níveis 1 a 5; Nível 1 "Testar",
      2 a 5 "Bloqueado". (E2.5-4)
- [ ] Nível 2: aparece "Bloqueado: confirme antes o nível 1 como estável."
- [ ] Nível 1 > "Testar e iniciar": a emuNAND liga. Usar uns 10–15 min (um jogo pesado).
      Se travar: segurar POWER 12 s e ligar de novo. (E2.5-5)
- [ ] Próximo boot: o autoboot fica desligado e aparece "O nível 1 ficou estável?" com "Não,
      travou" selecionado.
- [ ] Responder (Sim se não travou): o autoboot volta como estava (se a caixa estava marcada).
- [ ] Sim: a lista mostra Nível 1 "Em uso"/"Estável" e libera o Nível 2.
- [ ] (Se travou) Não: volta para o Padrão; a lista mostra "Travou, testar de novo".
- [ ] No leitor: `rhpack/undervolt/hoc.kip.bak` existe e `config/horizon-oc/config.ini` tem
      `mariko_cpu_uv_low`/`high` com o nível. Na emuNAND, o Horizon OC não mostra de novo
      "has been installed".

## 8. Atualizar firmware da emuNAND
Precisa da NAND original **mais nova** que a emuNAND: atualizar a NAND original pelo jeito
normal (item 2, online, sem CFW) antes.
- [ ] Avançado > "Atualizar firmware da emuNAND" > "Copiar e iniciar". Barra no passo 1 de 2
      (cópia) e 2 de 2 (conferência). Tempo: ______ min. (E2.6-1)
- [ ] Tela final: "Firmware copiado. Abra o RH Launcher para instalar." com as duas versões;
      a emuNAND liga sozinha em 3 s (ou na hora com "Iniciar agora").
- [ ] No leitor: `switch/rh-launcher/firmware/` com arquivos `.nca` e ao menos um `.cnmt.nca`;
      `switch/rh-launcher/firmware.ini` com a versão certa; não existe `firmware.tmp`.
      (E2.6-4; pasta nova desde E5-8)
- [ ] Instalar pelo RH Launcher (parte 10, "Firmware"). A emuNAND sobe de versão; a NAND
      original continua igual.
- [ ] Repetir com as duas na mesma versão: "Nada a copiar". (E2.6-3)
- [ ] (Se der) emuNAND mais nova que a NAND original: recusa de downgrade.
- [ ] Cancelar: VOL+ e VOL- juntos no meio da cópia; não sobra `switch/rh-launcher/firmware.tmp`.
- [ ] Modo automático: criar `switch/rh-launcher/pedido-firmware.ini` com `[pedido]` e
      `acao=copiar-firmware`, reiniciar: sem contagem, a cópia começa sozinha, o arquivo some e
      a emuNAND liga no fim. Com conteúdo errado: aviso e o arquivo é apagado. (E2.6-6)
- [ ] (Se tiver um Erista) repetir o primeiro item deste bloco.

## 9. RH Launcher (menu de homebrew)
Precisa da emuNAND funcionando (itens 3 e 4). O `hbmenu.nro` do zip já é o RH Launcher, compilado
pelo workflow `build` no GitHub Actions. Decisões em `decisoes-v0.1.md`, seção "RH Launcher" (E4-x).

**Pelo Álbum (modo applet)**
- [ ] Na emuNAND, abrir o Álbum: aparece a tela do RH Launcher (título "RH Launcher", mesmas cores
      do RH Transfer, letras com acento certas). (E4-1)
- [ ] No topo, à direita, a pílula amarela "Modo Álbum: memória limitada". (E4-5)
- [ ] Segurar R e abrir o Álbum: abre o Álbum de verdade (fotos), não o launcher. (E4-6)

**Lista e fixos**
- [ ] Os dois primeiros da lista são **NXThemes Installer** e **RH Transfer**, com o alfinete e
      "Fixo", nessa ordem. (E4-3)
- [ ] Cada app mostra ícone, nome, versão e autor (ex.: DBI). Um `.nro` sem ícone mostra o ícone
      azul "RH". (E4-2)
- [ ] O `hbmenu.nro` não aparece na lista. Um `.nro` em `switch/pasta/` aparece; em
      `switch/pasta/outra/` não.
- [ ] Cima/baixo andam; segurando, a lista corre; esquerda/direita pulam uma página.
- [ ] Rodapé: A Abrir · Y Favorito · L R Aba · + Sair.

**Abrir um app**
- [ ] A no **RH Transfer**: o RH Transfer abre. Sair dele com +: volta para o RH Launcher (não para
      o menu do console). (E4-1)
- [ ] A no **NXThemes Installer**: abre e funciona. Sair e voltar ao launcher.
- [ ] Com o RH Launcher aberto, + sai para o Álbum/menu do console.

**Favoritos e recentes**
- [ ] Y num app comum (ex.: DBI): aviso verde "DBI entrou nos favoritos", estrela amarela, e o app
      sobe para logo abaixo dos fixos. (E4-4)
- [ ] Y no RH Transfer: aviso vermelho "RH Transfer é fixo e não pode ser desfixado"; nada muda.
- [ ] R → aba **Favoritos**: fixos + DBI. R de novo → **Recentes**: os apps abertos acima, o último
      primeiro. L volta. 
- [ ] Abrir mais de 10 apps diferentes: Recentes mostra só os 10 últimos, sem repetir.
- [ ] Fechar tudo, abrir o launcher de novo: favoritos e recentes continuam.
- [ ] Y de novo no DBI: sai dos favoritos (aviso "saiu dos favoritos").
- [ ] No leitor: existe `switch/rh-launcher/rhlauncher.ini` com `[favoritos]` e `[recentes]`.

**Aviso de app pesado** (precisa de um `.nro` com nome que esteja no `pesados.txt`; para testar sem
o OlympusPort, ponha `DBI.nro` numa linha do `switch/rh-launcher/pesados.txt`, com o microSD no leitor)
- [ ] Pelo Álbum, o app da lista tem a etiqueta "Pesado". A nele abre a caixa "Este app precisa de
      memória cheia. Abra pelo app fixo (escolhido no RH Setup)." com **Voltar** marcado. (E4-5, E6-3)
- [ ] A em Voltar (ou B): a caixa fecha, nada abre.
- [ ] Direita para "Abrir mesmo assim" e A: o app abre.

**Pelo app fixo (memória cheia)** — antes, escolher o app fixo no RH Setup (parte 12) e reiniciar
- [ ] Abrir o app fixo: abre o RH Launcher **sem** a pílula "Modo Álbum". (E6-3)
- [ ] A no app pesado: abre direto, sem a caixa de aviso.
- [ ] Segurar R e abrir o app fixo: o jogo abre normal.
- [ ] Outro jogo qualquer (segurando R ou não): abre o jogo (não o launcher).

**Se algo der errado**
- [ ] Mandar `switch/rh-launcher/log.txt` (mostra o tipo de applet, quantos apps e o que foi aberto).
- [ ] Para voltar ao hbmenu oficial: ver o fim de `instalacao.md`.

## 10. RH Updater (aba do RH Launcher)
Precisa de internet (Wi-Fi) na emuNAND. O teste com um GitHub falso
(`rhpack/apps/rhlauncher/testes/updater-pc.sh`) já roda sozinho no workflow `build`. Se o console
não enxergar as releases do RH Pack (só acontece com o repositório privado), RH Boot, RH Launcher, RH Transfer, RH Setup e RH-Emu
mostram **Pelo zip** e "Atualize pelo zip da release"; Atmosphère e Horizon OC mostram a versão instalada e
**Em dia**, ou **Travado** com o motivo (A abre o texto inteiro) quando já saiu um mais novo (C9-1).

**Ver versões**
- [ ] R até a aba **RH Updater**: procura sozinha na 1ª vez ("Procurando ..." no rodapé). Cada
      linha mostra a versão instalada (de `switch/rh-launcher/versoes.ini`), a nova e a pílula
      ("Atualizar", "Em dia", "Travado", "Pelo zip", "Erro"). Com o zip recém-instalado: tudo "Em dia". (E5-1)
- [ ] Bateria no canto de cima; firmware da emuNAND no rodapé.
- [ ] Wi-Fi desligado + X: aviso "Sem internet" e nada quebra.
- [ ] L/R e + não funcionam enquanto procura ou baixa; voltam no fim.

**Atualizar um app pequeno**
- [ ] No leitor, editar `switch/rh-launcher/versoes.ini`: `NXThemes Installer=nxt-3.0.0` (uma versão
      menor que a atual). Abrir a aba, X: a linha fica "Atualizar" com `nxt-3.0.0 → <atual>`.
- [ ] A na linha: janela "Atualizando" com a barra em MB; no fim "Pronto". Sem reiniciar.
- [ ] Abrir o NXThemes Installer pelo launcher: abre. `versoes.ini` tem a versão nova;
      `switch/rh-launcher/tmp/` não existe mais. (E5-7)

**Atualizar tudo**
- [ ] No leitor, baixar a versão de 3 itens no `versoes.ini` (ex.: `DBI=900`, `Hekate oficial=v6.5.5`,
      `MissionControl=v0.16.0`). X, depois A em "Atualizar tudo (3)": a pergunta lista os 3 e diz
      que reinicia no RH Boot no fim; A confirma.
- [ ] Bateria abaixo de 30% sem carregador: janela amarela "Ligue o carregador"; ao ligar, segue
      sozinho. B cancela. (E5-7)
- [ ] No fim, contagem "Reiniciando no RH Boot em 5 s" (A reinicia na hora): o console reinicia
      **no RH Boot** (Erista/V2 com payload em RAM; OLED/Lite pelo modchip). (E5-7)
- [ ] **O payload continua o RH Boot**: a tela que aparece é a do RH Boot (não a do hekate
      oficial); no leitor, `bootloader/payloads/hekate_oficial.bin` tem a data de hoje e o
      `payload.bin` não mudou. `bootloader/hekate_ipl.ini` e `config/MissionControl/*.ini`
      continuam os seus. (D1, E5-7)
- [ ] Entrar na emuNAND, abrir a aba: os 3 ficam "Em dia".

**Recusas** (no leitor, no fim do `switch/rh-launcher/updater.ini`)
- [ ] Acrescentar `[Teste]`, `repositorio=shchmue/Lockpick_RCM`, `arquivo=Lockpick_RCM.bin`:
      a linha aparece "Recusado" e A não faz nada. Apagar depois. (E5-3)
- [ ] Apagar o `updater.ini`: ao abrir o launcher ele é criado de novo, igual ao do zip.

**Firmware da emuNAND (Parte B)** — o teste completo espera sair um firmware novo
- [ ] Ligar uma vez pela **NAND original** no RH Boot e voltar: no boot seguinte aparece
      "Lendo a versão da NAND original" por ~1 s e a entrada padrão liga sozinha (segurar VOL-
      fica no menu). No leitor, `switch/rh-launcher/sysnand_fw.txt` tem `versao=` certa e
      `rhboot_suporta=1`. (E5-9)
- [ ] Na emuNAND, linha "Firmware": "emuNAND X · NAND original X" (iguais). A → "Preparar":
      sem nada para atualizar, abre "Pronto para a NAND original" com o texto "Agora você pode
      atualizar a NAND original pelo jeito normal da Nintendo (...)". (E5-11)
- [ ] **Botão manual com a mesma versão**: RH Boot > Avançado > "Atualizar firmware da emuNAND"
      > "Copiar e iniciar": recusa com "Nada a copiar" (as duas na mesma versão). (E2.6-3)
- [ ] (Quando sair firmware novo) "Preparar" antes de atualizar a NAND original: Atmosphère e RH
      Boot sobem, o console reinicia, a mensagem aparece. Atualizar a NAND original pela
      Nintendo (NAND original no RH Boot). Voltar à emuNAND: linha "Firmware" com
      "Atualizar firmware". A, A: reinicia no RH Boot, que copia sem mostrar o menu e volta para
      a emuNAND. Abrir o launcher: abre direto em "Instalar o firmware na emuNAND" com o espaço
      livre e a bateria. Sem carregador, pede o carregador. Instalar: barra; reinicia no fim;
      emuNAND na versão nova com jogos e saves; `switch/rh-launcher/firmware/` apagada. (E5-10)
- [ ] Na NAND original, a linha "Firmware" diz "só na emuNAND".

**Se algo der errado**
- [ ] Mandar `switch/rh-launcher/log.txt` (cada passo do updater fica anotado com "updater:").
- [ ] Arquivo em uso: se sobrar `*.rhnovo`, abrir o launcher de novo troca; `pendentes.ini` some.

## 11. Forwarder do RH Launcher (ícone no menu)

Antes: gere o `.nsp` pelo GitHub Actions e mande para o microSD pelo RH Transfer (seção 15). Tudo
**na emuNAND**. Ele só instala num console que já tenha sigpatches, que não fazem parte do pack.

1. DBI → Browse SD Card → `rhpack/instalar/RH-Launcher.nsp` → Install → SD Card:
   termina sem erro.
2. Menu do Switch: aparece o ícone **RH Launcher**, com o ícone do pack e autor Rholow.
3. Abrir pelo ícone: o RH Launcher abre e o topo **não** mostra "Modo Álbum: memória limitada".
4. Abrir o OlympusPort pela lista: abre **sem** o aviso de memória e roda normal (memória cheia).
5. Sair do app volta ao RH Launcher; HOME e fechar o software voltam ao menu do Switch.
6. Na sysNAND o ícone **não** aparece (não foi instalado lá).


## 12. RH Setup (assistente da primeira vez)

Antes: copiar o zip por cima no microSD, **sem apagar a pasta emuMMC**. O `rhpack/apps/rhsetup/testes/logica-pc.sh`
já roda sozinho no workflow `build`. Tudo na emuNAND.

- [ ] Abrir o RH Launcher (Álbum) pela primeira vez: abre o **RH Setup** sozinho, no passo "1 Tema". (E6-4)
- [ ] O canto de cima mostra o modelo certo (Switch OLED ou Switch Lite).
- [ ] **Tema:** com um `.nxtheme` em `themes/` (mandar pelo RH Transfer, destino "Temas"), A > "Abrir o
      NXThemes": o NXThemes abre já na tela de instalar aquele tema. Instalar, sair do NXThemes: volta o
      RH Setup no passo 2 com o aviso "Voltou do NXThemes". Depois de reiniciar, o tema aparece.
- [ ] Sem nenhum `.nxtheme`: a tela explica como mandar pelo RH Transfer; X pula.
- [ ] **Perfil:** escolher Desempenho. No Status Monitor (Ultrahand), num jogo, a CPU/GPU chega no clock do
      perfil do seu modelo (OLED: portátil 1963/768 MHz; Lite: 1785/614 MHz), sem reiniciar.
- [ ] Voltar (B) e escolher Original: os clocks voltam ao de fábrica. O RH Perfis do Ultrahand mostra o mesmo.
- [ ] **App fixo:** a lista mostra os jogos/apps com nome e ID; demos primeiro, com a etiqueta "Demo".
      Escolher a demo; a tela Fim pede para reiniciar.
- [ ] Reiniciar, abrir a demo: cai no RH Launcher **sem** "Modo Álbum" (memória cheia).
- [ ] Segurar R e abrir a demo: a demo abre normal.
- [ ] O Álbum continua abrindo o RH Launcher (com "Modo Álbum"); segurando R, o Álbum de verdade.
- [ ] Fim > A: volta para o RH Launcher. Abrir o RH Launcher de novo: **não** abre o RH Setup sozinho.
- [ ] Abrir o RH Setup pela lista do RH Launcher: começa no passo 1; o perfil e o app atuais vêm marcados "Atual".
- [ ] + no meio do assistente > "Sair": volta ao RH Launcher e o RH Setup não abre mais sozinho.
- [ ] Se algo der errado: mandar `switch/rhsetup/log.txt` e `switch/rhsetup/estado.ini`.

## 13. Extras do pack

- [ ] Homebrew App Store (`switch/appstore/`) abre pelo RH Launcher e carrega a lista (precisa de internet).
- [ ] JKSV abre e lista os saves.
- [ ] SysDVR: `switch/SysDVR-conf.nro` abre; o sysmodule está rodando (padrão: RTSP).
- [ ] Status Monitor: Ultrahand > Status Monitor abre e mostra CPU/GPU/RAM/temperatura.
- [ ] sys-con: com um controle USB (DualShock, Xbox), ele funciona; `config/sys-con/` existe.
- [ ] PortNX: só depois de copiar a sua `prod.keys` para o microSD (ver LEIA-ME); abre e mostra as abas.

## 14. GeForce NOW, Xbox Cloud Gaming e Moonlight

Abrir sempre pelo app fixo (ou pelo ícone do forwarder, seção 15), não pelo Álbum.
- [ ] RH Launcher: aparecem "GeForce NOW", "Xbox Cloud Gaming" e "Moonlight (streaming do PC)", com a
      etiqueta "Pesado"; pelo Álbum, A mostra o aviso de abrir pelo app fixo.
- [ ] GeForce NOW (`switch/opennow/opennow.nro`): abre pelo app fixo; entrar na conta da NVIDIA; rodar um
      jogo de teste (um gratuito, como Fortnite) por alguns minutos, com imagem, som e controle.
- [ ] Xbox Cloud Gaming (`switch/green-nx/green-nx.nro`): abre pelo app fixo; entrar na conta da Microsoft
      pelo código em microsoft.com/link; rodar um jogo de teste (um gratuito com anúncios, se não houver
      Game Pass) por alguns minutos, com imagem, som e controle.
- [ ] Moonlight (`switch/moonlight/moonlight.nro`): com o Sunshine rodando no PC, abre pelo app fixo,
      acha o PC, pareia com o PIN mostrado e roda um jogo de teste (ou a área de trabalho) com imagem,
      som e controle.
- [ ] RH Updater: as três linhas aparecem ("GeForce NOW", "Xbox Cloud Gaming", "Moonlight (streaming do
      PC)") com a versão instalada.

## 15. Forwarders pelo GitHub Actions (RH-Emu, RH Launcher, GeForce NOW, Xbox Cloud Gaming, Moonlight)

O mesmo passo a passo da seção 10 do `rhemu/docs/teste-final.md`; se já fez lá, só marque aqui.

> **Desde a v0.1 refeita em 23/12/2026 (C11-4 do `rhpack/docs/decisoes-v0.1.md`), os cinco `.nsp` já vêm nos zips,
> em `rhpack/instalar/`:** não precisa do segredo, do workflow nem do RH Transfer; vá direto ao DBI (Browse SD Card →
> `rhpack` → `instalar`). O passo a passo abaixo fica para gerar de novo, se um dia precisar.

São cinco ícones para a tela inicial do Switch. Cada um é um `.nsp` que abre um `.nro` em modo
aplicativo (memória toda), sem passar pelo app fixo:

| Ícone (nome no menu) | Arquivo `.nsp` | Abre |
|---|---|---|
| **RH-Emu** | `RH-Emu.nsp` | `switch/rhemu/rhemu.nro` |
| **RH Launcher** | `RH-Launcher.nsp` | `hbmenu.nro` (raiz do microSD) |
| **GeForce NOW** | `GeForce-NOW.nsp` | `switch/opennow/opennow.nro` |
| **Xbox Cloud Gaming** | `Xbox-Cloud-Gaming.nsp` | `switch/green-nx/green-nx.nro` |
| **Moonlight** | `Moonlight.nsp` | `switch/moonlight/moonlight.nro` |

Eles são gerados pelo **GitHub Actions** com a sua `prod.keys` (segredo `PROD_KEYS` do repositório) e
saem só como **artefato do workflow, guardado por 1 dia**: nunca vêm no zip, na release, no repositório
nem no Drive (`rhemu/docs/decisoes.md` D-59, D-60 e D-79).

> **Antes de começar:**
>
> 1. **Uma vez só: o segredo `PROD_KEYS`.** Sem ele o workflow termina vermelho com "Feito com chave de
>    TESTE" e não deixa nada para baixar. Para criar, no navegador do celular, logado no GitHub:
>    `github.com/Rholow/rhos` → **Settings** → **Secrets and variables** → **Actions** →
>    **New repository secret** → Name: `PROD_KEYS` → Secret: o **texto inteiro** da sua `prod.keys`
>    (ou ela em base64) → **Add secret**.
> 2. **Sigpatches.** Um `.nsp` feito em casa não tem a assinatura da Nintendo: ele **só instala e abre
>    num console que já tenha sigpatches**, que **não fazem parte do RH Pack**. Se o DBI recusar a
>    instalação ou o ícone mostrar um erro, **pare e anote o erro**; o app fixo continua sendo o jeito
>    do pack de abrir com memória cheia.

Instale **só na emuNAND** (nunca na sysNAND). Tudo pelo celular, sem PC:

1. **Gerar no GitHub:** no navegador do celular, abra `github.com/Rholow/rhos` → **Actions** →
   **forwarders** (na lista da esquerda; no celular, toque em "All workflows" para ver a lista) →
   **Run workflow** → em "Qual forwarder gerar" escolha **todos** → **Run workflow** (botão verde).
2. Espere uns 3 minutos e atualize a página: a execução nova fica com o sinal **verde (✓)**. Se ficar
   **vermelha**, toque nela e leia a mensagem (a mais comum: falta o segredo `PROD_KEYS`, item 1 acima).
3. **Baixar o artefato no celular:** toque na execução verde → no fim da página, em **Artifacts**, toque
   em **forwarders-v0.1**. Baixa um `.zip` para a pasta **Downloads**. Baixe **no mesmo dia**: o
   artefato some depois de 1 dia (aí é só rodar o workflow de novo).
4. **Abrir o zip:** no app **Arquivos** do celular, toque em `forwarders-v0.1.zip` → **Extrair**. Saem
   os cinco `.nsp` da tabela.
5. **Abrir o RH Transfer no Switch:** ligue o console **na emuNAND**, abra o **RH Launcher** e escolha
   **RH Transfer** (fica fixo no topo da lista). Deixe a tela dele aberta.
6. **Mandar pelo celular:** com o celular **na mesma rede Wi-Fi** do Switch, aponte a câmera para o QR
   Code da tela do RH Transfer (ou digite o link que aparece embaixo dele) e, se pedir, digite o código
   mostrado no Switch. Na página que abre:
   - destino: **Jogos para instalar**;
   - arquivos: os cinco `.nsp`, da pasta onde o zip foi extraído (um de cada vez, se a página aceitar só
     um);
   - envie e espere a página e o Switch mostrarem que chegou.

   Eles ficam no microSD em `rhpack/instalar/`.
7. Aperte **B** para sair do RH Transfer e volte ao RH Launcher.
8. **Instalar pelo DBI:** no RH Launcher, abra o **DBI**. Os nomes abaixo são os do menu do DBI em
   inglês, iguais aos do `rhpack/docs/instalacao.md`. Para **cada um** dos cinco `.nsp`:
   1. **Browse SD Card**;
   2. a pasta `rhpack` → `instalar`;
   3. o arquivo (por exemplo `RH-Emu.nsp`) e aperte **A**;
   4. **Install**;
   5. **SD Card** (instalar no cartão).

   Espere a barra terminar antes do próximo. No fim, saia do DBI com **+** (ou **B** até a saída).
9. **Abrir pela tela inicial:** volte à tela inicial do Switch (botão **HOME**). Devem aparecer os ícones
   **RH-Emu**, **RH Launcher**, **GeForce NOW**, **Xbox Cloud Gaming** e **Moonlight**. Abra cada um
   **sem segurar nada**.
10. Depois de instalados, os `.nsp` de `rhpack/instalar/` podem ser apagados (no DBI, ou pelo microSD).

### O que conferir (forwarders)

- [ ] A instalação dos cinco terminou no DBI sem erro. Se deu erro, anote o texto exato e pare aqui.
- [ ] Os cinco ícones apareceram na tela inicial, cada um com o nome da tabela e o ícone do próprio app.
- [ ] **RH-Emu:** abriu **direto**, sem passar pela lista do RH Launcher e **sem** a tela "Aberto pelo
      Álbum (modo applet)". Abra um jogo de NES, jogue 1 minuto e saia com **+**. O `log.txt` (que agora é
      desta abertura; o do teste principal virou `log-anterior.txt`) começa com
      **`RH-Emu 0.1.0 — modo portátil, memória ...`**, **sem** "APPLET", e a linha `Status` diz
      **`Motor: tradutor (ARM64); memória executável: jitCreate`**.
- [ ] **RH Launcher:** abriu e o topo **não** mostra "Modo Álbum: memória limitada".
- [ ] **GeForce NOW**, **Xbox Cloud Gaming** e **Moonlight:** cada um abriu o próprio app (OpenNOW,
      green-nx e Moonlight), sem o aviso de abrir pelo app fixo.
- [ ] Se um ícone abrir e fechar na hora: confira que o `.nro` da coluna "Abre" existe no microSD.
- [ ] Na sysNAND nenhum desses ícones aparece (não foram instalados lá).

**Atenção à ordem dos logs:** faça esta parte **só depois** de copiar os arquivos da seção 5 do `rhemu/docs/teste-final.md`. Senão o
`log.txt` do teste principal vira `log-anterior.txt` e o do Álbum se perde. Depois desta seção, copie o
`log.txt` de novo, com outro nome (por exemplo `log-forwarder.txt`).

## Depois dos testes
- [ ] Nada de `backup/`, `emuMMC/`, `switch/rh-launcher/firmware/` ou chaves foi para o PC fora
      da pasta de backup pessoal, para a nuvem ou para o repositório.
- [ ] Anotar aqui os problemas e mandar junto com as fotos da tela.
