# RhOS (ex-SGO) â€” ponto de retomada

## 19/11/2026 ~06:50 — PAUSADO A PEDIDO DO USUÁRIO. RhOS 2.6.0 pronto em release/RhOS_2.6 (todos os testes PC + root passaram, 0 avisos)
- release/RhOS_2.0 = 2.5.0 (Loja), que o usuário instalou no cartão com o instalador (instalação limpa, ~06:45). RhOS_2.6 = cópia + 2.6.0 (35 arquivos, SHA-256 ok; linux.sqfs novo com strace, sha f66504b1…).
- 2.6.0: Steam com busca (X, kb_mode=2), página do jogo (M_GAME quase tela cheia + steam-details da loja), download com status/<id> (baixando/pausado/erro: motivo), Pausar/Retomar, barra sempre visível, retomada automática de download interrompido, "Apagar download"; jogo: tela de carregamento (loading_frame) e motivo ao fechar (steam-cli last-result/last-run.log, WINEDEBUG=fixme-all); HOME volta dos apps da Loja (sgo_android exit_combo); Vulkan 1280x720; x11-app nvdiag (strace, 1x por boot) → rhos/logs/xorg-nvidia-diagnostico.txt; logs novos steam-ultimo-jogo.log / steam-ultimo-download.log.
- Testes novos: test_steam_flow.sh 18/18, test_ui_steam.sh 7/7 (shots/steam26). Pacote: scripts/108_release_260.sh.
- Teste 9 (2.4.0, logs_teste9): NVIDIA "Failed to initialize the NVIDIA graphics device" (32.3.1) → tudo por software; 10 Second Ninja X: tela preta 87 s na 1ª criação do prefixo Proton; vkcube em janela pequena.
- PRÓXIMO (estava começando): tentar o driver L4T 32.7.4 como 2ª opção no x11-app (libs em ~/sgo-rootfs/noble-2.2.0: tegra 123 MB, nvidia_drv.so 32.7.4) → copiar para /opt/rhos/l4t-32.7 no runtime, Xorg -modulepath alternativo + LD_LIBRARY_PATH; ordem NVIDIA 32.3.1 → NVIDIA 32.7.4 → fbdev. Depois: ler xorg-nvidia-diagnostico.txt do próximo teste no Switch.
- Ainda não dá para confirmar no PC: HOME no Android, diagnóstico strace (no PC o ARM é emulado), jogo abrindo de verdade.
## 19/11/2026 ~06:20 — RhOS 2.5.0 pronto em release/RhOS_2.0 (Loja nativa). O cartão D: tem a 2.4.0 (instalação limpa ~05:40; o usuário está testando)
- Aba "Loja" (P_ANDROID, ui.c): store_* (busca via kb_mode=1, sres[40], M_STORE, confirm_act 6 = desinstalar), ícones `play:<pkg>` em art() (`.rhos-play/icons/<pkg>.bgra`), store_prepare copia accounts_ce.db/gsf_id/build.prop para /run/sgo/rhos-play no início e após o Android.
- `play-cli`: status/state, last_error, rating (DocV2.14 float) e downloads (AppDetails.13), ícones PIL, meta/<pkg>.tsv. Loja ligada para todos (só o autoteste segue atrás de `rhos/loja-teste`).
- `src/sgo_store_queue.h` (header-only, testado com pm falso) + `sgo-android --install` (instala/remove a fila e volta 12 s depois; limite de 4 min). A fila roda em toda abertura do Android.
- sgo_input: comando de roteiro `sleep N` (segundos) para testes com tarefas em segundo plano.
- Pacote: `scripts/106_release_250.sh` (+ root `101r`). Cópia da 2.4.0: `release/_interno_240`.
- Próximo: resultado do teste da 2.4.0 no Switch (xorg-nvidia.log, linux-session.log); confirmar no console o token do Google (`.rhos-play/play.log`); Android no boot congelado + troca de tela.
## 19/11/2026 ~02:30 â€” RhOS 2.4.0 pronto em release/RhOS_2.0 (Parte 1 completa; Parte 2 fundaÃ§Ãµes, desligada)
- CÃ³pia interna da Parte 1: `release/_interno_parte1` (voltar a ela se a Parte 2 quebrar algo). Logs do teste da 2.2.0: `logs_teste8` (+ `vol/`).
- **Runtime = rootfs 2.1.0** (`~/sgo-rootfs/noble`, restaurado do backup; a 2.2.0 ficou em `~/sgo-rootfs/noble-2.2.0`) + `nvidia-tegra.conf` corrigido (era `/usr/lib/tegra`, inexistente â†’ driver NVIDIA nunca carregou) + `xserver-xorg-video-fbdev` 0.5.0 (repo L4T, ABI do Xorg 1.20, `apt-mark hold`) + `mesa-vulkan-drivers` (sÃ³ `lvp_icd.json`) + `iptables` (legado) + `dnsmasq-base`. Scripts: `98_runtime_230.sh`, `99f_fbdev_install.sh`, `103_net_install.sh`.
- Steam: `dotnet_env` (GCRegionRange 32 GB, GCHeapHardLimit 1,5 GB) sÃ³ no DepotDownloader; `steam-cli` repete 3Ã— se o .NET nÃ£o iniciar; `flock` por login/biblioteca.
- VÃ­deo: `x11-app` NVIDIA â†’ fbdev+Mesa (xthreads.so); logs `rhos/logs/xorg-nvidia.log` e `xorg-fbdev.log`. **O 1Âº teste no Switch precisa trazer esses dois logs**: dirÃ£o se o NVIDIA 32.3.1 abre a tela no kernel Lineage.
- Bluetooth desligado (liga com `rhos/bluetooth-teste`). Parte 2 desligada: `rhos/android-rede-propria` (veth/NAT/DHCP, `android-net`, `sgo_android_bg.h`), `rhos/loja-teste` (backend `play-cli` + autoteste â†’ `rhos/logs/loja.log`).
- Pacote/testes: `scripts/101_release_240.sh` (PC) + `wsl -u root bash scripts/101r_root_tests.sh`. Testes novos: test_steam_gc, test_x11, test_steam_download, test_play, test_android_bg (+ test_android_bg.c, vafrag.c antigo nÃ£o usado).
- PrÃ³ximo (Parte 2): ler `loja.log` do autoteste no console (conta/token/entrega reais); aba Loja na UI; instalar pendentes com `pm install-create/write/commit` via android_sh com stdin; congelamento + troca de tela SurfaceFlingerâ†”fbdev; Android no boot.

