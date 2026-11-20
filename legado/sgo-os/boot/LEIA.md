# RhOS 2.0 — Rholow OS para Nintendo Switch OLED

Sistema próprio que inicia pelo Hekate, com visual de console original, e reúne em um só lugar, sem reiniciar:

| Aba | O que faz |
|---|---|
| Início | "palco" com o jogo em foco, prateleira com seus jogos e atalhos rápidos |
| Biblioteca | apps nativos do RhOS e apps Linux (diagnóstico, OpenGL, Vulkan, terminal) |
| Android | LineageOS 22.2 (Android 15) com Play Store, dentro do RhOS |
| Steam | login por QR code, biblioteca, download e jogos (Proton ARM, Proton x86, Wine; Box64/FEX; DXVK) |
| Sistema | memória, ZRAM/swap, CPU, GPU, armazenamento, temperatura, Wi-Fi, Bluetooth |
| Configurações | Wi-Fi (redes, senha pelo teclado na tela), Bluetooth (parear controles e fones), Som, Tela, Controles, Atualizações, Sobre |
| Energia | suspender, reiniciar, desligar |

**Painel rápido** (botão Y ou toque no relógio): Wi-Fi, Bluetooth, volume, brilho, bateria, suspender.

## Instalar (no PC com Windows)

1. Extraia a pasta inteira `RhOS_2.0` (o instalador precisa da pasta `dados` ao lado).
2. Conecte o microSD do Switch ao PC.
3. Abra **Instalar RhOS.exe** (pede permissão de administrador para preparar o cartão).
4. Escolha o cartão (só aparecem cartões removíveis), marque a confirmação e clique em **Instalar RhOS**.

O instalador apaga o cartão, cria o FAT32 com o Hekate e o RhOS, copia tudo conferindo cada arquivo (SHA-256) e reserva o restante para o volume ext4 do RhOS (jogos, Steam, Android), deixando ~6 GB livres para atualizações. Não há emuNAND.

## Primeira inicialização

- Ligue pelo seu método habitual. O Hekate inicia o RhOS sozinho em 3 s; segure **VOL−** ao ligar para ver o menu do Hekate.
- A primeira inicialização demora mais (~30–60 s de texto na tela): o RhOS cria o volume ext4.
- Wi-Fi: Configurações → Wi-Fi → escolha a rede e digite a senha no teclado da tela.
- Joy-Con encaixados funcionam direto. Soltos (ou outros controles e fones): Configurações → Bluetooth → **Procurar dispositivos** e segure o botão de sincronização do Joy-Con (não precisa do dump do Hekate).

## Controles

| Botão | Ação |
|---|---|
| Direcional / analógico, toque | navegar e selecionar |
| A / B | abrir / voltar |
| L / R | trocar de aba |
| Y ou + | painel rápido |
| − | Configurações |
| X | atualizar (Steam) / esquecer rede ou dispositivo (Configurações) |
| HOME | volta ao Início |
| VOL+ / VOL− | volume do console (com indicador na tela) |
| POWER (toque) | suspender; toque de novo para acordar |
| POWER (segurar) | menu de energia |
| POWER + VOL− por 2 s | sai do Android e volta ao RhOS |

## Desempenho e memória

- CPU até 1020 MHz; GPU até 460,8 MHz no portátil e 768 MHz na dock (limites de fábrica). RAM 1600 MHz (`ram_oc=1600000`). Sem overclock nem tensão.
- ZRAM (metade da RAM, lz4), swapfile de 1 GB, ajustes da memória virtual, **sgo-oomd** (equivalente ao systemd-oomd).
- Kernel oficial do LineageOS 22.2 + dois módulos do RhOS compilados das mesmas fontes e configuração (CRCs conferidos com os 351 módulos oficiais): Bluetooth (hci_vhci) e binfmt_misc.

## Se algo falhar

Abra o cartão no PC e envie a pasta `rhos/logs` (boot.log, kernel.log, android.log, wifi.log, bluetooth*.log, hardware.txt, status.txt) junto com um vídeo.

## Licenças

Kernel e módulos: GPL-2.0. Android: LineageOS (Apache-2.0/GPL); MindTheGapps: termos do Google. Hekate: GPL-2.0. U-Boot: GPL-2.0+. Box64: MIT. Wine/Proton: LGPL-2.1/BSD. DXVK: zlib. DepotDownloader + modo RhOS: GPL-2.0 (fonte em `fontes/`). Fonte Ubuntu Sans: Ubuntu Font Licence 1.0. Steam e jogos: termos da Valve e dos editores — o RhOS só baixa jogos da sua conta.
