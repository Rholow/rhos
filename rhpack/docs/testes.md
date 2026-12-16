# RH Pack v0.1 — Testes do RH Boot no console

Checklist na ordem em que os testes devem ser feitos. Cada item depende do anterior.
Marque `[x]` o que passou e anote embaixo o que deu diferente (foto da tela ajuda: o botão
Capture do Joy-Con grava um print em `bootloader/screenshots/`).

Nada aqui foi testado num console ainda: na nuvem, tudo foi conferido só no PC (simulador da
tela e, no Atualizar firmware, chaves de teste falsas). As decisões de cada item estão em
`decisoes-v0.1.md` (número entre parênteses).

## 0. Antes de começar
- [ ] Backup do microSD inteiro no PC (se já houver `emuMMC/`, guardar com cuidado).
- [ ] microSD em FAT32 com espaço para a emuNAND (OLED ~58 GB, Lite ~30 GB) + 1 GB de folga.
- [ ] `RH-Pack-v0.1.zip` extraído e copiado para a raiz do microSD.
- [ ] Conferir no PC: existem `payload.bin`, `bootloader/update.bin`,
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
- [ ] No PC: copiar a pasta `backup/` para um lugar seguro (é do console; nunca compartilhar).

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
- [ ] No PC: `rhpack/undervolt/hoc.kip.bak` existe e `config/horizon-oc/config.ini` tem
      `mariko_cpu_uv_low`/`high` com o nível. Na emuNAND, o Horizon OC não mostra de novo
      "has been installed".

## 8. Atualizar firmware da emuNAND
Precisa da NAND original **mais nova** que a emuNAND: atualizar a NAND original pelo jeito
normal (item 2, online, sem CFW) antes.
- [ ] Avançado > "Atualizar firmware da emuNAND" > "Copiar e iniciar". Barra no passo 1 de 2
      (cópia) e 2 de 2 (conferência). Tempo: ______ min. (E2.6-1)
- [ ] Tela final: "Firmware copiado. Abra o RH Launcher para instalar." com as duas versões;
      a emuNAND liga sozinha em 3 s (ou na hora com "Iniciar agora").
- [ ] No PC: `rhpack/firmware-emunand/` com arquivos `.nca` e ao menos um `.cnmt.nca`;
      `rhpack/firmware-emunand.ini` com a versão certa; não existe `firmware-emunand.tmp`.
      (E2.6-4)
- [ ] Instalar com o Daybreak (o RH Launcher ainda não existe) apontando para a pasta. A
      emuNAND sobe de versão; a NAND original continua igual.
- [ ] Repetir com as duas na mesma versão: "Nada a copiar". (E2.6-3)
- [ ] (Se der) emuNAND mais nova que a NAND original: recusa de downgrade.
- [ ] Cancelar: VOL+ e VOL- juntos no meio da cópia; não sobra `firmware-emunand.tmp`.
- [ ] Modo automático: criar `rhpack/pedido-firmware.ini` com `[pedido]` e
      `acao=copiar-firmware`, reiniciar: sem contagem, a cópia começa sozinha, o arquivo some e
      a emuNAND liga no fim. Com conteúdo errado: aviso e o arquivo é apagado. (E2.6-6)
- [ ] (Se tiver um Erista) repetir o primeiro item deste bloco.

## Depois dos testes
- [ ] Nada de `backup/`, `emuMMC/`, `rhpack/firmware-emunand/` ou chaves foi para o PC fora
      da pasta de backup pessoal, para a nuvem ou para o repositório.
- [ ] Anotar aqui os problemas e mandar junto com as fotos da tela.