## 19/11/2026 madrugada â€” RhOS 2.2.0 pronto em release/RhOS_2.0 (usuÃ¡rio instala pelo instalador)
- Runtime: Steam oficial (steam-launcher 1.0.0.87, Valve) + Box86 (opcional, /root/.rhos-box86) + BOX32 do Box64 para 32 bits; driver NVIDIA L4T **32.7.4** com reserva 32.3.1 em /opt/rhos/l4t-32.3 (`runtime/.../l4t-fallback`, troca automÃ¡tica no x11-app se o Xorg nÃ£o subir; flag /root/.rhos-l4t323). Backup do rootfs: ~/sgo-rootfs/noble-2.1.0-backup.
- `runtime/.../steam-client` (ui/install/run/progress/status); UI: botÃ£o âˆ’ na aba Steam abre a Steam completa; com login (loginusers.vdf) Instalar/Jogar usam o cliente oficial (nuvem/conquistas), progresso via appmanifest.
- x11-app Ã  prova de travamento (TERMâ†’KILL 3 s, 10 s para subir, xrandr com timeout). Prioridade baixa (nice) em serviÃ§os/jobs.
- Teste 2.1.0 (logs_teste7): biblioteca + 572 capas OK; Android ligou (Wi-Fi entregue) e mostrou a UI do Android â€” usuÃ¡rio quer Play Store NATIVA (loja do RhOS com conta Google, como a Steam/DepotDownloader) e Android ligado no boot, congelado (cgroup freezer) + rede prÃ³pria (veth/NAT) â€” prÃ³xima fase.

## 19/11/2026 â€” RhOS 2.1.0 instalado limpo (35/35)
- Android "integrado": sem "Android completo"; app abre direto (monkey), Trebuchet desativado (FallbackHome preto), `native_tick` volta ao RhOS quando a tela inicial do Android aparece; bootanimation RhOS (`tools/mkbootanim.py`, bind sobre /product/media/bootanimation.zip).
- Steam: limite da UI 256 â†’ 3000 jogos; capas oficiais (`runtime/.../steam-covers`, CDN pÃºblico, 256x256 BGRA em .sgo-steam/covers, `tests/test_steam_covers.sh`); detalhes (desenvolvedor, ano, controle, % avaliaÃ§Ãµes) em library.tsv colunas 6-9; log do download copiado para `rhos/logs/steam-download.log` a cada 60 s.
- Toque: arrastar rola as grades (drag_on/drag_moved em ui.c).
- Boot: bl33.bin com stdout/stderr "serial,noscreen00" (original em release/RhOS_2.0/fontes/bl33.bin.original) + noticker=1.
- Pendentes: download Steam lento/parado (ver steam-download.log), nuvem Steam + conquistas (exige cliente oficial da Steam via Box64 â€” fase prÃ³pria), Bluetooth.

