# RhOS 2.6.0 — Steam completa e jogos sem tela preta — 19/11/2026 (pacote em release\RhOS_2.6)

| Pedido do teste 9 | O que mudou | Teste |
|---|---|---|
| Buscar jogo na Steam | X abre o teclado, filtra pelo nome; B mostra todos; − atualiza a biblioteca | test_ui_steam (shots/steam26) |
| Página de cada jogo | arte grande, desenvolvedor, data, gêneros, descrição da loja Steam em português, controle, análises, Metacritic, espaço necessário | test_steam_flow + telas |
| Motivo de parar o download e retomar | "Parado em 63%: sem espaço no cartão" (também: conexão caiu, conta sem acesso, login expirado, sem internet); Retomar continua de onde parou; download cortado por desligamento continua sozinho com internet | test_steam_flow 18/18, test_ui_steam 7/7 |
| Barra não some com pausa | Pausar/Retomar na página; a barra e o % ficam no tile e na página (Pausado / Parado) | telas s05–s07 |
| Jogo com tela preta | tela de carregamento com a arte do jogo (na 1ª vez avisa que o Proton prepara o jogo por alguns minutos); quando o jogo fecha, aparece o motivo (ex.: falta uma DLL, travou no emulador); log em rhos/logs/steam-ultimo-jogo.log | telas carregando + s08 |
| HOME no Android | HOME fecha o app da Loja e volta ao RhOS (POWER + VOL− continua funcionando) | só no Switch |
| Vulkan em janela pequena | vkcube abre em 1280x720 | — |
| OpenGL/Vulkan lentos | o driver NVIDIA falha ao iniciar; agora o RhOS grava o motivo exato (rhos/logs/xorg-nvidia-diagnostico.txt) para corrigir | só no Switch |

---

# RhOS 2.5.0 — Loja nativa (Parte 2: loja + instalação silenciosa) — 19/11/2026

A aba **Android** virou **Loja**, desenhada pelo próprio RhOS como a aba Steam. A Parte 1 (2.4.0) não mudou: mesmo runtime (`linux.sqfs` idêntico), mesma Steam, mesmo vídeo. Cópia dos arquivos de boot da 2.4.0: `release\_interno_240`.

| O que | Como funciona | Teste que prova |
|---|---|---|
| Aba Loja | Seus apps (ícone e nome do Google Play), **Buscar apps** (teclado da tela; X também busca), resultados com ícone, preço, nota, downloads e tamanho, detalhes do app, Instalar → progresso no tile → "Instalado" → Abrir / Desinstalar | `tests/test_ui_loja.sh` 6/6 + 10 telas (`shots/loja`) |
| Conta Google | Uma vez: **Entrar com Google** abre só a tela de login do Google (dentro da Play Store, modo nativo, HOME volta). Depois disso a Loja fala direto com o Google Play usando essa conta e o ID do próprio aparelho, sem spoof | `test_play.sh` 27/27 (estado da conta: ok, sem-conta, sem-internet, recusado) |
| Download | `play-cli` (runtime): busca, ícones 256 px, detalhes, download base + splits com SHA-256 e progresso, nome guardado para a lista | `test_play.sh` |
| Instalação silenciosa | `sgo-android --install`: o Android liga por trás da animação de carregamento do RhOS, instala com `pm install-multiple -r -i com.android.vending` (a Play Store fica como instaladora, para atualizar depois), espera o Android gravar a lista de pacotes (12 s) e volta ao RhOS sozinho. Remoção: `pm uninstall`. Resultado por app em `.rhos-play/result/` | `tests/test_store_queue.sh` 14/14 (pm falso: base antes dos splits, falha legível, nomes inválidos nunca chegam ao pm, nada fica para trás) |
| Ao abrir um app | A fila também roda em toda abertura do Android: um app baixado e ainda não instalado é instalado antes de abrir | mesmo teste |

**Só dá para confirmar no Switch:** se o Google aceita o token da conta lida do Android (o login novo que o Google quebrou em set/2026 não é usado); o tempo da instalação silenciosa (o Android liga do zero, ~30–60 s com a animação do RhOS).
**Ainda não feito (próxima etapa):** Android ligado junto com o console e congelado (apps instantâneos), rede própria ligada por padrão, apps pagos (hoje: só gratuitos).

Testes: PC VM 10/10 · bthci 4/4 · relógio 5/5 · QR 5/5 · pacotes 70/70 · contêiner 21/21 · capas 3/3 · download Steam 5/5 · loja 27/27 · fila 14/14 · telas Loja 6/6 · 0 avisos. Root: loop 8/8 · compat 7/7 · vtshim · pivot · .NET 7/7 · vídeo 12/12 · rede Android 10/10.

