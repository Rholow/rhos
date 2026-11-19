# Firmware da trilha B

O kernel novo (linux-nx) não traz firmware na árvore. `rhos-firmware-b.sh` monta tudo o que ele pede, a partir das fontes fixadas no manifesto, e confere o SHA-256 de cada arquivo (`firmware-b.lista`).

| Peça | Arquivo que o kernel pede | Origem |
|---|---|---|
| Bluetooth BCM4356A3 | `brcm/BCM4356A3.nvidia,fric.hcd` | kernel L4S 4.9 (o mesmo do Switch hoje) |
| Wi-Fi BCM4356A3 | `brcm/brcmfmac4356-pcie.nvidia,fric.bin` + `.txt` (NVRAM do OLED) | kernel L4S 4.9 + configs do L4S (`l4s-pipeline`) |
| USB do Mariko | `nvidia/tegra210b01/xusb.bin` | configs do L4S (o linux-firmware não tem a versão B01) |
| GPU GM20B (nouveau) | `nvidia/gm20b/{acr,gr,pmu}/*` | linux-firmware `20261019` |
| VIC e NVDEC | `nvidia/tegra210/vic04_ucode.bin`, `nvdec.bin` | linux-firmware (versão l4t-r32.7.6) |

Os nomes com `nvidia,fric` são os que o `brcmfmac` e o `btbcm` procuram **primeiro** no OLED (1º `compatible` do device tree). Assim eles ganham dos arquivos genéricos do pacote `linux-firmware` do Fedora, que são para outras placas.

```bash
firmware/rhos-firmware-b.sh <raiz-da-imagem>        # baixa, confere e instala em <raiz>/lib/firmware
firmware/rhos-firmware-b.sh --verificar <raiz>      # só confere
```

- **Nada vai para o Git** (regra 4). Se um hash não bater, **nada** é instalado.
- **Conferido na nuvem (2026-11-19):** os 21 arquivos baixam das fontes e todos os hashes conferem. Teste sem rede: `tools/tests/test-firmware-b.sh`.
- ❓ **No aparelho:**
  - o `dmesg` da B pede exatamente esses nomes?
  - o Bluetooth e o Wi-Fi sobem?
  - o MAC do Wi-Fi é o do console? A NVRAM do L4S traz um MAC fixo; o real deve vir do bootloader.
- **Rollback:** apagar esses arquivos de `/lib/firmware` (ou `bootc rollback`).
