# Steam ARM64 no Cortex-A57 (Tegra X1+): estado em 2026-11-19

> Legenda: ✅ confirmado (lido na fonte primária) · 🟡 hipótese ou fonte secundária · ❓ a medir no aparelho.
> Nenhum número de FPS ou RAM neste documento: tudo **a medir**.

## 1. O problema (confirmado)

- O Cortex-A57 é **ARMv8.0** e não tem as instruções atômicas **LSE** do ARMv8.1 (`ldadd*`, `cas*`, `swp*`, `ldclr*`, `ldset*`, `ldeor*`, `ld{s,u}{max,min}*`) nem `LDAPR`.
- Builds do cliente Steam ARM64 posteriores a 15/04/2026 usam LSE diretamente (sem *outline atomics* com fallback) e morrem com **SIGILL** na inicialização.

## 2. Issue `ValveSoftware/steam-for-linux#13288` (lido em 2026-11-19)

| Campo | Valor |
|---|---|
| Título | "Steam ARM64 Client: Illegal Instruction (ARMV8.0, Linux)" |
| Estado | **Aberto** ✅ |
| Aberto em | 2026-06-03, por SildurFX (autor do Switchdeck) |
| Ambiente | Cortex-A57 / Tegra X1 (Switch), Ubuntu Noble e Fedora 42, cliente beta |
| **Última versão que funciona** | **`1776387948` (15/04/2026)** ✅ (citada no issue) |
| Quebra | todas as builds mais novas; o GDB mostra o crash em `ldaddal` |
| Resposta da Valve | **nenhuma**, além do rótulo "Steam client" aplicado por kisak-valve em 2026-06-03 ✅ |
| Outros afetados | Raspberry Pi 0–4 (theofficialgman, 2026-06-05) e Jetson Nano (cobalt2727, 2026-06-08) |
| Último comentário | 2026-06-08 |

Conclusão: **não há sinal de correção pela Valve.** O RhOS precisa de uma estratégia própria.

## 3. Soluções existentes (comparação)

| Projeto | Como resolve | Estado | Licença | Fonte |
|---|---|---|---|---|
| **Switchdeck** (SildurFX) | Faz *downgrade* de componentes do cliente para a build anterior ao LSE. Proton Experimental ou "Proton 11.0-2e Armv8.0 (FEX)". Box64 para Proton x86_64. Patches DXVK-Sarek e VKD3D 2.3.1. Ferramentas `SD_GAMEMODE`, `SD_SWAP`, `SD_ZRAM` | ✅ ativo. O autor diz que está "fully stable" no Fedora e no Ubuntu do Switch 🟡 (post no X). Tem lista de compatibilidade (Google Sheet) | GPL-3.0 (scripts). ⚠️ Os binários Valve em `files/downgrade/` **não são livres** | https://github.com/SildurFX/Switchdeck @ `d9891477d8ce` |
| **LSE-Emu** (SildurFX) | Biblioteca `LD_PRELOAD`: um handler de SIGILL emula a instrução com laço `ldaxr`/`stlxr`. Com `LSE_EMU_PATCH=1`, troca o local por um *branch* para um stub nativo (patch preguiçoso) | ✅ v0.1.0, commit `8bc9548`. Testado **só no Switch**: Steam, FEX, Proton e ARMSX2 | GPL-3.0 | https://github.com/SildurFX/LSE-Emu |
| **proton-arm64-a57** (Azkali) | Recompila Wine, DXVK, vkd3d-proton, dxvk-nvapi e FEX do Proton 11 ARM64 com `-march=armv8-a -mtune=cortex-a57`. Uma varredura estática encontrou 0 instruções LSE e 0 RCpc | ✅ tag `11.0-1-beta5-v80-standalone1`. `wineboot` rc=0 num Switch com **kernel L4S 4.9** | Sem LICENSE na raiz (Proton é © Valve, com componentes LGPL/MIT). ⚠️ verificar antes de redistribuir | https://github.com/Azkali/proton-arm64-a57 @ `a2277e6761d5` |
| **Steam-ARM** (Scrumpper) | A partir da v2.3, em CPU ARMv8.0 instala o **cliente x86 Linux** e o roda via **FEX** | 🟡 "não testado em ARMv8.0" segundo o próprio projeto | MIT | https://github.com/Scrumpper/Steam-ARM @ tag `steam-arm-v3.1` |
| **DroidDeck** PR #2309 | Embute o LSE-Emu (`8bc9548`) e só o carrega se `/proc/cpuinfo` não mostrar `atomics` | 🟡 **aberto**, não testado em hardware ARMv8.0 (2026-11-17). Diz que fixar a versão "não funciona porque o cliente se atualiza sozinho" | — | https://github.com/Droid-Deck/DroidDeck/pull/2309 |

⚠️ **Conflito entre fontes:** o Switchdeck afirma que o *downgrade* funciona. O PR do DroidDeck afirma que o cliente se reatualiza. 🟡 Hipótese: o Switchdeck bloqueia a autoatualização (por exemplo, com parâmetros de inicialização ou com o manifesto travado). Confirmar lendo `install.sh` do Switchdeck na Fase 4.

