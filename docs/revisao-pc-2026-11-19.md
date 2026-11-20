# Revisão no PC local (19/11/2026): dependências, builds e bugs

Primeira sessão no PC do dono depois da junção (`legado/` = RhOS 2.6.0 do PC, branch `importa/rhos-2.5.0`).
Pedido: baixar tudo o que faltava, compilar e revisar a fundo o projeto antes da migração para Rust.
Tudo o que está aqui foi **rodado** no PC (WSL Ubuntu 24.04, 12 núcleos). O que só o aparelho responde
continua ❓.

## 1. O que rodou

| Item | Resultado |
|---|---|
| Fontes do manifesto (`tools/fetch-sources.sh --track B` e `--track A2`) | ✅ todas no commit fixado (7,8 GB em `~/rhos-sources`), depois da correção do `ge-proton` (seção 2) |
| Firmware da trilha B (`firmware/rhos-firmware-b.sh` + `--verificar`) | ✅ 21 arquivos, todos os SHA-256 conferem |
| Camadas do Proton (`rhos-proton-camadas baixar`, `baixar-proton-a57`, `baixar-ge`) | ✅ hashes conferem; `aplicar`/`estado`/`restaurar` testados no Proton A57 **real** (DXVK-Sarek, VKD3D 2.3.1, correção de vértices) |
| Cliente Steam 1776387948 (`rhos-steam-cliente instalar`) | ✅ 35 pacotes do CDN oficial conferidos; a extração tinha 3 bugs (seção 2) |
| Imagem Android (`rhos-waydroid-imagem instalar`) | ✅ LineageOS 20 GAPPS (system 2026-09-27, vendor MAINLINE 2026-10-22), SHA-256 do canal conferido |
| BSP NVIDIA r32.7.6 e Android NDK r27d | ✅ baixados; hash registrado no manifesto (pendências 2.4 e 2.5 destravadas) |
| Testes do repositório | ✅ 14/14 shell, 28 + 15 cargo, 33/33 .NET (o .NET 8 faltava no PC, não é bug do projeto) |
| Kernel linux-nx 7.4 (`kernel/build-nx.sh`) | ✅ `Image` + `tegra210b01-fric.dtb` + módulos (15 min) |
| Mesa 26.2.6 NVK (`graphics/mesa/build-mesa-nx.sh`) | ✅ 5 binários arm64, 0 instruções LSE sem guarda (o A57 daria SIGILL) |
| Logs do teste da 2.5.0 no cartão (`D:\rhos\logs`) | copiados para `C:\SGO_Work\logs_teste10`: o driver NVIDIA no kernel Lineage segue sem abrir a tela (`Failed to initialize the NVIDIA graphics device`); jogos fecham com rc=252. Reforça a trilha B. |

## 2. Bugs encontrados e corrigidos (branch `pc/revalidacao`, um commit cada)