## 19/11/2026 â€” RhOS 2.0.3 instalado limpo (35/35 SHA-256)
- Teste 2.0.2 (`logs_teste5`): Android saÃ­a com 126 = pivot_root recusado porque a raiz do RhOS Ã© o rootfs do initramfs. Agora `src/sgo_container.h`: MS_MOVE da raiz do contÃªiner sobre "/" + chroot (setns usa LOOKUP_DOWN e cai nela). Autoteste no boot da VM (`SGO_CONTAINER_ROOT_OK`, VM 10/10). android.log ganhou bloco "=== DIAGNÃ“STICO ===" (erro fatal, erro anterior, motivo, causa provÃ¡vel).
- Steam: biblioteca era lenta (1866 licenÃ§as, 1 pedido por app). `RequestAppInfoBatch` (patch no `scripts/41_depotdl_build.sh`) + library.tsv gravado a cada lote. Testado no PC com a conta do usuÃ¡rio (QR escaneado por ele): 1069 jogos em 38 s. Token apagado. Build x64 em `~/sgo-steam/out-x64`.
- BT: btwake nÃ£o existe no kernel; agora variantes por tentativa (115200 / download a 3 Mbaud / sem RTS-CTS) + log das linhas CTS/RTS.
- Boot: falta confirmar com foto se os quadrados coloridos (Hekate/U-Boot) sumiram com logo 32 bits + stdout serial.

## 18/11/2026 ~21:30 â€” RhOS 2.0.2 instalado limpo no cartÃ£o (35/35 SHA-256, volume marcado para recriar)
- Teste 2.0.1 (logs `logs_teste4`, volume lido no PC com `scripts/79_read_volume.sh`): relÃ³gio OK, **login Steam por QR OK**.
- Causas e correÃ§Ãµes 2.0.2: biblioteca Steam (SgoMode lia `Licenses` nula antes do callback â†’ espera atÃ© 30 s; DepotDownloader novo vai por `rhos/runtimes/linux.d/` copiado pelo init sobre o runtime); apps Linux ("Cannot open virtual console 1": kernel sem VT â†’ `src/vtshim.c` LD_PRELOAD no Xorg, testado com o Xorg real emulado â†’ passa da etapa do console); Android 129 = "Failed to bind mount /bootstrap-apex" porque **chroot** Ã© desfeito pelo setns do init A15 â†’ `pivot_root` em namespace prÃ³prio + android_sh via setns (provado por `tests/test_pivot.sh`); rhos-update sem `/dev/fd` â†’ init cria links; BT: btwake (/proc/bluetooth/sleep/btwake) + polaridades; HOME 2 s fecha app (UI e sgo-padd); teste de controles com analÃ³gicos; boot sem texto (stdout serial no boot.cmd + logo Hekate 32 bits + splash do init `sgo-ui --splash`).
- Testes: VM 9/9, loop 8/8, compat 7/7, pivot 2/2, contÃªiner Android 21/21 (`tests/test_android_container.sh`), vtshim (`tests/test_vtshim.sh`), bthci 4/4, relÃ³gio 5/5, qr 5/5, pkg 70/70, UI 22. Script do pacote: `scripts/82_release_202.sh`.