## 4. Requisitos de kernel dessas soluções

O README do proton-arm64-a57 diz que o FEX completo exige: **emulação de MRS em EL0, `openat2`, VA de 48 bits, `futex_waitv` e a série `32bit_compat`**.

| Requisito | Kernel atual do RhOS (A1) | L4S 4.9 (A2) | linux-nx (B) |
|---|---|---|---|
| MRS em EL0 | ❌ | ✅ | ✅ |
| `openat2` | ❌ | ✅ | ✅ |
| VA 48 bits | ❌ (39) | ✅ | 🟡 |
| `futex_waitv` | ❌ | ✅ | ✅ |
| `binfmt_misc` | módulo RhOS | ✅ | ✅ |

(Detalhes e fontes em `kernel-A-vs-B.md`, seção 3.) **Consequência:** 🟡 com o kernel atual do RhOS, o FEX e o Proton ARM64 tendem a falhar ou rodar sem fsync. Isso é hipótese forte para parte do erro de Steam.

## 5. Gráficos para Proton

- DXVK 3.x exige Vulkan 1.4. O DXVK 1.10.x e o **DXVK-Sarek (v1.14.1)** funcionam com Vulkan 1.1/1.2 ✅ (wiki do DXVK e README do Sarek). Com o driver NVIDIA L4T (Vulkan 1.2.131 ✅, ICD do BSP r32.7.6), o caminho é o **Sarek**, e é isso que o Switchdeck usa.
- O VKD3D-Proton (D3D12) exige Vulkan 1.3 ✅. Com o NVIDIA L4T, **não há D3D12**. Com NVK (trilha B), talvez seja possível ❓.
- O Switchdeck desliga o `wineesync` porque ele derruba o DXVK, e diz que o FSync "só funciona no Fedora 44" ✅ (README). Isso é coerente com o `futex_waitv` presente só no kernel L4S.

## 6. Estratégia proposta para o RhOS (para aprovação)

Ordem de preferência para **o cliente Steam**, que só sobe quando necessário (regra da Fase 4):

1. **Cliente ARM64 fixado em `1776387948` + atualização bloqueada**, baixado da CDN da Valve por script com hash verificado. Nunca vai para o Git (regra nº 4).
2. **Cliente ARM64 atual + LSE-Emu (`LSE_EMU=1`, modo trap), aplicado só ao processo do Steam**, nunca em `/etc/ld.so.preload` global. Fica como fallback quando a Valve exigir uma versão mínima.
   - ✅ **Testado em 2026-11-19 num Cortex-A57 emulado (qemu)** com um estresse de atômicos LSE em 4 threads (`tools/tests/lse-emu/`). **Modo trap: 20/20 corretos. Modo patch (`LSE_EMU_PATCH=1`): 10/20 quebraram com SIGSEGV** (com 1 thread, 20/20). Não dá para separar bug do LSE-Emu de artefato do qemu sem o aparelho. Por isso o RhOS usa **trap por padrão** e o patch só por jogo, depois do teste 0002 no Switch.
3. **Cliente x86 via FEX** (estilo Steam-ARM). É o último recurso, por custar CPU e RAM ❓.

Para **jogos**: port nativo ARM64 → Linux x86 via Box64/FEX → Windows via **Proton 11 ARM64 recompilado para A57** (Azkali) + **DXVK-Sarek**. Isso exige o kernel A2 ou B.

A longo prazo (Fase 4), os **RhOS Steam Services** (SteamKit2, LGPL-2.1, e DepotDownloader, GPL-2.0) reduzem a dependência do cliente da Valve para biblioteca, downloads e Cloud.

**Riscos:**
- A Valve pode exigir uma versão mínima do cliente e invalidar a fixação a qualquer momento.
- O LSE-Emu tem limites documentados: não cobre binários estáticos, JIT nem processos com seccomp, e o patch exige memória W+X. Também foi escrito "com assistência de IA" segundo o README. A corretude atômica entre threads não está documentada e precisa de teste de estresse.
- O Proton recompilado não tem licença explícita no repositório.
- O Steamworks e o anti-cheat de cada jogo podem não funcionar. Nunca marcar conquistas artificialmente (regra da Fase 4).

## 7. Fontes (acessadas em 2026-11-19)

- https://github.com/ValveSoftware/steam-for-linux/issues/13288
- https://github.com/SildurFX/LSE-Emu
- https://github.com/SildurFX/Switchdeck
- https://github.com/Azkali/proton-arm64-a57
- https://github.com/Scrumpper/Steam-ARM/releases
- https://github.com/Droid-Deck/DroidDeck/pull/2309
- https://github.com/doitsujin/dxvk/wiki/Driver-support
- https://github.com/pythonlover02/DXVK-Sarek
- https://github.com/HansKristian-Work/vkd3d-proton
- 🟡 Posts do autor do Switchdeck no X: https://x.com/SildurFX/status/2057902333799842130 e https://x.com/SildurFX/status/2070936272940540086