| # | Onde | Bug | Como apareceu |
|---|---|---|---|
| 1 | Git (194 arquivos) | scripts com shebang sem permissão de execução (`kernel/build-nx.sh`, todo o `legado/`) | `Permission denied` ao rodar o build |
| 2 | `manifest/components.yaml` | `ge-proton` fixado no SHA do **objeto da tag anotada**, não no commit: o fetch parava e a A2 não era baixada | `fetch-sources` real |
| 3 | `services/steam-services` | biblioteca pedia o PICS **sem o token de acesso de cada licença** (a Steam não devolve a maioria dos pacotes assim) e num pedido único (lição da 2.0.3: só em lotes fica rápido) | leitura do código × DepotDownloader |
| 4 | `android/waydroid/rhos-waydroid-gpu` | o Waydroid só aplica `[properties]` no `init`/`upgrade`: gralloc/EGL/Vulkan do nouveau **nunca chegavam ao Android** | leitura do código do Waydroid 1.6.3 |
| 5 | `services/runtime-manager` | o freezer escrevia na `rhos-android.slice`, mas o LXC põe o Android em `lxc.payload.waydroid`: **congelar não fazia nada**, o estado era sempre "parado" | leitura do código do Waydroid/LXC |
| 6 | `services/steam-runtime/rhos-steam-cliente` | zips da Valve usam `\` como separador e modo 0666 (MS-DOS): arquivos `steamrtarm64\libs\…` no disco, **nada executável e tudo gravável por outros** | instalação real dos 35 pacotes |
| 7 | `kernel/patches/nx/0002` (novo) | no Mariko o linux-nx deixa o **Joy-Con direito do trilho desligado** (UART-B como console); o V1 e o kernel Lineage usam os dois | DTB compilado |
| 8 | `kernel/build-nx.sh` | a aplicação "idempotente" dos patches quebra com dois patches no fim do mesmo arquivo | rebuild com o 0002 |
| 9 | `kernel/rhos-nx.config` | sem EROFS: o composefs da imagem bootc ficaria desligado à toa (só o 4.9 não tem) | conferência da config |
| 10 | `graphics/mesa/build-mesa-nx.sh` | instalava em `/usr/lib` com `libEGL.so.1` própria: no Fedora (lib64 + libglvnd) não carregaria ou colidiria; mudar opções não reconfigurava; faltava `llvm` nos requisitos | build real |
| 11 | `tools/collect-logs.sh` | não coletava o EMC da trilha B, os Joy-Con nem o cgroup real do Android | revisão |

### Segunda rodada (20/11/2026): revisão pensando no 1º boot de verdade

| # | Onde | Bug | Correção |
|---|---|---|---|
| 12 | `tools/oc-validate.sh` | reprovava degrau por erro **antigo** do dmesg (últimas 50 linhas) e o dmesg sem permissão derrubava o script (pipefail) | só as linhas novas do degrau; 3 testes novos |
| 13 | `rhos-steam` | qualquer recusa de logon (até `TryAnotherCM`) **apagava a sessão**; timeout virava stack trace; `.tmp` antigo 0644 podia expor o token | só apaga com token inválido; saída 5 = tentar de novo; 8 testes |
| 14 | `rhos-proton-camadas` | a correção de vértices **nunca era desfeita** (ficava para todos os jogos) | volta o original quando o jogo não pede |
| 15 | imagem imutável | camadas do Proton em `/usr` (só leitura) e ~3 GB de imagem Android em `/etc` (copiados a cada `bootc upgrade`) | tudo em `/var/lib/rhos`; `/etc/waydroid-extra` vira link |
| 16 | 1º boot | **sem Wi-Fi** (a UI ainda não tem a tela) | `rhos wifi-cartao` (Rust): `rhos/wifi.conf` na FAT → NetworkManager, e o arquivo é apagado |
| 17 | 1º boot | **ninguém instalava Steam, Proton e Android** (só por terminal) | `rhos preparar` (Rust) + serviço com nova tentativa; andamento na UI |
| 18 | `rhos-ui` | ação que falhava não aparecia na tela | faixa de aviso com a mensagem do comando |
| 19 | sessão | Steam e Waydroid (via `systemd-run --user`) **não achariam a tela** (sem `WAYLAND_DISPLAY`/`DISPLAY`) | `import-environment` na `rhos-sessao` |
| 20 | logs | a coleta não ia na imagem e exigia terminal | `rhos-coleta.timer`: 3 min após o boot, `.tar.gz` em `rhos/logs` na FAT, com o boot anterior |
| 22 | imagem | usuário `rhos` fora dos grupos `video`/`render`/`input`/`audio` (o `sysusers` não grava a filiação de grupos de `/usr/lib/group`) | linhas copiadas para `/etc/group` + `usermod`; o build confere |
| 23 | imagem | initramfs de **145 MB** (módulos genéricos do bootc) e depois 124 MB (todo o firmware NVIDIA de PC) | sem módulos (tudo da raiz é interno ao kernel), só firmware do Tegra; trava de 60 MB no build |
| 24 | PC de build | qemu-user 8.2 sem `openat2` (syscall 437): `bootc container lint` caía com ENOSYS | `tools/build-host/qemu-aarch64-novo.sh` (9.2.1 oficial); com ele o lint passa (12 verificações) |
| 25 | `rhos proton` (Rust) | no Proton real o `win32u.so` é 0444: a porta abria para escrita e falhava | grava ao lado e renomeia, mantendo o modo (achado com o Proton de verdade) |
| 21 | imagem | o pacote waydroid liga o contêiner no boot; cliente Steam (X11) sem Xwayland; `bootc container lint` caía sob qemu-user (ENOSYS) | contêiner desligado; Xwayland; lint tolerado só por ENOSYS |

### Terceira rodada (20/11/2026): o que o 1º boot no Switch mostrou

Fonte: cópia só leitura dos primeiros 18 GB da partição 2 (`p2-inicio.img`), lida com `debugfs -c` e,
depois de reaplicar o journal do ext4 numa cópia, com `journalctl --file`. A raiz já tinha crescido para
38 GB (`rhos-crescer` ✅). Dois boots no journal, os dois com relógio em 17/10/2026 (RTC do console ~1 mês
atrás; o chrony acerta com rede).

| Achado | Prova | Correção |
|---|---|---|
| ✅ Kernel, initramfs, ostree, fsck, nouveau (`Initialized nouveau 1.4.3`), tegra-drm, painel `panel-nx-dsi` (OLED SAM 0x2050) | journal | — |
| ✅ Ciclo de ordenação: `rhos-memory` × `tmp.mount` × `swap.target`; no boot 1 o systemd apagou o `tmp.mount` | `Job tmp.mount/start deleted to break ordering cycle`; `Failed to create /tmp/.X11-unix: Read-only file system` | `Before=sysinit.target`; sessão com `RequiresMountsFor=/tmp` |
| 🟡 Tela preta = cage saindo na hora (sem `/tmp` o wlroots não cria o socket do Xwayland) e o systemd desistindo depois de 5 tentativas | a entrada do cage não chegou ao disco (ver abaixo) | `rhos-cage`: 2 quedas rápidas → pixman + `-D`; `OnFailure=rhos-coleta` |
| ✅ Journal perdido depois de ~50 s | `SyncIntervalSec=5min`; o `.nmconnection` importado tem 0 bytes | 20 s; coleta aos 45 s/3/10 min; `sync` no `wifi-cartao` |
| ✅ Wi-Fi morto: `brcmf_c_download_blob: clmload failed (-52)` → `Firmware has halted or crashed` | journal (os 2 boots) | sem o `clm_blob` da Cypress (não serve para o firmware 7.35 do L4S) |
| ✅ BT sem patch e cfg80211 sem `regulatory.db` (procurados ~1 s após o kernel, antes da raiz) | `BCM: firmware Patch file not found` | os dois no initramfs |
| ❌ Descartado: Mesa misturada | `libEGL_mesa`/`dri_gbm` da 26.2.6 ligam na `libgallium-26.2.6` (a 26.2.7 do Fedora fica sem uso) | — |
| ❌ Descartado: `v_pavdd_5v0`/`v_navdd_5v0` desligados aos 32 s | o DT do OLED (`tegra210b01-fric.dts`) tira de propósito `vdd1/vdd2-supply` (são do LCD) | — |

## 3. Achados que ficam como pendência (não dá para fechar sem o aparelho ou sem a imagem)

| Achado | Por quê | Próximo passo |
|---|---|---|
| Privilégios: `rhos-runtime` (systemctl do contêiner, `rhos-power`), `rhos-loja instalados`/`abrir` (`waydroid shell` exige root) | a UI roda como usuário | serviço de sistema pequeno (Rust) com D-Bus/polkit para as ações privilegiadas: entra com a imagem |
| Regras de memória/CPU da `rhos-android.slice` não cobrem o contêiner (`lxc.payload.waydroid` fora da slice) | depende de como o LXC cria o cgroup no aparelho | coletar `android-cgroup.txt` (coleta nova) e decidir entre `lxc.cgroup.relative = 1` + drop-in ou limites no próprio payload |
| Índice do F-Droid sem download nem conferência de assinatura (`rhos-loja` só lê um `index-v2.json` local) | o SHA-256 do APK só vale se o índice for autêntico | `rhos-loja atualizar-indice`: `entry.jar` assinado com a impressão digital fixada do repositório |
| `zram-size = ram * 2` (lz4) + swapfile de até 8 GiB no cartão | valores sem medição; a 2.x usava 0,5× RAM e 1 GiB | medir no aparelho (`docs/benchmarks/`) antes de mudar |
| HOME não traz a interface de volta com a Steam ou um app Android na frente | o cage mostra só a janela mais nova e não troca de janela (kiosk puro); a rhos-ui recebe o HOME pelo evdev, mas não tem como aparecer | compositor próprio (smithay, Rust) com troca de janela, ou labwc/sway em modo kiosk; até lá, volta-se fechando o app (a Steam pelo próprio menu) |
| `liblse_emu.so` não vai na imagem (perfil com `lse_emu = true` apontaria para nada) | desligado por padrão; o cliente fixado não precisa | build do LSE-Emu para a imagem quando um jogo pedir |
| `nvidia/tegra210/nvenc.bin` e `nvjpg.bin` não estão no linux-firmware | o driver pode pedir e esperar | ver no `dmesg` da 1ª coleta se atrasam o boot |
| Joy-Con direito (patch 0002) | sem log serial na UART-B depois do patch | confirmar na 1ª coleta (`power/joycon-dmesg.txt`) |

## 4. O que falta para a primeira versão do RhOS novo (trilha B)

1. **`image/`**: Containerfile bootc Fedora 44 aarch64 com kernel/DTB/módulos da B, Mesa NVK, firmware, `system/*`, serviços e pacotes da pendência 2.1.
2. **Boot**: entrada Hekate → U-Boot (`switch-uboot`) → `boot.scr` → kernel 7.4 + initramfs do ostree, num cartão formatado para o RhOS (autorizado pelo dono).
3. **`ui/`**: interface console em Rust + Wayland kiosk, a partir do visual "Linha" do `legado/sgo-os/src/ui.c`.
4. **Steam em duas entradas** (decisão do dono): (A) `rhos-steam` em .NET; (B) serviço da Steam reescrito em Rust.
5. Serviço privilegiado (seção 3) e `rhos-loja atualizar-indice`.

## 5. Lições do legado conferidas no kernel novo

| Lição da 2.x | No linux-nx 7.4 |
|---|---|
| squashfs só zlib derrubou o runtime (1.0.1) | ✅ SQUASHFS com XZ e ZSTD |
| relógio em 2000 quebrou o TLS da Steam (2.0.1) | ✅ `RTC_DRV_MAX77686` (MAX77620) + `RTC_HCTOSYS`; ❓ conferir a hora no 1º boot |
| sem VT, o Xorg não subia (2.0.2) | ✅ `CONFIG_VT=y` (e a UI nova é Wayland) |
| Bluetooth sem H4/VHCI no kernel Lineage | ✅ `BT_HCIUART_SERDEV` + `hci_bcm`, firmware `BCM4356A3.nvidia,fric.hcd` |
| binder para o Android | ✅ binder em Rust + binderfs próprio (`rust_binderfs`) |