## 18/11/2026 ~07:00 â€” RhOS 2.0.1 no cartÃ£o (initramfs + boot.scr; volume de dados mantido)
- Teste 2.0 (logs em `logs_teste3`, vÃ­deos `shots/video_v20`): volume/vendor/GPU/Wi-Fi/Ã¡udio/volume OK; visual aprovado pelo usuÃ¡rio.
- Falhas e correÃ§Ãµes 2.0.1: relÃ³gio em 2000 â†’ Steam sem TLS (`src/sgo_clock.c` offset ao RTC MAX77620 sÃ³ leitura + `runtime/.../clock-sync` HTTP Date; TZ BrasÃ­lia); Android 129 com motivo cortado (printk_devkmsg=on, nÃ³s loop/dm/binder no /dev do contÃªiner p/ apexd-bootstrap, boot.reason); Wi-Fi entregue ao Android sÃ³ quando wificond sobe; ZL/ZR/captura/L3/R3 prÃ³prios + `src/sgo_padd.c` (Joy-Cons do trilho â†’ pad Xbox via uinput nos jogos); bthci testa vÃ¡rias velocidades apÃ³s o patch e loga bytes; init sem fds 0-2 (kernel sem VT) â†’ stdout/stderr = /dev/kmsg; btd busca por ciclos; bootargs loglevel=3 audit=0.
- Testes: VM 9/9, loop 8/8 (root), compat 7/7 (root), bthci 4/4, relÃ³gio 5/5 (`tests/test_clock.sh`), qr 5/5, pkg 70/70, UI 22. Scripts: `scripts/74_full_test.sh`, `77_release_201.sh`.
- PrÃ³ximo: logs do teste 2.0.1 â€” `android.log` deve trazer o motivo real do reinÃ­cio do Android; `bluetooth-hci.log` a velocidade que respondeu; `wifi`/netd.log a linha "relÃ³gio ajustado pela internet".

## 18/11/2026 02:30 â€” RhOS 2.0 instalado LIMPO no microSD (34/34 SHA-256 ok), aguardando teste no Switch
- Causa real da 1.0.1 ("sÃ³ input funciona"): runtime squashfs em **xz** (kernel sÃ³ tem SQUASHFS_ZLIB) â†’ sem Steam, sem Wi-Fi, sem volume ext4. Android cÃ³digo 129 = **selinuxfs nÃ£o montado** no contÃªiner. Logs em `logs_teste2`, vÃ­deo em `video_teste2`.
- 2.0: runtime gzip `-b 128K -no-xattrs`; sgo-android monta selinuxfs + fstab do contÃªiner (first_stage_mount jÃ¡ montado = pulado pelo fs_mgr); mkfs sem orphan_file/large_dir/etc. (journal 128M sÃ³ >= 8 GiB); GPU ligada no boot + limite; netd/btd supervisionados por init (`start_service`); scripts do runtime em `/sgo/rtfiles` (initramfs) copiados a cada boot.
- Kernel: Ã¡rvore `~/sgo-kernel-build-01/build-lineage` = lineage.config exata (+LOCALVERSION -g29d4f3430fe5, BT_HCIVHCI=m, BINFMT_MISC=m). 12017 CRCs dos 351 mÃ³dulos do vendor iguais. Image OFICIAL mantido; sÃ³ `hci_vhci.ko` e `binfmt_misc.ko` vÃ£o em `/sgo/modules` (initramfs). Header do nvhost precisa de `scripts/85b_fix_nvhost_json.sh`.
- Ãudio: codec RT5640 (nÃ£o rt565x). Mixer de `ref/audio/nvaudio_conf.xml`. `src/sgo_audio.c` (ioctls ALSA), `sgo_audiod.c` (VOL+/-, jack, /run/sgo/volume), `sgo_sfx.c` (sons sintetizados).
- BT: `src/sgo_bthci.c` (patchram BCM4356A3.hcd em ttyTHS3 â†’ /dev/vhci), runtime `btd` (dbus em /root/.rhos-bus compartilhado, agente NoInputNoOutput, auto-pareia controles ao procurar).
- UI nova "Linha" (ui.c reescrito; sgo_gfx com AA e alvos fora da tela; fontes Ubuntu Sans). Capturas `shots/rhos`, folha `shots/folha_rhos.jpg`.
- Testes: compat 7/7, loop 8/8, VM 9/9, bthci 4/4, pkg 70/70, qr 5/5, UI 22 telas. Rodar: `scripts/92_all_tests.sh` + (root) `tests/test_loop_mount.sh` e `tests/test_kernel_compat.sh`.
- Pacote: `release/RhOS_2.0` (tools/make_release.sh reaproveita imagens Android do 1.0 apÃ³s e2fsck). RelatÃ³rio: `release/RhOS_2.0/NOVIDADES.md`.
- PrÃ³ximo: analisar `rhos/logs` do teste do usuÃ¡rio com a 2.0 (android.log agora traz as mensagens do init Android; wifi.log, bluetooth-hci.log, hardware.txt).

---
## HistÃ³rico anterior (17/11/2026 21:15)

