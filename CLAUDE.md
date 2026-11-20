# RhOS (Rholow OS): instruções para sessões do Claude Code

Sistema operacional próprio para o **Nintendo Switch OLED** (HEG-001, Tegra X1+ "Mariko" / T210B01, GPU Maxwell GM20B, 4 GB LPDDR4X), iniciado pelo Hekate a partir do microSD. Versão em campo: **2.5.0**.

## Regras invioláveis

1. **Não tocar** em Horizon OS, NAND, emuMMC, Atmosphère nem Hekate. O RhOS vive no microSD. Qualquer script que grave fora da partição/pasta do RhOS (inclusive `bootloader/ini/` do Hekate) precisa de **confirmação explícita** do dono.
2. **Só OC seguro** (ADR 0003, revisa a regra original; mesmo teto nas duas trilhas, ADR 0004). Perfis: Economia · **Nintendo** (padrão: CPU 1020; GPU 460,8 portátil / 768 dock; RAM 1600 MHz) · Equilibrado · Desempenho. Acima da fábrica, **só o teto validado no aparelho** por `tools/oc-validate.sh`, nunca acima do teto absoluto (CPU 1581/1963 [degrau 1963500 kHz], GPU 537,6/844,8, RAM 2133 MHz). Voltagem nunca é alterada; `tegra_cpufreq/overclock` sempre 0; travas térmica e de bateria obrigatórias. Os perfis do `nvpmodel` do L4S **não** são usados.
3. Nada de credenciais, tokens ou chaves no repositório.
4. Binários proprietários (cliente Steam, BSP NVIDIA, firmware Broadcom, GApps, imagens Android) **nunca** entram no Git: só por script de fetch com hash, documentando origem e licença.
5. Respeitar licenças; manter `THIRD_PARTY.md` (gerado de `manifest/components.yaml`).
6. Mudanças pequenas e reversíveis: um problema por branch e por commit, sempre com rollback documentado.
7. **Interface só no estilo console:** abas Início · Biblioteca · Loja · Steam · Sistema · Configurações · Energia, painel rápido no Y, navegação por LR/A/B e toque. **Nada de modo área de trabalho** (sem KDE/GNOME/janelas). Steam abre em Big Picture (`-gamepadui`) e apps Android em tela cheia.
8. **Não inventar números.** FPS, RAM, temperatura e boot só valem medidos no aparelho; até lá, escrever "a medir".

## Decisões aceitas

- `docs/adr/0001-base-fedora-bootc.md`: userspace Fedora 44 imutável (bootc/rpm-ostree), pacotes do Switch da COPR `linux4switch/l4s`.
- `docs/adr/0003-oc-seguro.md`: OC seguro em CPU, GPU e RAM, só com validação no aparelho.
- `docs/adr/0004-trilha-b-principal.md`: **trilha B é o RhOS principal**: `linux-nx` 7.4 (`kernel/rhos-nx.config`) + nouveau + Mesa NVK + Waydroid com GPU.
- `docs/adr/0005-imagem-android-waydroid.md`: imagem Android = **LineageOS 20 GAPPS do Waydroid** (só motor dos apps), fixada com hash por `rhos-waydroid-imagem`.
- `docs/adr/0002-kernel-l4s-4.9.md` (substituída em parte): L4S 4.9 + BSP NVIDIA r32.7.6 vira a **trilha A, entrada de compatibilidade** (mesma interface e serviços).

## Estrutura