---

# RhOS 2.4.0 — Parte 1 (base estável + Steam + vídeo) e Parte 2 (fundações, desligada) — 19/11/2026

Pacote único: `C:\SGO_Work\release\RhOS_2.0` (35 arquivos, SHA-256 conferido). Cópia interna da Parte 1: `release\_interno_parte1` (não é entrega).
Logs analisados: `C:\SGO_Work\logs_teste8` (cartão RHOS, 2.2.0) + volume de dados lido só para leitura (`scripts/91_read_volume8.sh`).

## Parte 1 — causa, evidência, correção e teste de cada falha

| Falha relatada | Evidência (log) | Causa real | Correção | Teste que prova |
|---|---|---|---|---|
| Steam não funciona (biblioteca não carrega) | `linux-session.log`: `GC heap initialization failed with error 0x8007000E` / `Failed to create CoreCLR` (11 vezes, rc=137). Já aparecia na 2.0.3 (`logs_teste6`) e sumia ao reiniciar | O .NET do DepotDownloader reserva de uma vez uma faixa enorme de endereços para o coletor de memória; o kernel 4.9 do Switch tem espaço de 39 bits (512 GB) e, conforme a disposição aleatória da memória (ASLR), não sobra buraco desse tamanho → morre antes de abrir. Intermitente, por isso "funcionava" na 2.1.0 | `runtime/.../dotnet_env`: reserva de 32 GB + limite de heap 1,5 GB, só para o DepotDownloader (jogos não herdam). `steam-cli`: repete até 3× se o .NET não iniciar; uma biblioteca/login por vez (trava), sem pilha de processos | `tests/test_steam_gc.sh` 7/7 (maior reserva medida com o ajuste: ≤ 64 GB; repetição com DepotDownloader falso que falha 2× e funciona na 3ª; trava serializa dois pedidos) |
| OpenGL (glxgears) e Vulkan (vkcube) não abrem | `.sgo-xorg-l4t327.log` e `.sgo-xorg.log`: `(EE) no screens found`. O Xorg real do runtime, rodado no PC, mostra a linha escondida: `Failed to load nvidia_drv.so: libnvidia-rmapi-tegra.so.32.7.4: cannot open shared object file` | **Nunca funcionou em nenhuma versão** (2.0.1: erro de console; 2.0.2+: este). `/etc/ld.so.conf.d/nvidia-tegra.conf` apontava para `/usr/lib/tegra`, que não existe: o carregador nunca achou as bibliotecas NVIDIA (nem a 32.7 da 2.2.0 nem a reserva 32.3.1) | Runtime volta ao **2.1.0** (L4T 32.3.1, o par conhecido do kernel switchroot/Lineage; a 32.7 da 2.2.0 sai) + conf com `/usr/lib/aarch64-linux-gnu/tegra` e `tegra-egl` + `ldconfig`. `x11-app` novo: tenta NVIDIA; se não abrir a tela, cai para **fbdev + Mesa** (OpenGL llvmpipe, Vulkan lavapipe) — o app abre de qualquer jeito; erros do Xorg vão para `linux-session.log` e os logs completos para `rhos/logs/xorg-nvidia.log` / `xorg-fbdev.log`; nunca trava (10 s + KILL) | `tests/test_x11.sh` 12/12: `nvidia_drv.so` sem bibliotecas ausentes, módulo NVIDIA 32.3.1 carrega no Xorg real; cadeia NVIDIA→fbdev devolve 70 em ~1 s sem sobrar Xorg; **glxgears renderiza (llvmpipe, ~100 FPS emulado) e vkcube desenha 30 quadros (lavapipe)** com o ambiente exato do modo reserva |
| (achado nos testes) Mesa recusava GLX | `Xlib is not thread-safe ... couldn't find RGB GLX visual` | libX11 do L4T não liga o modo multithread sozinha | `src/xthreads.c` (pré-carregado só no modo reserva) chama `XInitThreads()` | mesmo `test_x11.sh` |
| Bluetooth "regrediu" | `bluetooth-hci.log` 2.1.0: `reset após o patch falhou (nenhuma velocidade respondeu)` em todas as variantes; 2.2.0 igual | Não é regressão: nunca respondeu neste kernel (Parte 3) | Desligado nesta versão (não segura a UART nem fica tentando); tela mostra "Em desenvolvimento". `rhos/bluetooth-teste` no cartão liga o modo experimental | VM 10/10, bthci 4/4 |
| Play Store "ainda abre o Android" | `android.log`: Android sobe e sai com código 0 | Esperado: a Play Store é um app Android; loja própria é a Parte 2 | Ver Parte 2 | — |
| Steam oficial (2.2.0) | — | Parte 4 | Sai junto com o runtime 2.2.0 (cliente oficial não está no runtime; o botão − não aparece) | — |

