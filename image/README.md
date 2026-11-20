# image/: RhOS trilha B no microSD

Do repositório ao cartão, em ordem (WSL Ubuntu 24.04 ou Linux x86_64 com qemu-user-static):

| Passo | Comando | Saída |
|---|---|---|
| 0. qemu-user 9.2 (PC de build, 1 vez) | `sudo tools/build-host/qemu-aarch64-novo.sh` | o 8.2 do Ubuntu 24.04 não tem openat2 (bootc lint/install) |
| 1. Kernel linux-nx 7.4 | `kernel/build-nx.sh` | `Image`, `tegra210b01-fric.dtb`, módulos |
| 2. Mesa NVK (A57) | `graphics/mesa/build-mesa-nx.sh` | `/usr/lib64` + glvnd |
| 3. Firmware da B | `firmware/rhos-firmware-b.sh <pasta>` | `lib/firmware` conferido |
| 4. Binários em Rust (aarch64) | `cargo build --release --target aarch64-unknown-linux-gnu` em `services/runtime-manager`, `services/app-center`, `ui` e `system/rhos` | `rhos-runtime`, `rhos-loja`, `rhos-ui`, `rhos` |
| 5. Imagem bootc | `sudo image/build.sh` | `localhost/rhos:b` |
| 6. Boot da FAT | `image/boot/build-boot.sh` | `bl33.bin`, `bl31.bin`, `boot.scr`, `oled.dtb`, `RhOS-B.ini` |
| 7. Conteúdo do cartão | `sudo image/sd.sh` | `build/sd/fat/` + `build/sd/raiz.ext4` |
| 8. Pacote e gravação (Windows, admin) | `sudo image/pacote.sh`, depois `Instalar RhOS.exe` (tools/instalador) | cartão com p1 FAT32 + p2 ext4 |

## Boot

```
Hekate (RhOS-B.ini, l4t=1, mainline=1)
  └─ bl31.bin (ATF) + bl33.bin (U-Boot do switch-uboot + sysboot/booti/ext4)
       └─ boot.scr (image/boot/boot.txt): DTB do OLED da FAT, ajustes do painel/UART/r2p
            └─ sysboot no /boot/loader/syslinux.cfg do ext4 (p2): kernel + initramfs do ostree
                 └─ ostree (composefs) → systemd → rhos-sessao (cage + rhos-ui)
```

- O DTB fica na FAT (`switchroot/rhos-b/oled.dtb`), fora do ostree: o U-Boot do Switch não tem `fdtfile`.
- Os argumentos que dependem do aparelho chegam por `${rhos_bootargs}` (karg literal, expandido pelo sysboot).
- `bootc upgrade`/`bootc rollback` regeneram o `syslinux.cfg` (ostree `sysroot.bootloader=syslinux`).

## Wi-Fi no 1º boot

A interface ainda não tem a tela de Wi-Fi. Antes de ligar, crie na FAT do cartão o arquivo `rhos/wifi.conf`:

```
SSID=Nome da rede
SENHA=senha da rede
```

(o formato `network={ ssid="..." psk="..." }` da 2.x também vale). No boot, `rhos-wifi-cartao` cria a rede no
NetworkManager e **apaga o arquivo**, para a senha não ficar no cartão.

## A conferir no 1º boot (❓)

Giro da tela (`/etc/rhos/sessao.conf`, `RHOS_GIRO`), Joy-Con direito (patch 0002), firmware no initramfs
(nouveau e XHCI), `rhos-crescer`, Wi-Fi/BT, áudio.

## Logs

Aos 45 s, 3 min e 10 min de cada boot (e quando a sessão gráfica desiste), `rhos-coleta.timer` grava um
`coleta-AAAAMMDD-HHMMSS.tar.gz` em `rhos/logs` na FAT do cartão (as 9 mais novas ficam), com o journal deste
boot e do anterior e o pstore. O journal vai para o disco a cada 20 s. Para ler: tirar o cartão e
abrir no PC.
