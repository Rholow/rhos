# ADR 0004: a trilha B (linux-nx + nouveau/Mesa) passa a ser o RhOS principal

- **Status:** aceita
- **Data:** 2026-11-19
- **Decisão de:** dono do projeto (Rholow): "vamos focar na B! O OC deixe no mesmo teto que na A... o dispositivo não muda... só os componentes de sistema".
- **Substitui em parte:** a ADR 0002 (que tinha o L4S 4.9 como principal e o linux-nx como experimental).

## Contexto

Comparando o que o dono pediu desde o início com o que cada trilha entrega, só a B tem tudo:
kernel novo, Kyber/BFQ, ntsync, sched_ext, binder em Rust com binderfs, Android com GPU (nouveau),
DX12 com VKD3D atual e um driver gráfico aberto, que dá para corrigir e otimizar.
A trilha A depende de um kernel de 2017 e de um driver gráfico fechado.

## Decisão

1. **Principal = trilha B:** `l4t-community/kernel/linux-nx` `nx/v7.4` + `kernel/rhos-nx.config`, Mesa 26.2.6 com os patches do L4S (NVK, nouveau, zink), Waydroid com GPU.
2. **Compatibilidade = trilha A:** L4S 4.9 + BSP NVIDIA r32.7.6, com o mesmo userspace e a mesma interface, numa entrada separada do Hekate. Serve para jogo que quebre no NVK e para vídeo por hardware.
3. **OC: o mesmo teto nas duas trilhas** (ADR 0003 sem mudança de número). O aparelho é o mesmo. O `rhos-power` e o `oc-validate.sh` detectam sozinhos os caminhos de cada kernel:

   | | Trilha A (4.9) | Trilha B (linux-nx) |
   |---|---|---|
   | CPU | cpufreq | cpufreq (a tabela vai até 2091 MHz em alguns chips: a trava corta em 1963,5) |
   | GPU | `/sys/devices/gpu.0/devfreq/57000000.gpu` | `/sys/class/devfreq/57000000.gpu` (nouveau; tabela até 921,6 MHz: a trava corta em 844,8) |
   | RAM | `EMC_CAP_FILE` em `power.conf` (a descobrir no aparelho) | `/sys/kernel/debug/emc/max_rate` + `available_rates` (tegra210-emc) |
   | Dock | classe `switch/dp` | conector DRM `DP-*` |

4. **Correção do teto da CPU no dock:** o degrau que a ADR 0003 chama de "1963 MHz" é **1963500 kHz** nas tabelas dos dois kernels (conferido no código-fonte). Com o teto gravado como 1963000, o arredondamento para baixo levava a 1785 MHz. O teto passa a ser exatamente esse degrau. Não é OC novo: é o mesmo degrau. A validação no aparelho continua obrigatória.

## Consequências

- (+) O RhOS passa a ter todas as melhorias pedidas e um driver gráfico que o projeto pode corrigir.
- (+) O `rhos-runtime` liga o ntsync sozinho quando o kernel tem `/dev/ntsync`.
- (−) NVK ainda não conformante no Tegra: compatibilidade e desempenho dos jogos são ❓ até medir. A trilha A fica de reserva.
- (−) Sem vídeo por hardware (NVDEC sem firmware nem userspace no Linux).
- (−) Dock, suspend e escala da RAM no kernel novo ainda sem prova no aparelho (`docs/pendente-pc-local.md`, item 3.4).

## Rollback

Bootar a entrada da trilha A no Hekate (mesma interface e mesmos serviços). No código: reverter este ADR e os commits da branch `cloud/trilha-b-foco`.