Download da Steam (pendência antiga "lento/parado"): nunca houve log de download no console. Testado de verdade no PC: DepotDownloader 3.4.0 baixa um app público (66 MB em 4 s) e o leitor de progresso do `steam-cli` vê 0→100% (`tests/test_steam_download.sh` 5/5).

## Parte 2 — o que ficou pronto (desligado no pacote, não afeta a Parte 1)
- **Rede própria do Android** (`rhos/android-rede-propria` no cartão liga): Android em namespace de rede próprio, par veth (`eth0` no Android, `rhos-and0` = 10.77.0.1 no RhOS, netlink em `src/sgo_android_bg.h`), DHCP + DNS (`dnsmasq`) e NAT (`iptables` legado — o kernel não tem nftables) pela conexão do RhOS (`runtime/.../android-net run`). O Wi-Fi fica com o RhOS; o Wi-Fi do Android é desligado. A build tem `android.hardware.ethernet.xml`. Teste real no kernel do PC: `tests/test_android_bg.sh` 10/10 (veth, DHCP 10.77.0.2, NAT visto do "Wi-Fi", fim da sessão mata o dnsmasq, limpeza).
- **Congelamento (cgroup freezer v1)**: código pronto em `sgo_android_bg.h`; o kernel do PC não monta o freezer v1 → **sem prova**; não integrado (falta a troca segura de tela SurfaceFlinger↔fbdev).
- **Loja nativa — backend** (`rhos/loja-teste` liga): `runtime/.../play-cli` usa a conta que o usuário entrou UMA vez na Play Store do contêiner e o próprio ID (GSF) do contêiner — sem spoof e sem o login EmbeddedSetup (quebrado em set/2026). Busca, detalhes, aquisição de app grátis, entrega base+splits, download com SHA-256 e progresso. `sgo-android` copia conta/ID/propriedades só para a RAM e roda um autoteste ao sair do Android → `rhos/logs/loja.log`. Teste contra servidor falso com o mesmo protocolo: `tests/test_play.sh` 16/16. **Não provado contra o Google** (precisa da conta no console).
- **Onde parou**: aba "Loja" na interface (busca/capas/detalhes/Instalar), instalação silenciosa no Android (`pm install-create/write/commit` dos APKs pendentes), Android ligado no boot congelado e a troca de tela RhOS↔Android sem a tela do Android.

## Testes desta entrega
PC: VM 10/10 · bthci 4/4 · relógio 5/5 · QR 5/5 · pacotes 70/70 · contêiner Android 21/21 · capas 3/3 · download Steam real 5/5 · loja 16/16 · 22 telas · 0 avisos de compilação. Root: loop 8/8 · compat 7/7 (squashfs gzip) · vtshim ok · pivot ok · Steam .NET 7/7 · vídeo 12/12 · rede do Android 10/10.