## DecisÃµes do usuÃ¡rio (17/11)
- Nome: **RhOS (Rholow OS)**. Caminhos internos continuam `sgo/`.
- Tudo dentro do RhOS, sem reboot: abas Android (LineageOS 22.2 + Play Store em contÃªiner) e Steam (QR, biblioteca, download, Wine/Box64/DXVK).
- GPU nos limites Nintendo (460,8 portÃ¡til / 768 dock, por detecÃ§Ã£o de dock); CPU 1020. Aprovado.
- CartÃ£o: sem particionar alÃ©m do FAT32; volume ext4 em pedaÃ§os â‰¤4 GiB (`sgo/vol/volNNN.img`) unidos por device-mapper no init; ocupa todo o cartÃ£o menos ~6 GB. Sem emuNAND.
- Bluetooth para controles e fones; usuÃ¡rio farÃ¡ o Dump Joy-Con BT.
- Instalador `.exe` que seleciona o microSD e instala tudo. O usuÃ¡rio testa a 0.8.1 antes da 1.0.
- 0.8.1 no aparelho: tela funcionou; pediu fluidez, menos input lag, suspender igual Switch, visual de console, animaÃ§Ã£o de boot.

## Arquitetura 1.0
- Kernel: **oficial LineageOS 22.2 nx_tab** (mesmos commits do nosso: kernel-nx 29d4f343, nvidia-nx ca59ab6, nvgpu 245403fa) â€” `~/sgo-lineage/Image`, sem VT e sem BINFMT_MISC (Box64 chamado explicitamente).
- MÃ³dulos e firmware: `sgo/vendor.img` (vendor do LineageOS), carregados pelo init (modules.load + lkm_loader_target), firmware em /vendor/firmware.
- Android: `sgo/android/{system,system_ext,product,odm}.img` com MindTheGapps integrado (`scripts/47_android_gapps.sh`, verificado 38/38); lanÃ§ador `src/sgo_android.c` (contÃªiner, cgroup nega major 179, overclock switch anulado, POWER+VOL- sai).
- Runtime Linux: `sgo/runtimes/linux.sqfs` (Ubuntu 24.04 + L4T 32.3.1 + Xorg + BlueZ + PulseAudio + Box64 + Wine 11.22 WoW64 + DXVK 1.10.3 + DepotDownloader com modo RhOS). switch-bsp postinst neutralizado (escrevia no cartÃ£o!).
- Init: `src/init.c` + `src/sgo_mem.c` (ZRAM, swapfile, VM tuning, sgo-oomd PSI, GPU cap por dock), volume ext4 com mkfs na 1Âª inicializaÃ§Ã£o (marcador `sgo/vol/.format`).
- UI: `src/ui.c` reescrita (RhOS, abas, animaÃ§Ãµes, page-flip + vsync, transposiÃ§Ã£o em blocos, POWER = suspend-to-idle `freeze`, segurar = menu).
- Instalador: `sgo-os/installer` (C# WinForms, `scripts/49_installer_build.sh`) â†’ `Instalar RhOS.exe`.
- Pacote: `tools/make_release.sh` â†’ `C:\SGO_Work\release\RhOS_1.0`.

## AtualizaÃ§Ãµes (17/11 21:40)
- No cartÃ£o tudo Ã© `rhos/` (wifi.conf, vol/, runtimes/, android/, vendor.img, logs/) e `switchroot/rhos/`; caminhos internos `/sgo/...` e binÃ¡rios `sgo-*` continuam.
- Logs para o usuÃ¡rio mandar: `rhos/logs/{boot,kernel,android,linux-session}.log` + `status.txt` (init e sgo-android gravam).
- Play Store: registro oficial do Google (cartÃ£o "Liberar Play Store" com QR + ID GSF, lido automaticamente). UsuÃ¡rio recusou spoof (eu tambÃ©m) e recusou Aurora "por enquanto".
- Atualizador de componentes: `runtime/linux/usr/lib/sgo/rhos-update` (proton-arm, proton-x86, wine; versÃµes lado a lado em /var/lib/rhos, ponteiro active/, rollback). DXVK/Box64/DepotDownloader fixos. UI: ConfiguraÃ§Ãµes â†’ AtualizaÃ§Ãµes. NÃºcleo (kernel/init/UI) ainda sem canal de atualizaÃ§Ã£o (precisa de um lugar para publicar).
- Proton: GE-Proton11-12 aarch64 (FEX in-process, WineD3D) e x86_64 (Box64, DXVK 1.10.3); steam-cli escolhe e memoriza por jogo.
- Instalador corrigido para leitores USB que ficam "inicializados" apÃ³s Clear-Disk (primeira tentativa do usuÃ¡rio falhou nisso; cartÃ£o ficou MBR sem partiÃ§Ã£o).

- 17/11 22:05: 2Âª tentativa do instalador "travou" na etapa 4/4 (Windows zera cada pedaÃ§o FAT32 ao fechar, ~3,5 min/4 GB, sem progresso). Corrigido: SetFileValidData + SeManageVolumePrivilege (reserva instantÃ¢nea); se recusado, zera com MB/s e tempo restante. Init sem lazy_journal_init (pedaÃ§os podem conter lixo antigo). `scripts/63_fix_reserve.sh` atualiza o pacote no lugar.

- 17/11 22:20 teste no Switch: Steam e Play Store nÃ£o iniciaram, sem som, usuÃ¡rio nÃ£o achou o menu do Hekate (dump Joy-Con nÃ£o feito). Aguardando vÃ­deo + rhos/logs.
- Joy-Con: kernel Lineage tem joycon-serdev.ko (trilho, sem BT/dump; estÃ¡ no modules.load) e hid-nintendo=y (BT). Lineage usa jc_setup.sh + joycon_mac.ini (dump Hekate) no Android.
- Bluetooth no runtime Linux NÃƒO funciona com o kernel Lineage: BT em /dev/ttyTHS3 (BCM4356A3.hcd em /vendor/firmware), mas HCIUART sÃ³ com LL (sem H4/BCM) e sem HCIVHCI. OpÃ§Ãµes: compilar hci_vhci.ko p/ o kernel Lineage + ponte H4 em userspace (patchram + ttyâ†’/dev/vhci), ou usar a pilha BT do Android.

- 17/11 ~22:45 CORRIGIDO (1.0.1, jÃ¡ no cartÃ£o e no pacote): init fechava o fd do loop com AUTOCLEAR antes de montar (kernel soltava o loop â†’ vendor/runtime/Android nÃ£o montavam) + dm_init zerava a tabela de pedaÃ§os (DM_TABLE_LOAD EINVAL). Teste real `tests/test_loop_mount.sh` (wsl -u root) 8/8. sgo-android: mesmo bug do loop + cgroup aplicado antes do init Android (pipe). Hekate bootwait=3. Logs do 1Âº teste em C:\SGO_Work\logs_teste1.
- NÃƒO publicado ainda (sÃ³ no cÃ³digo-fonte): visual sem barra lateral (ui.c) â€” usuÃ¡rio NÃƒO quer estilo Switch: quer visual ORIGINAL de console, com bons sons; refazer. Bug corrigido junto: botÃµes redondos do inÃ­cio abriam a aba errada pelo controle (go_page(Ã­ndice)). netd novo (Wi-Fi sempre ligado, arquivos em /root/.rhos-net: request/scan-request/forget/scan.tsv/status/pause).
- Teste da 1.0.1 (vÃ­deo Downloads\WhatsApp Video 2026-11-17 at 22.41.32.mp4): usuÃ¡rio diz que sÃ³ a entrada funciona, nada mais. Prioridade mÃ¡xima: logs do cartÃ£o + vÃ­deo.
- Entrega pedida para 18/11: RhOS 2.0 (release\RhOS_2.0), instalaÃ§Ã£o LIMPA e completa no microSD, com 5 verificaÃ§Ãµes ao fim de cada etapa. Tarefa agendada: rhos-continuar-0121.
- PENDENTE (usuÃ¡rio pediu para depois de 01:21 de 18/11):
  1. Visual original de console + sons de interface (tocar via ALSA).
  2. Tela de Wi-Fi com teclado na tela (UI); init sempre iniciar netd; copiar scripts do runtime do initramfs para o overlay (sem regravar linux.sqfs); sgo-android cria/remove /root/.rhos-net/pause.
  3. Ãudio: rodar `alsactl init` (configs L4T tegra-rt565x jÃ¡ no rootfs) no boot.
  4. Bluetooth no Linux (kernel Lineage sem H4/VHCI) e Joy-Con soltos sem dump.
  5. Ver resultado do teste do usuÃ¡rio com o cartÃ£o corrigido.

## Testado
PC: pacotes 70/70, VM 9/9, UI em emulaÃ§Ã£o (capturas em `C:\SGO_Work\shots\rhos`), QR Steam real gerado (build x64 do mesmo cÃ³digo), imagens Android Ã­ntegras.
NÃ£o testado no Switch: tudo da 1.0.

## Regras
Acervo do Drive Ã© somente leitura. Bash por arquivo de script. NAND/eMMC e overclock acima dos limites Nintendo: proibidos.

