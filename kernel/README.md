# Kernel do RhOS

Duas trilhas (ADR 0002). As duas compilam nesta árvore por compilação cruzada (x86_64 → aarch64, GCC 13.3).
**Nenhuma das duas foi bootada no aparelho ainda.**

## Trilha principal (A2): L4S 4.9 + nvgpu r32.5 + PSI do RhOS

| Peça | Origem | Commit |
|---|---|---|
| kernel | `gitlab.com/l4t-community/kernel/l4t-kernel-4.9` (fedora-dev) | `8698702252c4` |
| overlay NVIDIA | `switch-l4t-kernel-nvidia` (linux-6.0.0) | `54e79a487dc7` |
| nvgpu | `switchroot/kernel/l4t-kernel-nvgpu` (linux-3.4.0-r32.5) | `1ae0167d3602` |
| DT do Switch | `switch-l4t-platform-t210-nx` + 4 repositórios de plataforma do Switchroot | ver `build.sh` |
| **patches RhOS** | `patches/psi/` (13 patches) | — |
| config | `tegra_linux_defconfig` + `rhos.config` | — |

```bash
sudo apt install gcc-aarch64-linux-gnu bc bison flex libssl-dev u-boot-tools device-tree-compiler
kernel/build.sh            # saída em build/kernel/saida/ (Image, uImage, DTBs, módulos, SHA256SUMS)
```

### Resultado do build (2026-11-19, nesta sessão na nuvem)

- `make Image modules dtbs` com `rc=0` em 10 min (4 núcleos, GCC 13.3 cruzado), kernel **`4.9.140-rhos+`**.
- `Image` com 30,8 MB, **264 módulos** e `tegra210b01-fric.dtb` (OLED) gerados.
- Símbolos do PSI presentes no `vmlinux` (`psi_memstall_enter`, `psi_task_change`, `psi_cgroup_alloc`, `cgroup_move_task`, `psi_show`); `cpu.pressure`, `memory.pressure` e `io.pressure` no cgroup v2.
- A série de patches do repositório aplica numa árvore limpa e gera **exatamente** a mesma árvore que foi compilada.
- ❓ **Boot no aparelho: não testado.**

### Backport de PSI (`patches/psi/`)

O L4S 4.9 não tem PSI (`/proc/pressure`), que é exigido pelo **systemd-oomd** e usado pelo Runtime Manager.
A série vem do kernel LineageOS 4.9 (o mesmo do RhOS 2.5.0), que por sua vez recebeu do kernel comum do Android os backports do upstream (Suren Baghdasaryan, Johannes Weiner).

| # | Patch | Situação no L4S |
|---|---|---|
| 1 | psi: pressure stall information for CPU, memory, and IO | **adaptado:** o L4S usa as funções de espera do 4.9 (`wait_on_page_bit*`, `__lock_page*`); a regra de *thrashing* do upstream foi aplicada nelas |
| 2 | psi: cgroup support | **adaptado:** `psi_cgroup_alloc()` movido para antes do cgroup ser ligado à árvore, com caminho de erro próprio (no backport do Android ficava depois) |
| 3-11 | correções e refatorações do upstream | aplicados sem mudança |
| 12 | refactor header includes | **adaptado:** contexto de include diferente |
| 13 | **RhOS:** adaptações do agendador e do cgroup | `psi_ttwu_dequeue()` depois de `rq_flags`; `this_rq_lock_irq()`/`rq_unlock_irq()` (vieram no 4.13); `linux/sched/loadavg.h` mínimo + `calc_load_n()` pública; `cgroup_parent()` pública |
| — | psi: introduce psi monitor (gatilhos) | **não incluído:** precisa de `poll`/`release` no kernfs, que este 4.9 não tem. O systemd-oomd usa só as médias, que a série já fornece |

Como testar no aparelho (depois de bootar): `cat /proc/pressure/memory` mostra `some`/`full`, e `systemctl status systemd-oomd` fica ativo. O `rhos-memory` troca o earlyoom pelo oomd sozinho quando `/proc/pressure` existe.

### Flags de compilação

- CPU, as mesmas do CI do L4S: `-march=armv8-a+simd+crypto+crc -mtune=cortex-a57` + tamanhos de cache L1/L2 do A57.
- GCC ≥ 12: avisos novos que a árvore NVIDIA trata como erro (`-Werror`) voltam a ser só avisos (`WFLAGS` em `build.sh`). O código não muda.

## Trilha B: linux-nx 7.4 (mainline + nouveau)

`gitlab.com/l4t-community/kernel/linux-nx` (nx/v7.4) + `rhos-nx.config`, que liga o que o 4.9 não tem:
**ntsync** (Proton), **sched_ext** (escalonadores BPF como `scx_lavd`), **Kyber/BFQ** (E/S), **PSI/MGLRU**, **hid-nintendo**, **BBR** e o **binder em Rust com binderfs** (Waydroid).

### Resultado do build (2026-11-19, nesta sessão na nuvem)

- `make Image modules dtbs` com `rc=0` em 22 min (4 núcleos, GCC 13.3 cruzado), kernel **`7.4.0-rc1-rhos-nx`**.
- `Image` com 48 MB, 42 módulos e `nvidia/tegra210b01-fric.dtb` (OLED).
- Conferido no `vmlinux`: **ntsync** (`ntsync_misc_init`), **sched_ext** (362 símbolos `scx_`), **BFQ** e **Kyber** (`bfq_init`, `kyber_init`) e **PSI** (`psi_memstall_enter`).
- Requer `libelf-dev` e `pahole` no host (BTF para o sched_ext).
- **Binder em Rust (segundo build, 28 min, `rc=0`):** `CONFIG_RUST` + `CONFIG_ANDROID_BINDER_IPC_RUST` com rustc 1.97, bindgen 0.73.2 e rust-src. `MODVERSIONS` exige `GENDWARFKSYMS`, ligado no fragmento. Saíram `rust_binder_main.o` (6,5 MB) e **`rust_binderfs.o`** (o binderfs vem junto, coisa que o 4.9 não tem), com 396 símbolos `rust_binder` no `vmlinux` e os nós `binder,hwbinder,vndbinder`. Com isso, **o kernel da trilha B tem tudo que o Waydroid exige no kernel**.
- **Patches do RhOS (`patches/nx/`)**, aplicados pelo `build-nx.sh` (idempotente): `0001` liga o HDA (som na TV no dock) e a detecção de fone (`hp-det-gpios` PV6) no DT do OLED. ✅ DTB compilado e conferido com `dtc`.
- ❓ **Boot no aparelho: não testado.**

```bash
kernel/build-nx.sh         # saída em build/kernel-nx/saida/
```