Fontes da pesquisa: [quebra do EmbeddedSetup (set/2026)](https://github.com/edwardkraaka/communitytools-pro/issues/11), [googleplay.proto (Debian)](https://sources.debian.org/src/googleplay-api/0.4.4%2Bgit20200310-3/googleplay.proto), [gplayapi-go gpproto](https://pkg.go.dev/github.com/Juby210/gplayapi-go/gpproto).

---

# RhOS 2.0.1 — correções do teste de 18/11 (vídeos 06.05 e 06.08 + rhos/logs)

| Problema visto | Causa encontrada | Correção |
|---|---|---|
| Steam nunca mostra o QR ("Gerando o QR code...") | Relógio do console em **07/03/2000** (o kernel lê o relógio Tegra, que zera ao desligar): a conexão segura com a Steam recusa os certificados. Wi-Fi estava conectado. | Hora ajustada pela internet ao conectar o Wi-Fi (`clock-sync`, cabeçalho Date via HTTP) e antes de cada ação da Steam; o RhOS guarda o ajuste em relação ao relógio com bateria (só leitura — o relógio do Horizon nunca é alterado) e restaura no boot. Data mínima = data deste build. Fuso de Brasília na interface e nos apps. Mensagem clara se faltar internet. |
| Play Store / Android: "Encerrou com código 129" | O init do Android pede reinício; as linhas com o motivo foram cortadas pelo limite de mensagens do kernel ("25 output lines suppressed"). Suspeito principal: `apexd-bootstrap` (reinicia se falhar) sem `/dev/loop-control` e `/dev/block/loopN` no contêiner. | Nós de loop/device-mapper/binder/ashmem criados antes do Android iniciar; limite de mensagens desligado enquanto o Android roda; log só da execução atual, sem o ruído do SELinux, e motivo do reinício (boot.reason) gravado em `rhos/logs/android.log`. |
| Wi-Fi "parece que desconectou" | Ao abrir o Android, o RhOS parava o Wi-Fi para entregá-lo ao Android — que falhava em seguida. | O Wi-Fi só é entregue quando o Wi-Fi do próprio Android começa a subir. |
| ZL/ZR, − e + "não funcionam" | ZL/ZR eram tratados como L/R; o app de teste não tinha esses botões; nos jogos cada Joy-Con encaixado é meio controle. | ZL, ZR, captura, L3 e R3 viram botões próprios; app de teste com todos os botões; `sgo-padd` junta os dois Joy-Cons num controle único padrão Xbox durante os jogos (gatilhos analógicos, −=Back, +=Start, HOME=Guide). |
| Bluetooth não sobe ("reset após o patch falhou") | Depois do firmware o controlador não respondeu ao reset a 115200. | Registra o que o chip envia após o patch e testa 115200/3M/921600/2M/1,5M/460800 em 4 rodadas. |
| (revisão) linha de log dentro do `status.txt` | O kernel do LineageOS não tem console (`tty0`): o init começava sem saída padrão e as mensagens caíam no primeiro arquivo aberto. | Saída do init vai para o log do kernel (`rhos/logs/kernel.log`). |
| (revisão) busca Bluetooth contada pelo relógio | Com o relógio saltando de 2000 para 2026, a busca terminaria na hora. | Contada por ciclos. |
| Boot lento com texto do kernel na tela | `loglevel=6` imprimia tudo no console | `loglevel=3 audit=0` (o log completo continua salvo). |

Testes no PC: boot em VM 9/9 · montagem real (root) 8/8 · compatibilidade de kernel 7/7 (12.017 CRCs) · Bluetooth simulado 4/4 · relógio 5/5 + cabeçalho Date real · QR 5/5 · pacotes 70/70 · 22 telas · compilação sem avisos. Instalado no cartão: `switchroot/rhos/initramfs` e `boot.scr` (SHA-256 conferido); volume de dados mantido.

---

# RhOS 2.0 — Novidades (18/11/2026)

Instalação limpa feita no microSD (rótulo RHOS): tudo apagado, exceto os 27 pedaços do volume (`rhos/vol/volNNN.img`, 4 GiB − 4 MiB cada, reaproveitados); pacote 2.0 gravado e **34/34 arquivos conferidos por SHA-256 no próprio cartão**; marcador `rhos/vol/.format` recriado (o RhOS formata o ext4 de novo na 1ª inicialização, apagando os dados antigos); 6,65 GB livres no FAT32; `RhOS.ini` com `ram_oc=1600000`; `hekate_ipl.ini` com `bootwait=3`.

---

## 1. Correções de bugs

### 1.1 Causa real de "nada funciona" na 1.0.1: runtime Linux em squashfs **xz**
- **O que estava errado:** o `linux.sqfs` (e o mkfs do volume, que vem dele) era comprimido com xz. O kernel oficial do LineageOS só tem `CONFIG_SQUASHFS_ZLIB` (gzip). O `kernel.log` do seu teste mostra duas vezes `SQUASHFS error: Filesystem uses "xz" compression. This is not supported`.
- **Efeito para você:** a aba Steam dizia "Runtime Linux ausente" (visto no vídeo, 0:49–0:55), não havia Wi-Fi (o serviço de rede mora no runtime), o volume ext4 não foi criado ("dados ficam em memória", `storage=volatil` no `status.txt`), apps Linux não abriam.
- **Correção:** `tools/mkruntime.sh` gera o runtime com `-comp gzip -b 128K -no-xattrs` (blocos menores porque o kernel tem um único descompressor). Imagem nova: 1,57 GB.
- **Teste:** `tests/test_kernel_compat.sh` falha se qualquer squashfs não for gzip; `tests/test_loop_mount.sh` monta um runtime gzip pelo código real do init (8/8).

### 1.2 Android encerrava com código 129
- **O que estava errado:** o init do Android abortava com `SELinux: Could not load policy: No such file or directory` (kernel.log, 27,6 s). O 1º estágio do Android (que o RhOS substitui) é quem monta o `selinuxfs` em `/sys/fs/selinux`; o RhOS não montava. O "reboot" fatal dentro do contêiner aparece como código 129.
- **Correção (`src/sgo_android.c`):** monta o `selinuxfs` no contêiner; a política carrega em modo permissivo (`androidboot.selinux=permissive`, build userdebug — confirmado em `ro.build.type`). Também ganhou um **fstab próprio do contêiner**: o fstab do LineageOS manda montar `/data`/`/cache` da eMMC; no contêiner isso falharia e o Android reiniciaria para o recovery. Conferi no código-fonte do AOSP (`fs_mgr_mount_all`) que entradas `first_stage_mount` já montadas são puladas antes de qualquer espera — é o que o fstab novo usa. Sem zram do Android (o RhOS já tem).
- **Mais:** se o Android não chegar à tela inicial, as mensagens do init do Android no log do kernel são anexadas a `rhos/logs/android.log`.
- **Teste:** `test_kernel_compat.sh` confere selinuxfs e que o fstab não cita eMMC/SD/zram. Execução real só no Switch.

### 1.3 Volume ext4 seria criado com recursos que o kernel 4.9 não monta
- O `mkfs.ext4` do Ubuntu 24.04 (e2fsprogs 1.47) conhece `orphan_file`, `large_dir`, `casefold`, `fast_commit`… que o kernel 4.9 não suporta. Agora o init desliga todos explicitamente, usa journal de 128 MiB (em vez de 512 MiB gravados na 1ª inicialização), 1 inode a cada 32 KiB e `nodiscard`.
- **Bug encontrado pelos testes durante esta rodada:** journal fixo de 128 MiB falha em volume pequeno ("Total journal size too big"). Corrigido: 128 MiB só em volumes ≥ 8 GiB. O teste de loop pegou isso (4 falhas → 8/8).
- **Teste:** `test_kernel_compat.sh` cria o ext4 com o `mkfs.ext4` do próprio runtime e as opções exatas do init e confere cada recurso contra a lista do 4.9.

### 1.4 GPU aparecia como "driver não carregado"
- O nvgpu só registra o devfreq (onde se aplica o limite de clock) quando a GPU liga pela 1ª vez. O init agora abre `/dev/nvhost-ctrl-gpu` logo após carregar os módulos (liga a GPU, carrega o firmware gm20b) e aplica na hora o limite portátil de 460,8 MHz (dock: 768). Antes, o limite só valeria depois que um jogo abrisse a GPU. A tela Sistema mostra o estado real.

### 1.5 Wi-Fi nunca era iniciado sem `rhos/wifi.conf`
- O serviço de rede só subia com esse arquivo no cartão (e, na 1.0.1, nem subia por causa do 1.1). Agora sobe sempre, supervisionado (reinicia se cair). Se `wlan0` não aparecer em 8 s o init recarrega o `brcmfmac` uma vez e registra o resultado.

### 1.6 Botões de volume navegavam em vez de mudar o volume
- `src/sgo_input.c` mapeava VOL+/VOL− para cima/baixo. Agora são teclas de volume (ver 5.3).

### 1.7 Outros
- Versão errada na tela (aparecia "RhOS 1.0.0" no vídeo): tudo em 2.0.0.
- Módulos `cx231xx`/`em28xx`/`ozwpan` (TV/USB WPAN) só falhavam e atrasavam o boot: pulados.
- Logs: além de boot/kernel/android/linux-session, agora `wifi.log`, `bluetooth.log`, `bluetooth-hci.log`, `steam-jogos.log` e `hardware.txt` (módulos, placas de som, swap, memória, PSI, GPU, volume, entrada, rede, bluetooth), salvos aos 40 s e a cada 5 min (um desligamento forçado mantém uma cópia recente).
- Após o Android (mesma rede do RhOS), o netd remove regras de roteamento/firewall que o Android deixa (senão o Wi-Fi do RhOS ficaria sem rota).
- Arquivos de controle (`android-active`, `pause` do Wi-Fi) são limpos pela interface mesmo se o app morrer.

## 2. Performance

### 2.1 Kernel e módulos
- **Análise da `lineage.config`:** HZ=1000, PREEMPT, schedutil, PSI, KSM, THP, zram (lz4), cgroups. Faltam: BT HCIUART H4/BCM, HCIVHCI, BINFMT_MISC, squashfs xz/lz4.
- **Kernel próprio avaliado:** configurei a árvore com a `lineage.config` exata (mudando só LOCALVERSION e dois módulos) e compilei. **Prova de compatibilidade: 351 módulos do vendor, 12.017 CRCs de símbolos comparados, 0 diferentes; vermagic idêntico** (`scripts/88_crc_verify.sh`).
- **Decisão:** manter o **Image oficial** (o que já iniciou no seu Switch) e adicionar só dois módulos compilados dessas fontes: `hci_vhci.ko` (Bluetooth) e `binfmt_misc.ko` (programas x86 rodam pelo Box64 de forma transparente). Opções embutidas (squashfs lz4, HCIUART) exigiriam trocar o Image — risco de boot sem ganho que justifique, já que o gzip resolve.
- **E/S do cartão:** escalonador `deadline` no mmcblk0 (o CFQ fica ocioso esperando em flash), read-ahead 512 KB no cartão e no volume, **loops com E/S direta** (`LOOP_SET_DIRECT_IO`): o FAT32 e o ext4 deixam de guardar a mesma informação duas vezes na RAM. ext4 com `commit=30,noinit_itable` (sem centenas de MB de gravação em segundo plano após a 1ª inicialização).
- **Memória:** ZRAM metade da RAM (lz4, 4 fluxos); swapfile reduzido de 2 GB para 1 GB e prioridade mínima (fica sobre ext4/loop/FAT32: lento e arriscado sob pressão); KSM menos agressivo (100 páginas/s); schedutil sobe rápido (0,5 ms) e desce devagar (20 ms); oomd protege os serviços do RhOS.
- **Limites:** CPU 1020 MHz, GPU 460,8/768 MHz, RAM 1600 MHz — nada acima da Nintendo.

### 2.2 Drivers
- GPU: ligada no boot e limite aplicado já na inicialização (1.4). Áudio: mixer do codec real configurado (5.2). Wi-Fi: `power_save off` quando ligado (menos latência). BT: UART a 3 Mbaud.

### 2.3 Proton / Wine / Box64 / FEX / DXVK (`steam-cli`)
- **Perfis por jogo:** `rapido` (Box64 BIGBLOCK=2, CALLRET=1, STRONGMEM=0; FEX multiblock, TSO só no essencial) e `seguro` (memória forte, flags seguras). Antes, todo jogo rodava com STRONGMEM=1 (lento). Um jogo que fecha em menos de 20 s no `rapido` é repetido no `seguro` e o resultado fica guardado.
- **DXVK 1.10.3** (o 2.x exige Vulkan 1.3, que o driver do Tegra não tem): `dxvk.conf` com 1 quadro de latência, 3 threads de compilação de shaders, cache de estado no volume.
- **NVIDIA L4T:** cache de shaders persistente (1 GB) no volume, `__GL_THREADED_OPTIMIZATIONS`, vsync.
- **esync** com limite de 524.288 descritores (o 4.9 não tem futex_waitv, então fsync não é possível).
- Escolha automática do runner continua (Proton ARM → Proton x86 → Wine) e é lembrada por jogo.

### 2.4 Sistema e interface
- Sessões de apps: `udevadm trigger` só de input/som/hidraw (antes anunciava todos os dispositivos do console a cada jogo aberto).
- Interface: capas dos jogos geradas uma vez e guardadas em cache; máscaras de cantos em cache; transposição para o painel em blocos 64×16; sem redesenho quando nada muda (espera por entrada até 1 s); 1 quadro de latência no máximo (flip no vblank).
- Medido no PC (qemu, emulação, 22 telas + 2 sessões): 3,3 s no total, igual à 1.0 apesar do antisserrilhado e da arte procedural. Tempo por quadro no Switch: não medido (precisa do aparelho).

## 3. Gráficos — visual novo e original (linguagem "Linha")

Capturas em `C:\SGO_Work\shots\rhos` (r01…r22) e a folha `C:\SGO_Work\shots\folha_rhos.jpg`.
- **Base:** preto com um brilho turquesa suave no canto superior e azulado no inferior (com pontilhado para não formar faixas no OLED). Fonte Ubuntu Sans. Todas as formas com antisserrilhado.
- **Barra superior:** marca do RhOS (anel com ponto), abas em texto com **sublinhado turquesa que desliza** até a aba ativa; à direita relógio, Wi-Fi com intensidade, Bluetooth, bateria. Tocar no relógio abre o painel rápido.
- **Início (r01–r03):** um **palco** grande com a arte do jogo em foco (troca com fade) e o botão Jogar; quatro **atalhos em vidro** (Biblioteca, Android, Steam, Configurações); **prateleira** com sua biblioteca embaixo. Nada de fileira de cartões + botões redondos.
- **Capas procedurais:** cada jogo/app ganha arte própria (gradiente + formas geométricas suaves + iniciais ou ícone), sempre a mesma para o mesmo jogo.
- **Biblioteca, Android, Steam (r04–r09):** grade de 6 colunas, nome sempre visível, foco com leve ampliação, brilho e anel; selos (Instalar, Instalado, % de download com barra).
- **Sistema (r10):** cartões de informação com ícones e barras (memória, armazenamento).
- **Configurações (r11–r16):** categorias à esquerda, detalhes à direita, chaves liga/desliga, controles deslizantes.
- **Teclado na tela (r13), painel rápido (r17–r18), indicador de volume (r19), Energia (r20), login Steam por QR (r22), Liberar Play Store (r06).**
- **Ícones** desenhados por linhas com traço uniforme (casa, grade, Android, controle, chip, engrenagem, energia, Wi-Fi, Bluetooth, alto-falante, fone, cadeado...).
- **Animações:** abertura (anel se desenha, ponto orbita, nome sobe com fade), suspender (a imagem fecha numa linha e um ponto turquesa some), acordar (o inverso), fade de página, deslize do sublinhado, entrada do painel rápido. "Animações" pode ser desligado em Tela.

## 4. Sons (todos originais, gerados por código ao iniciar, volume moderado)

| Som | Quando toca |
|---|---|
| Navegar (tique de vidro, 35 ms) | mover o foco |
| Confirmar (quinta ascendente, 190 ms) | A / abrir menu |
| Voltar (quarta descendente, 150 ms) | B / fechar |
| Abrir (sopro + tríade, 420 ms) | abrir jogo, app ou Android |
| Aba (sopro curto, 70 ms) | L/R, HOME, atalhos |
| Erro (dois toques graves, 220 ms) | falha |
| Inicialização (arpejo com cauda, 1,6 s) | abertura do RhOS |
| Suspender / Acordar (600 / 450 ms) | POWER |
| Clique de volume (25 ms) | cada passo de VOL+/VOL− |
| Ligar / Desligar (120 ms) | chaves de Wi-Fi, Bluetooth, sons, animações |

Tocados por uma thread com PCM ALSA direto (períodos de 5,3 ms); se o áudio estiver ocupado ou ausente, o som é ignorado sem travar nada. Configurações → Som: ligar/desligar e volume dos sons da interface.

## 5. Funcionalidades novas

### 5.1 Wi-Fi completo
Configurações → Wi-Fi: liga/desliga, rede atual com IP, **procurar redes**, lista com intensidade, cadeado e "Salva"; rede protegida abre o **teclado na tela** (direcional e toque; minúsculas/maiúsculas/símbolos; X apaga; Y maiúsculas; + confirma; ícone para mostrar a senha); redes salvas conectam direto; **X esquece**. Senhas WPA2 e WPA3 (SAE).

### 5.2 Áudio (codec RT5640 do OLED)
O mixer do L4T (rt565x) não serve para o OLED. Extraí do vendor do LineageOS (`nvaudio_conf.xml`) os caminhos reais: ADMAIF1 → I2S1 → codec, alto-falante e fone. O init configura o codec via ioctls ALSA (sem depender do runtime), troca alto-falante/fone pelo conector e os jogos usam PulseAudio (console, TV na dock e fones Bluetooth).

### 5.3 Botões de volume
Serviço `sgo-audiod`: VOL+/VOL− mudam o volume em 15 passos (segurar repete), clique curto, **indicador animado na tela** (ícone de mudo no zero, de fone com fone ligado), nível salvo entre reinicializações. Funciona também com jogo/app aberto (sem o indicador). No Android, o Android cuida. POWER + VOL− (sair do Android) e VOL− no boot (Hekate) continuam funcionando.

### 5.4 Bluetooth no Linux do RhOS
`sgo-bthci` liga o BCM4356 (rfkill, reset, firmware `BCM4356A3.hcd`, 3 Mbaud, endereço próprio estável) e o conecta ao Bluetooth do kernel pelo `/dev/vhci` (módulo compatível, 1.x). O serviço `btd` roda o BlueZ com agente sem PIN; **ao procurar, controles em modo de pareamento são pareados, confiados e conectados sozinhos** (Joy-Con: segure o botão de sincronização — sem dump do Hekate). `joycond` junta Joy-Con L+R. Configurações → Bluetooth: liga/desliga, procurar, lista (controles, fones, teclados), A para parear/conectar/desconectar, X para esquecer. Fones recebem o áudio dos jogos pelo PulseAudio.

### 5.5 Painel rápido (Y, + ou toque no relógio)
Wi-Fi e Bluetooth (liga/desliga e o que está conectado), volume, brilho, bateria, data/hora, Suspender e Energia.

### 5.6 Scripts do runtime atualizáveis
Os scripts e configurações do runtime vão no initramfs e são copiados sobre o runtime a cada boot: correções no netd/btd/steam-cli não exigem regravar o squashfs de 1,5 GB.

## 6. Resultado dos testes (todos no PC)

| Teste | Resultado |
|---|---|
| `test_kernel_compat.sh` (novo): squashfs gzip, ext4 compatível com 4.9, CRCs/vermagic dos módulos, fstab/selinuxfs do Android | 7/7 |
| CRCs: 351 módulos do vendor contra o build da `lineage.config` | 12.017 iguais, 0 diferentes |
| `test_loop_mount.sh` (kernel real, root): FAT32 + pedaços + device-mapper + mkfs + runtime + vendor + 2ª inicialização | 8/8 (pegou e corrigimos o bug do journal) |
| `test_boot_vm.sh`: initramfs 2.0 como PID 1 em VM, instalação de pacotes, desligamento limpo, recuperação | 9/9 |
| `test_bthci.sh` (novo): ponte BT contra controlador falso (sequência HCI, 6 blocos de firmware, baud, endereço persistente, falta de vhci tratada) | 4/4 |
| `test_ui_rhos.sh`: 22 telas da nova interface | 22 capturas revisadas uma a uma |
| `test_pkg.sh` | 70/70 |
| `test_qr.sh` | 5/5 |
| SHA-256 no cartão | 34/34 |

## 7. O que não dá para verificar sem o Switch — teste nesta ordem

1. **Ligar:** o Hekate mostra o RhOS por 3 s (VOL− abre o menu). A 1ª inicialização demora ~30–60 s (cria o ext4); a abertura com som aparece depois.
2. **Som:** a abertura deve tocar; navegue e ouça os cliques. Aperte VOL+/VOL−: indicador à direita e volume mudando. Ligue um fone: o som passa para ele.
3. **Sistema:** Armazenamento deve mostrar ~100 GB "volume ext4"; GPU "portátil, limite 460.8 MHz".
4. **Wi-Fi:** Configurações → Wi-Fi → sua rede → senha → deve aparecer "Conectado" com IP.
5. **Steam:** Mostrar QR code → escanear com o app → biblioteca. Instale um jogo pequeno e jogue.
6. **Android:** Android → Android completo. Deve aparecer a tela do LineageOS (1ª vez demora alguns minutos). Para voltar: POWER + VOL− por 2 s. Depois, Play Store / "Liberar Play Store".
7. **Bluetooth:** Configurações → Bluetooth → Procurar dispositivos e segure o botão de sincronização de um Joy-Con solto.
8. **Suspender:** toque curto no POWER; toque de novo para acordar.
9. **Painel rápido:** Y.
Se algo falhar: envie a pasta `rhos/logs` do cartão + vídeo.

## 8. Problemas conhecidos / limites honestos
- Android no contêiner: o SELinux e o fstab eram os bloqueios vistos no log; pode existir um próximo passo que só aparece no aparelho (o log agora traz as mensagens do init do Android).
- Wi-Fi: no log da 1.0.1 o `brcmfmac` registrou `brcmf_detach` logo após pedir o firmware; como o serviço de rede nunca rodou, não dá para saber se a interface `wlan0` existia. O init agora recarrega o driver uma vez se `wlan0` faltar e registra tudo.
- Bluetooth: a ponte segue a sequência da biblioteca Broadcom do LineageOS e passou no teste com controlador simulado, mas o chip real ainda não foi testado. Pareamento automático de controles só enquanto "Procurar" está ativo (30 s).
- Indicador de volume aparece só na interface do RhOS (dentro de jogos o volume muda, sem indicador).
- Jogos D3D12 não funcionam (exigem Vulkan 1.3); jogos Windows pesados e recentes podem rodar mal no Tegra X1.
- Atualização do núcleo (kernel/init/interface) pela internet ainda não existe (sem canal publicado).
