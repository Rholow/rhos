# ADR 0003: OC seguro em CPU, GPU e RAM (revisa a regra nº 2)

- **Status:** aceita
- **Data:** 2026-11-19
- **Decisão de:** dono do projeto (Rholow): "OC em tudo... RAM, CPU, GPU, mas com a trava de SEGURO".
- **Substitui:** a regra nº 2 original ("sem overclock, nem como opção escondida").

## Decisão

O RhOS passa a ter quatro perfis de energia:

| Perfil | O que faz |
|---|---|
| **Economia** | abaixo da fábrica, para bateria |
| **Nintendo** (padrão, recomendado) | limites de fábrica: CPU 1020 MHz · GPU 460,8 MHz portátil / 768 MHz dock · RAM 1600 MHz |
| **Equilibrado** | ponto médio entre a fábrica e o teto **validado** |
| **Desempenho** | o teto **validado** (OC seguro) |

## O que torna o OC "seguro" (travas obrigatórias)

1. **Sem validação, sem OC.** Os tetos acima da fábrica só existem depois que `tools/oc-validate.sh` os aprova **no próprio aparelho**, degrau por degrau, com teste de estresse. O teto gravado é o último degrau aprovado **menos um degrau de folga**. Sem o arquivo de validação, os perfis Equilibrado e Desempenho ficam iguais ao Nintendo.
2. **Teto absoluto no código.** Nenhuma validação passa disto:

   | | Portátil | Dock | Origem |
   |---|---|---|---|
   | CPU | 1581 MHz | 1963 MHz (degrau 1963500 kHz; ver ADR 0004) | perfis "Handheld" e "Console" do L4S para o T210B01 (`nvpmodel_t210b01.conf`) |
   | GPU | 537,6 MHz | 844,8 MHz | idem |
   | RAM (EMC) | 2133 MHz | 2133 MHz | maior OPP de EMC do Mariko no device tree do `linux-nx` (`tegra210b01`) |

3. **Só a tabela normal do kernel.** O modo de overclock do kernel (`/sys/kernel/tegra_cpufreq/overclock`) fica **sempre em 0**: o L4S chega a 1963 MHz / 844,8 MHz com ele desligado. Voltagem nunca é alterada. Só se escolhem frequências que o driver oferece com a tabela de DVFS do chip.
4. **Trava térmica.** Acima da temperatura de corte, o sistema cai para o perfil Nintendo e só volta depois de esfriar por um tempo.
5. **Trava de bateria.** No portátil, sem carregador e com bateria baixa, o sistema cai para o perfil Nintendo.
6. **Proteção contra travamento na validação.** Antes de cada degrau, a frequência em teste é gravada em disco (com `sync`). Se o aparelho travar e reiniciar, aquela frequência fica marcada como reprovada.
7. **A RAM tem validação própria** (`memtester`), por último, porque RAM instável pode corromper o sistema de arquivos do cartão.

## Valores a medir (não inventados)

As temperaturas de corte começam conservadoras (75 °C para cair, 65 °C para voltar) e a bateria baixa em 20 %. São **valores iniciais de configuração**, ajustáveis em `/etc/rhos/power.conf` depois das medições. Ganho de FPS e consumo: **a medir**.

## Riscos aceitos pelo dono

Mais calor e ruído da ventoinha, menos autonomia no portátil, possível instabilidade em chips de lote mais fraco (mitigada pela validação) e desgaste maior a longo prazo.

## Rollback

`rhos-power set nintendo` volta aos limites de fábrica na hora. Apagar `/etc/rhos/oc-validado.conf` desliga todo OC: os perfis acima de Nintendo voltam a ser iguais a ele.