```
manifest/components.yaml   fontes-base fixadas por commit (+ licença, papel, status)
REQUIREMENTS.md            matriz única de requisitos (kernel → driver → userspace), trilha B × A
system/power/              rhos-power (4 perfis, OC seguro validado, travas) + units + regra udev do dock
system/memory/             rhos-memory (zram/zswap, swapfile, swappiness, THP, MGLRU, oomd/earlyoom) + slices
system/perf/               E/S do microSD, rede, journald
system/audio/              UCM (ALSA) e WirePlumber do áudio da trilha B
system/video/               mpv.conf do rhos-runtime video (sem AV1, 720p/1080p)
system/platform/           rhos-plataforma (detecta trilha, Vulkan, ntsync no boot) + NVK no Tegra (environment.d)
kernel/rhos.config         fragmento de config sobre o defconfig do L4S 4.9
kernel/patches/psi/        backport de PSI (13 patches) para o L4S 4.9 (compila; ver kernel/README.md)
kernel/patches/nx/         patches do RhOS sobre o linux-nx (aplicados pelo build-nx.sh), ex.: áudio do OLED no DT
kernel/build.sh            build reproduzível do kernel RhOS (árvore mesclada fixada por commit)
services/steam-runtime/    rhos-steam.env, rhos-proton-camadas (VKD3D 2.3.1, Sarek, GE-Proton) e rhos-steam-cliente (cliente fixado 1776387948)
services/runtime-manager/  rhos-runtime (Rust): Steam sob demanda (Big Picture ou motor escondido), freezer dos apps, modo jogo
services/app-center/       rhos-loja (Rust): catálogo local do F-Droid (só ARM64) e instalação nativa pelo rhos apk
services/steam-services/   rhos-steam (.NET 8 + SteamKit2): login QR, biblioteca, Cloud (envio e download)
tools/build-a57/           builds para o Cortex-A57 (Box64 TEGRAX1, Proton A57, verificar-lse.sh)
graphics/mesa/             Mesa 26.2.6 + patches L4S com NVK para a trilha B (build cruzado A57)
firmware/                  rhos-firmware-b.sh + firmware-b.lista: firmware da trilha B (BT, Wi-Fi, USB, GPU, NVDEC) com hash
system/rhos/               rhos (Rust): TODAS as ferramentas do sistema num binário (power, memória, sessão, coleta,
                           apk/ATL, steam-abrir, oc-validar...), chamado pelos nomes antigos por links
ui/                        rhos-ui (Rust, Wayland): abas, loja, login da Steam por QR, biblioteca Steam com capas
image/                     Containerfile bootc, build.sh, sd.sh, atl.sh (caixa do ATL), pacote.sh (instalador .exe)
tools/instalador/          Instalar RhOS.exe (Rust/egui): grava o cartão no Windows
tools/device/              testes para rodar NO SWITCH (ex.: teste 0002 do LSE-Emu)
.github/workflows/         CI: todos os testes a cada commit
rhos oc-validar            validação de OC seguro degrau por degrau, NO APARELHO (cartão na aba Energia)
tools/fetch-sources.sh     baixa as fontes do manifesto em sources/ (ignorado pelo Git) e confere os commits
rhos coleta[-cartao]       coleta de diagnóstico SÓ LEITURA no aparelho -> rhos/logs/ no cartão (sozinha no boot e ao desligar)
tools/tests/               testes que rodam fora do aparelho, contra o rhos em Rust (lib-rhos.sh; sysfs simulado)
docs/pesquisa/             pesquisas (kernel, Steam, GPU Android, componentes, base)
docs/adr/                  decisões
docs/otimizacao/plano.md   plano de otimização de TODOS os componentes (P0/P1/P2)
docs/testes/               roteiros de teste para rodar no Switch
docs/benchmarks/           medições antes/depois (só dados medidos)
docs/auditoria-componentes.md  hardware → driver → firmware → userspace, A2 × B
docs/pendente-pc-local.md  lista viva do que precisa do PC local ou do aparelho
docs/revisao-geral.md      tudo o que foi pedido desde o início × estado atual
```

Apps Android: só nativos (ATL numa caixa Alpine + bubblewrap); o Waydroid saiu em 20/11/2026 (ADR 0005 substituída).

## Comandos

```bash
tools/fetch-sources.sh --list            # lista as fontes
tools/fetch-sources.sh --track A2        # baixa a trilha principal (+ comuns)
tools/fetch-sources.sh --only box64      # uma fonte
for t in tools/tests/test-*.sh; do $t; done   # testes (sysfs simulado, A57 emulado)
(cd services/runtime-manager && cargo test --release)
(cd services/app-center && cargo test --release)
(cd system/rhos && cargo test --release)
(cd ui && cargo test --release)
dotnet test services/steam-services -c Release
tools/gen-third-party.sh > THIRD_PARTY.md
kernel/build.sh                          # compila o kernel RhOS (cruzado, GCC aarch64)
graphics/mesa/build-mesa-nx.sh           # Mesa NVK da trilha B (cruzado, A57)
sudo /usr/libexec/rhos/rhos coleta      # NO SWITCH: coleta só leitura
```

## Forma de trabalho

- Sem acesso ao aparelho na nuvem: para tudo que exige o Switch, entregar **script com rollback + roteiro em `docs/testes/` + coleta de logs**. O dono roda e devolve `rhos/logs/`.
- Ao fim de cada fase: resumo curto (o que mudou, o que testar, o que ficou pendente) e atualização do `CHANGELOG.md`. Versão: 2.5.x para correções, 2.6.0 quando Steam e APK estiverem estáveis.
- Marcar sempre ✅ confirmado (fonte primária) × 🟡 hipótese × ❓ a medir.
