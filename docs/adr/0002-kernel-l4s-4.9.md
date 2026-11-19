# ADR 0002: kernel = L4S 4.9 (principal) + linux-nx mainline (experimental)

- **Status:** aceita
- **Data:** 2026-11-19
- **Decisão de:** dono do projeto (Rholow), com base em `docs/pesquisa/kernel-A-vs-B.md`

## Contexto

O RhOS 2.5.0 usa o kernel `4.9.141-g29d4f3430fe5`, a ponta da `lineage-22.2` do `LineageOS/android_kernel_nvidia_kernel-nx`. Esse kernel foi feito para Android, está quase parado (2 commits em 12 meses) e não traz `binfmt_misc` nem `hci_uart` BCM, o que obrigou o RhOS a manter dois módulos próprios. O nvgpu dele segue a árvore NVIDIA r35 (`jetson_35.5`), enquanto o userspace L4T para T210 é r32.

## Decisão

1. **Trilha principal (A2):** kernel `l4t-community/kernel/l4t-kernel-4.9`, branch `fedora-dev`, com nvgpu e BSP NVIDIA **r32.7.6** do mesmo grupo. Cobertura medida: 21,5 de 24 requisitos.
2. **Trilha experimental (B):** `l4t-community/kernel/linux-nx`, branch `nx/v7.4`, com nouveau + Mesa NVK, numa **entrada separada no Hekate**, para medir suspend, dock, desempenho e GPU no Waydroid.
3. O kernel do LineageOS fica só como referência e caminho de rollback.

## Regras que continuam valendo

- Nenhum overclock. Tetos: CPU 1020 MHz; GPU 460,8 MHz (portátil) e 768 MHz (dock); EMC 1600 MHz. O ramo `extreme-oc/fedora-dev` do L4S **não** será usado.
- O DT do linux-nx lista uma OPP de EMC de 2133 MHz. O RhOS precisa limitá-la a 1600 MHz.

## Consequências

- (+) Os módulos RhOS de Bluetooth e `binfmt_misc` deixam de ser necessários. Isso deve ser confirmado no aparelho antes de removê-los.
- (+) futex_waitv, openat2, VA de 48 bits e MRS: o FEX e o Proton ARM64 ficam completos.
- (+) Kernel e userspace gráfico passam a ser da mesma geração.
- (−) Vulkan 1.2.131 na trilha A2: sem D3D12 (VKD3D) nem DXVK 3.x. Esses só na trilha B.
- (−) PSI está desligado no defconfig do L4S e precisa ser religado na config do RhOS.
- (−) Dependência de um único mantenedor. Mitigação: commits fixados em `manifest/components.yaml`.

## Rollback

A imagem RhOS nova usa uma entrada Hekate própria. A entrada atual do RhOS 2.5.0 continua no cartão até a nova ser validada.
