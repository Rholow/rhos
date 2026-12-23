# RH Pack v0.1 — Decisões

Uma entrada por mudança no hekate/Nyx, para reaplicar quando sair hekate novo.
Cada entrada diz: o que muda, em quais arquivos, por quê e como conferir.

---

## Base do RH Boot

- **Upstream:** CTCaer/hekate, tag `v6.5.6` (commit `9bd664520bfb9a82c49924168b3120cf83678780`,
  13/12/2026), release mais nova na data do estudo (16/12/2026).
  Versões: hekate (IPL) 6.5.6, Nyx 1.9.5.
- **Licença:** GPLv2 (arquivo `LICENSE` do hekate). O fork mantém `LICENSE`, `README.md`,
  os cabeçalhos de copyright de cada arquivo e os créditos do CTCaer na aba "sobre" do Nyx.
  O código-fonte vai junto do pack (ver 2.7).
- **Regra:** mudar o mínimo. Toda mudança fica isolada em arquivos novos `rhboot_*`/`gui_rhboot*`
  sempre que possível; nos arquivos originais, só ganchos curtos marcados com `// RH Boot:`.
  Para reaplicar num hekate novo: `grep -rn "RH Boot"` mostra todos os pontos tocados (os
  comentários são "RH Boot:", "RH Boot (D1)", "RH Boot (2.4)"… — revisado na 2.7, E2.7-1).

---

## Etapa 2.0 — Estudo do Nyx (sem código)

Arquivos lidos (caminhos relativos à raiz do hekate):

### Autoboot e botão de pular (confirmado: **VOL-**)
- `bootloader/main.c` `_auto_launch()` (≈ linha 722): lê `[config]` do
  `bootloader/hekate_ipl.ini` (`autoboot`, `autoboot_list`, `bootwait`, …). `autoboot=N` conta só
  as seções `[ ]` (o `[config]` não conta, as legendas `{ }` não contam). No nosso
  `sd-overlay/bootloader/hekate_ipl.ini`: `[NAND original]` = 1, `[emuNAND]` = 2.
- A espera usa `render_ticker()` / `render_ticker_logo()` em `bootloader/gfx/logos.c`
  (≈ linha 385/408): a cada passo lê `btn_read_vol()`; **só VOL- sozinho** (`== BTN_VOL_DOWN`)
  cancela. VOL- junto com VOL+ não cancela. Com `bootwait=0`, há uma checagem única de VOL-
  (`main.c` ≈ 964). `bootwait > 20` volta para 3.
- Cancelou → `out:` → `_nyx_load_run()` carrega `bootloader/sys/nyx.bin` (o menu).
- A espera é pulada quando o boot vem do próprio Nyx (`BOOT_CFG_FROM_LAUNCH`).
- Ou seja: "autoboot de 3 s, VOL- abre o menu" já existe no hekate. **Não precisa mudar o
  bootloader para isso**; o RH Boot só grava `autoboot`/`bootwait` no ini.

### Gravação do hekate_ipl.ini pelo Nyx
- `nyx/nyx_gui/config.c` `create_config_entry()`: reescreve o arquivo inteiro: `[config]` com
  os valores de `h_cfg` e depois reconstrói as entradas `[ ]` e legendas `{ }` na ordem.
  **Comentários (`#`/`;`) e linhas em branco se perdem.** As chaves das entradas são preservadas.
- `nyx/nyx_gui/frontend/gui_options.c` (≈ 128–170): botões de autoboot só mudam
  `h_cfg.autoboot`/`autoboot_list` e depois chamam `create_config_entry()`.

### Interface (LVGL)
- LVGL antiga (5.x) em `bdk/libs/lvgl`. Entrada: `nyx/nyx_gui/frontend/gui.c`
  `nyx_load_and_run()` → `_nyx_main_menu()` (abas: sobre, Home, Tools, Console Info, Options).
  Se `n_cfg.home_screen`, abre direto a janela "Launch" (`_create_window_home_launch`). Esse é o
  modelo para o RH Boot abrir a sua tela por cima do Nyx original.
- Boot de uma entrada: `_launch_hos(autoboot, autoboot_list)` (gui.c ≈ 903) grava em `b_cfg`
  e volta ao bootloader, que chama `hos_launch()`.
- Entrada por toque e por Joy-Con (cursor virtual). Botões físicos VOL+/VOL-/POWER também.
- **Fontes só ASCII (U+0020–U+007E):** `bdk/libs/lvgl/lv_fonts/interui_20.c`, `interui_30.c`,
  `ubuntu_mono.c`. Os bitmaps não estão no binário: ficam no `bootloader/sys/res.pak`
  (`NYX_RES_ADDR + offset`). "ç", "ã", "é" não aparecem sem mudança. Ver 2.2.
- `res.pak` **não é gerado pelo código-fonte**: vem só no zip da release oficial.

### emuMMC em arquivo
- Detecção: `nyx/nyx_gui/frontend/fe_emummc_tools.c` `load_emummc_cfg()` lê
  `emuMMC/emummc.ini` (`[emummc]` `enabled`, `sector`, `path`, `id`, `nintendo_path`).
  Em arquivo: `enabled=1`, `sector=0x0`, `path=emuMMC/SDxx`. O bootloader confere em
  `bootloader/storage/emummc.c` (`emummc_storage_init_mmc`: precisa de `<path>/eMMC/00`;
  `emummc_set_path`: marcadores `raw_based`/`file_based`).
- Criação: `dump_emummc_file()` (fe_emummc_tools.c ≈ 356): escolhe a 1ª pasta livre
  `emuMMC/SD00..SD99`, copia BOOT0, BOOT1 (forçados a 4 MiB) e a GPP inteira em
  `emuMMC/SDxx/eMMC/`, em partes de 0xFE000000 bytes (`00`, `01`, …) quando passa de 4 GiB;
  confere espaço livre antes; no fim cria o marcador `file_based` e grava `emummc.ini`
  (`save_emummc_cfg`). OLED: eMMC de 64 GB → precisa de ≈ 58–60 GiB livres (tamanho exato da GPP vem da eMMC) no microSD.
- Interface: `gui_emummc_tools.c` `create_win_emummc_tools()` / `_create_mbox_emummc_create()`.
  Antes de copiar, o Nyx confere bateria (`nyx_emmc_check_battery_enough`, gui.c ≈ 786).

### Leitura da NAND e backup BOOT0/BOOT1/PRODINFO
- `nyx/nyx_gui/frontend/fe_emmc_tools.c` `dump_emmc_selected(type, gui)` (≈ 775):
  destino `backup/<serial da eMMC>/` (`emmcsn_path_impl`).
  - `PART_BOOT` → `BOOT0` e `BOOT1` (tamanho real).
  - `PART_SYSTEM` → **todas** as partições da GPT menos USER, em `backup/<sn>/partitions/`
    (inclui PRODINFO, PRODINFOF, SAFE, SYSTEM ≈ 2,5 GiB…). Não existe "só PRODINFO".
  - Cópia com verificação opcional (`_emmc_sd_copy_verify`, depende de `n_cfg.verification`).
  - Só leitura da eMMC. Backup bruto (cifrado), não precisa de chaves.
- Restaurar: `restore_emmc_selected()` — **o RH Boot não expõe restauração** (fica só no
  Nyx original, em "Avançado").

### Proteções do hekate que ficam
- `bootprotect` (atributo de arquivo da pasta bootloader), aviso de bateria, checagem de
  espaço, verificação de cópia, aviso de microSD removido, avisos de erro da eMMC,
  `autohosoff`, `autonogc` (proteção de fusíveis), `emummc_force_disable` na NAND original.

### O que o hekate NÃO tem
- **Undervolt:** não existe no hekate/Nyx (só o driver do PMIC em `bdk/power/max7762x.c`).
  No pack, o undervolt é do Horizon OC (tabela CUST do `atmosphere/kips/hoc.kip`, campos
  `marikoCpuUVLow/High`, `marikoGpuUV`…, já tratados por `rhpack/tools/patch_hoc_kip.py`), e o
  sysmodule guarda cópia dos valores em `config/horizon-oc/config.ini` (`crc32`,
  `is_first_load`, ver `sd-overlay/rhpack/recuperar-oc/LEIA-ME.txt`).
- **Atualizar firmware:** o hekate não instala firmware. Quem faz é o Daybreak (vem no zip do
  Atmosphère, `switch/daybreak.nro`), rodando dentro do HOS já iniciado.

---

## Plano por etapa (2.1 a 2.7)

### 2.1 — Fork no repositório e build local
**Faz:** copia o código da tag v6.5.6 sem mudanças para `rhpack/apps/rhboot/`
(mantendo `LICENSE`, `README.md`, créditos); cria o script de build do RH Boot e liga no
`build.py`. Primeiro build = hekate idêntico ao oficial, só para provar a cadeia.
**Arquivos:**
- `rhpack/apps/rhboot/**` (novo: código do hekate + `UPSTREAM.txt` com tag/commit).
- `rhpack/apps/rhboot/build_rhboot.py` (novo; caminhos relativos ao próprio arquivo,
  `DEVKITARM` do ambiente — nada de `/home/user/...`; roda igual em `C:\RhOS` via devkitPro/MSYS2).
- `rhpack/build.py` (compila o RH Boot, apaga `rhpack/build` antes, copia `payload.bin`,
  `bootloader/sys/nyx.bin`, `bootloader/sys/*.bso`, `bootloader/update.bin`).
- `rhpack/packages.json` / `packages.lock.json` (item Hekate passa a fornecer só o `res.pak`
  e os demais arquivos de `bootloader/sys/` que o build não gera, do zip oficial, com SHA-256; o `.bin` deixa de vir da release).
- `.gitignore` (pastas `build/` e `output/` do fork).
**Riscos:** versão do devkitARM diferente da usada pelo CTCaer (o binário tem limite de
tamanho — o Makefile confere); `res.pak` só existe no zip oficial; no Windows o build precisa
do devkitPro com MSYS2 (`make`, `python`); o padrão `*.md` da lista "nunca no zip" do
`build.py` bate no `README.md` do hekate se o código-fonte for solto no zip (ver 2.7).

### 2.2 — Identidade do RH Boot e fontes com acento
**Faz:** nome/versão "RH Boot" sem tirar os créditos do hekate; proteção para um hekate
oficial não "atualizar por cima"; glifos Latin-1 para português.
**Arquivos:**
- `Makefile` (`IPL_MAGIC` próprio, p.ex. "RHBT") e `Versions.inc` (só `*_REL`, se precisar).
  Motivo: `bootloader/main.c` `_check_for_updated_bootloader()`/`is_ipl_updated()` executa
  `bootloader/update.bin` se ele tiver o mesmo magic e versão maior — um hekate oficial
  copiado por engano tomaria o lugar do RH Boot. Com magic próprio, o RH Boot ignora e
  regrava o `update.bin` (e o `atmosphere/reboot_payload.bin` com `updater2p=1`).
- `bootloader/main.c` `_nyx_load_run()`: aceitar só o Nyx do RH Boot (mesma versão exata),
  para um `nyx.bin` oficial mais novo não ser carregado no lugar.
- `bdk/libs/lvgl/lv_fonts/rhboot_latin1_20.c` / `_30.c` (novos: só U+00A0–U+00FF, bitmaps
  dentro do binário, ligados às fontes originais com `lv_font_add`) e `nyx/Makefile` (OBJS).
  Não mexe no `res.pak`.
- `nyx/nyx_gui/frontend/gui.c` `_create_tab_about()`: linha "RH Boot, baseado no hekate".
- `rhpack/build.py` / `packages.json`: o `.bin` do hekate oficial (`hekate_ctcaer_*.bin` do zip
  da release) vai **só** para `bootloader/payloads/hekate_oficial.bin`. `payload.bin`,
  `bootloader/update.bin` e `atmosphere/reboot_payload.bin` são sempre o RH Boot.
**Riscos:** magic diferente quebra o "atualizar hekate" normal (é o que queremos, mas vira
regra: atualização só pelo RH Pack); se o usuário abrir o `hekate_oficial.bin`, o hekate oficial
regrava `bootloader/update.bin` e, com `updater2p=1`, o `atmosphere/reboot_payload.bin` com ele
mesmo (o magic "RHBT" é inválido para ele e o código força a troca) — o RH Boot desfaz isso no
boot seguinte (mesma regra, ao contrário), mas um reboot a partir do HOS nesse meio-tempo cai no
hekate oficial; o hekate oficial carrega o `bootloader/sys/nyx.bin` do RH Boot (mesma versão
1.9.5, então funciona; um hekate oficial mais novo recusa um Nyx mais velho e cai no menu de
  texto); fontes a mais aumentam o `nyx.bin` (limite de memória
do Nyx); licença das fontes InterUI (OFL) precisa ir junto; conferir que o `nyx.bin` não
passa do tamanho que o bootloader carrega.

### 2.3 — Tela inicial do RH Boot (LVGL)
**Faz:** ao abrir o Nyx, mostra por cima a tela RH Boot: "NAND original",
"Criar emuNAND" ou "Entrar na emuNAND", caixa "Usar padrão", botão "Avançado".
"Avançado" → "Nyx original" (fecha a tela e mostra as abas normais), "Undervolt",
"Atualizar firmware da emuNAND". Botões grandes para toque; Joy-Con e VOL+/VOL-/POWER.
**Arquivos:**
- `nyx/nyx_gui/frontend/gui_rhboot.c` / `.h` (novos).
- `nyx/nyx_gui/frontend/gui.c`: gancho no fim de `_nyx_main_menu()` (como o
  `home_screen`) e expor `_launch_hos` (hoje `static`).
- `nyx/Makefile` (OBJS).
**Regras:** as entradas são achadas **pelo nome** no `hekate_ipl.ini` (`[NAND original]`,
`[emuNAND]`), não por índice fixo. "Entrar na emuNAND" só aparece se `emummc.ini` tiver
`enabled=1` **e** existirem `<path>/eMMC/00` (ou `BOOT0`) e o marcador `file_based`;
senão aparece "Criar emuNAND". NAND original sempre com `emummc_force_disable=1`.
**Riscos:** o usuário editar o ini e renomear as entradas (mostrar aviso e cair no Nyx
original); tela por cima precisa fechar direito para o Nyx original funcionar; `b_cfg` não
pode ficar com lixo ao voltar ao bootloader.

### 2.4 — "Usar padrão" (autoboot 3 s, VOL- abre o menu)
**Faz:** marcar a caixa grava `autoboot=<índice da entrada escolhida>`, `autoboot_list=0`,
`bootwait=3`; desmarcar grava `autoboot=0`. O bootloader original faz a espera e o VOL-.
A escolha padrão = a última entrada usada pela caixa (NAND original ou emuNAND).
**Arquivos:** `gui_rhboot.c` (usa `create_config_entry()` sem mudá-lo);
`rhpack/sd-overlay/bootloader/hekate_ipl.ini` (texto/ordem final, sem comentários — o Nyx os
apagaria); `rhpack/sd-overlay/bootloader/bootlogo.bmp` opcional (tela da espera, sem código).
**Riscos:** `create_config_entry()` reescreve o arquivo inteiro (perde comentários; se faltar
energia no meio, o ini fica corrompido → o bootloader cai no menu, não trava); autoboot na
NAND original liga o HOS original sem querer (deixar claro na tela qual é o padrão e que
VOL- cancela); texto da espera: o ticker não mostra legenda — avisar "segure VOL-" no
bootlogo.

### 2.5 — "Criar emuNAND" com backup obrigatório
**Faz:** um botão faz, em ordem: (1) confere bateria e espaço livre (≈ 60 GiB + backup);
(2) backup de BOOT0, BOOT1 e PRODINFO em `backup/<sn>/` com verificação ligada, se ainda não
existir; (3) `dump_emummc_file()` sem mudanças; (4) grava `emummc.ini`; (5) volta à tela
com "Entrar na emuNAND".
**Arquivos:**
- `nyx/nyx_gui/frontend/gui_rhboot.c` (fluxo e janela de progresso, reaproveitando
  `emmc_tool_gui_t`).
- `nyx/nyx_gui/frontend/fe_emmc_tools.c`: nova função pública pequena
  `rhboot_dump_prodinfo()` que percorre a GPT e chama o `_dump_emmc_part()` original só na
  partição `PRODINFO` (hoje não há como, o `PART_SYSTEM` copia tudo menos USER) + declaração
  no `.h`. O backup de BOOT0/BOOT1 usa `dump_emmc_selected(PART_BOOT, …)` como está.
**Riscos:** demora (≈ 20–40 min, cartões lentos mais); microSD em exFAT tem risco de
corrupção (o hekate já avisa; recomendar FAT32); falta de espaço no meio da cópia (o Nyx para,
e a pasta `SDxx` incompleta não pode virar `enabled=1` — conferir antes de gravar o ini);
backup **nunca** pode entrar no zip/no git (a lista "nunca no zip" já tem `*boot0*`,
`*boot1*`, `*prodinfo*.bin`); só leitura na eMMC — nenhum caminho de restauração no RH Boot.

### 2.6 — Avançado: Undervolt
**Faz:** escolha de nível (Padrão + até 5) para a CPU do OLED/Lite (Mariko), gravando na tabela
CUST do `atmosphere/kips/hoc.kip`, com as mesmas conferências do `tools/patch_hoc_kip.py`
(CUST única, `custRev 7`, `kipVersion 262`, campos de sanidade). Antes de gravar, copia o kip
para `rhpack/recuperar-oc/hoc.kip.bak`; depois ajusta `config/horizon-oc/config.ini`
(`is_first_load=1`, tira `crc32=`) para o sysmodule reler o kip (ver
`sd-overlay/rhpack/recuperar-oc/LEIA-ME.txt`). Relê o kip e confere o que gravou.
**Arquivos:** `nyx/nyx_gui/frontend/rhboot_uv.c` / `.h` (novos), `gui_rhboot.c`, `nyx/Makefile`.
Não toca no código de energia do hekate.
**Riscos:** **o maior risco do RH Boot.** Nível alto demais → emuNAND trava/reinicia (por
isso só 1 passo da escala por nível e volta fácil ao Padrão); layout do kip muda a cada versão
do Horizon OC (recusar se não bater, nunca "chutar"); o undervolt nunca vale para a NAND
original (o `hoc.kip` só entra na entrada `[emuNAND]`).

### 2.7 — Avançado: Atualizar firmware da emuNAND + pacote final
**Faz (decisão 3):** (1) gera as chaves BIS na RAM (`hos_bis_keygen()`, o mesmo do
`emummc_raw_derive_bis_keys()`; confere lendo o CAL0); (2) monta a partição SYSTEM da **NAND
original** só para leitura (FatFS `DRIVE_BIS`, `bis_write_allowed` desligado) e copia os NCAs de
`SYSTEM:/Contents/registered/` para uma pasta no microSD; (3) apaga as chaves da RAM
(`hos_eks_clear`); (4) liga a emuNAND (entrada `[emuNAND]`) e mostra a linha
**"Firmware copiado. Abra o RH Launcher para instalar."** O RH Boot não abre o Daybreak; a
instalação é do RH Launcher (prompt 5).
Fecha o pack: código-fonte do RH Boot junto (GPLv2), LEIA-ME, revisão das decisões.
**Arquivos:** `nyx/nyx_gui/frontend/rhboot_fw.c` / `.h` (novos; usam `hos/hos.c` e
`nx_emmc_bis` como estão), `gui_rhboot.c`, `nyx/Makefile`; `rhpack/sd-overlay/LEIA-ME.txt`;
`rhpack/build.py` (gera `build/RH-Boot-src-v0.1.zip` do `apps/rhboot`, separado do zip do pack ou
como um único arquivo dentro dele, para não esbarrar no `*.md` da lista "nunca no zip");
`rhpack/packages.json` (tira a nota "Provisório").
**Riscos:** a geração de chaves falha se a NAND original tiver firmware mais novo que o hekate
conhece (`HOS_MKEY_VER_MAX`) → parar com mensagem clara, sem copiar nada; o firmware copiado é
do próprio console e fica só no microSD — nunca no repositório, na nuvem ou no zip (a pasta
`meus-arquivos` do PC não pode recebê-lo; a lista "nunca no zip" já pega `*firmware*` e `*.nca`);
a NAND original pode ser **mais velha** que a emuNAND (seria downgrade) → o RH Boot compara a
geração do package1 (BOOT0 da NAND × `BOOT0` da emuNAND) e recusa se a da emuNAND for maior; a
comparação da versão exata fica com o RH Launcher; espaço livre (≈ 400–700 MB); o firmware tem
de ser suportado pelo Atmosphère/Horizon OC do pack; nada é escrito na NAND original (só leitura
com proteção de escrita do FatFS); manter `autonogc=1`. Nome da pasta de destino no microSD:
`sdmc:/rhpack/firmware-emunand/` (ver D5; **mudou para `sdmc:/switch/rh-launcher/firmware/` em E5-8**).

---

## Decisões do Rholow (16/12/2026)

### D1 — update.bin e payload (entra no 2.2)
- O RH Boot usa a marca própria **"RHBT"** (`IPL_MAGIC` no `Makefile`). Só aceita
  `bootloader/update.bin` com essa marca; o `update.bin` do hekate oficial é ignorado (e
  regravado com o RH Boot).
- `payload.bin` nunca é trocado pelo hekate oficial. O hekate oficial fica **só** em
  `bootloader/payloads/hekate_oficial.bin` (do zip da release oficial, com SHA-256 no lock).
- Para reaplicar num hekate novo: trocar `IPL_MAGIC` no `Makefile`; conferir que
  `is_ipl_updated()` (`bootloader/main.c`) e `pkg3.c` (reboot_payload) ainda comparam o magic;
  conferir a regra do `build.py` que põe o oficial em `bootloader/payloads/`.

### D2 — Undervolt (entra no 2.6)
- **Padrão** = valores gravados no `hoc.kip` pelo prompt 1 (`tools/patch_hoc_kip.py`):
  `marikoCpuUVLow=0`, `marikoCpuUVHigh=0`, `marikoGpuUV=2` (HiOPT), `marikoGpuVmin=610`.
- Cada nível acima sobe **um** passo da escala do próprio Horizon OC, **só na CPU**,
  `marikoCpuUVLow` e `marikoCpuUVHigh` juntos. GPU sempre como no Padrão (HiOPT, vmin 610).
  Nenhum outro campo muda.
- No máximo 5 níveis, ou o topo da escala se for menor. Nenhum valor fora da escala.

**Escala conferida no código da release** (Horizon OC 2.6.2, commit
`2381f85702f9df009c1768f9b5b37ddbaed7bfa3`, o mesmo do `packages.json`):
- Loader (quem aplica): `Source/Atmosphere/stratosphere/loader/source/oc/pcv/pcv_mariko.cpp`
  `CpuVoltDfll()`: `switch (C.marikoCpuUVLow)` com casos 1–12 e `switch (C.marikoCpuUVHigh)`
  com casos 1–12 (0 = sem UV). Ajusta os registradores `tune0/tune1` do DFLL da CPU.
- Interface do Horizon OC: `Source/hoc-clk/overlay/src/ui/gui/misc_gui.cpp:2175-2176`:
  `"CPU Low UV", ValueRange(0, 8, 1)` e `"CPU High UV", ValueRange(0, 12, 1)`.
- Escala usada pelo RH Boot = a menor das duas: Low 0–8, High 0–12, passo 1. O topo comum
  (8) é maior que 5, então ficam **5 níveis**.

**Tabela dos níveis (aprovada pelo Rholow em 16/12/2026 — ver D4):**

| Nível no RH Boot | marikoCpuUVLow | marikoCpuUVHigh | GPU (UV / vmin) | DFLL resultante (tune0_low, tune0_high, tune1_low, tune1_high) |
|---|---|---|---|---|
| Padrão | 0 | 0 | HiOPT / 610 | 0xFFCF, 0x0, 0x12207FF, 0x3FFF7FF (oficial) |
| 1 | 1 | 1 | HiOPT / 610 | 0xFFA0, 0xFFFF, 0x21107FF, 0x0 |
| 2 | 2 | 2 | HiOPT / 610 | 0xFFCF, 0xFFDF, 0x21107FF, 0x27207FF |
| 3 | 3 | 3 | HiOPT / 610 | 0xFFDF, 0xFFDF, 0x21107FF, 0x27307FF |
| 4 | 4 | 4 | HiOPT / 610 | 0xFFFF, 0xFFDF, 0x21107FF, 0x27407FF |
| 5 | 5 | 5 | HiOPT / 610 | 0xFFCF, 0xFFDF, 0x21607FF, 0x27707FF |

(Colunas DFLL só para conferência: o loader aplica primeiro o `switch` do Low e depois o do
High, que sobrescreve `tune0_high`/`tune1_high`.)

**Efeitos colaterais conferidos:** com `marikoCpuUVHigh ≠ 0` o loader (`pcv.cpp:106`) usa o
último item da tabela `marikoCpuDvfsTableSLT` (2805 MHz) como limite da checagem de segurança, e
`CpuFreqVdd()` limita o clock por `CapCpuClock()`, que segue o `marikoCpuMaxClock` do pack
(1963,5 MHz) → **o clock máximo da CPU continua 1963,5 MHz**. Na interface do Horizon OC
(`freq_choice_gui.cpp:148-150`) os avisos de "clock inseguro" passam de 1964 para 2398 MHz (só
aviso). O sysmodule também aplica os mesmos níveis em tempo real (`board_freq.cpp`
`HandleCpuUv()` → `SetDfllTunings`), lendo do `config.ini`, por isso o RH Boot força
`is_first_load=1`. **Mudou na 2.5:** o RH Boot grava o nível no `config.ini` e atualiza o `crc32`
(ver E2.5-2), sem `is_first_load=1`.

### D3 — Atualizar firmware da emuNAND (entra no 2.7)
- O RH Boot só copia o firmware da NAND original para o microSD, liga a emuNAND e mostra
  "Firmware copiado. Abra o RH Launcher para instalar."
- Não abre o Daybreak. A instalação é do RH Launcher (prompt 5).

---

### D4 — Tabela de undervolt aprovada (16/12/2026)
- Aprovados os níveis 1 a 5 da tabela do D2: `marikoCpuUVLow` = `marikoCpuUVHigh` = nível
  (1, 2, 3, 4, 5); GPU sem mudança (HiOPT, vmin 610); Padrão = valores do prompt 1 (0/0).
- Nenhum outro valor pode ser gravado. Num Horizon OC novo, conferir a escala de novo
  (`pcv_mariko.cpp` `CpuVoltDfll()` e `misc_gui.cpp` `ValueRange`) antes de reaplicar.

### D5 — Pasta do firmware copiado (16/12/2026)
- O firmware copiado da NAND original vai para **`sdmc:/rhpack/firmware-emunand/`**
  (no hekate/FatFS: `rhpack/firmware-emunand/` na raiz do microSD). O RH Launcher (prompt 5)
  lê dessa pasta.
- Essa pasta nunca entra no repositório, na nuvem nem no zip.
- **Mudou no prompt 5 (E5-8):** a pasta agora é `sdmc:/switch/rh-launcher/firmware/`, como o
  prompt 5 pede; `firmware.ini` e `pedido-firmware.ini` foram para `switch/rh-launcher/` também.

---

## Etapa 2.1 — Fork e build (16/12/2026)

### E2.1-1 — Fork sem mudança de comportamento
- `rhpack/apps/rhboot/` = `git archive v6.5.6` do CTCaer/hekate (commit 9bd6645), com
  `LICENSE`, `README.md` e o `.gitignore` do hekate (que já ignora `build/`, `output/`,
  `loader/payload_0*.h` e as ferramentas `lz77`/`bin2c`). Nenhum arquivo do hekate mudou.
- Arquivos nossos na pasta: `CLAUDE.md`, `UPSTREAM.txt` (tag, commit, licença, créditos) e
  `build_rhboot.py`. **Para reaplicar num hekate novo:** apagar tudo menos esses três, fazer
  `git archive <tag>` do hekate novo por cima e atualizar `UPSTREAM.txt`.

### E2.1-2 — `build_rhboot.py`
- Roda `make clean` e depois `make -jN` no fork (é o build do próprio hekate: Makefile na raiz
  com `DEVKITARM` no ambiente; o README do hekate não tem seção de compilação). Confere os
  limites do Makefile (payload ≤ 126296 B, descomprimido ≤ 140288 B) e copia `payload.bin`,
  `nyx.bin`, `libsys_lp0.bso` e `libsys_minerva.bso` para `rhpack/build/rhboot/`.
- Sem caminhos fixos: tudo relativo ao arquivo. Acha o devkitARM por `DEVKITARM`, `DEVKITPRO`,
  `/opt/devkitpro/devkitARM` ou `C:/devkitPro/devkitARM`; define `DEVKITPRO` se faltar
  (o `base_rules` precisa). No Windows põe o MSYS2 do devkitPro no PATH. Precisa também de
  `make` e de um `gcc` nativo (as ferramentas `tools/lz` e `tools/bin2c` do hekate).
- Compilado na nuvem com devkitARM **16.1.0** (imagem Docker oficial `devkitpro/devkitarm`,
  baixada pelo espelho `mirror.gcr.io` porque o Docker Hub deu 429 e o devkitpro.org deu 403).
  Tamanhos: payload 110324 B (oficial: 110268 B), descomprimido 134953 B, nyx.bin 472965 B.
  Os binários não são byte a byte iguais aos oficiais (compilador diferente); o código é o mesmo.

### E2.1-3 — `build.py` e `packages.json`
- Item Hekate: o `hekate_ctcaer_*.bin` da release vai para
  **`bootloader/payloads/hekate_oficial.bin`** (reserva, D1). O resto do zip oficial entra como
  antes (`res.pak`, `thk.bin`, `emummc.kipm`, `l4t/`, `res/`). Mudança em relação ao plano: o zip
  inteiro continua sendo instalado e o build sobrescreve o que compila, em vez de filtrar o zip.
- Depois das releases, `instalar_rhboot()` roda o `build_rhboot.py` e grava o RH Boot em
  `payload.bin` e `bootloader/update.bin`, e o Nyx/.bso em `bootloader/sys/`. Os SHA-256
  entram no `packages.lock.json` como item "RH Boot".
- **Plano B:** se o RH Boot não compilar (sem devkitARM, erro de compilação, arquivo faltando
  ou payload grande demais), `payload.bin` = cópia do `hekate_oficial.bin`; `update.bin`, `nyx.bin`
  e `.bso` ficam os do zip oficial (todos da mesma versão). O build mostra um aviso em letras
  grandes depois da etapa e de novo no fim, e grava `build/AVISO-RH-BOOT-NAO-COMPILOU.txt`.
  Testado escondendo o devkitPro: o `payload.bin` do zip saiu idêntico ao oficial (SHA-256 5d45240b…).
- Como voltar ao hekate oficial pelo PC: `rhpack/docs/como-instalar.md`.

---

## Etapa 2.2 — Tela inicial em português (16/12/2026)

O pedido da 2.2 trouxe para cá a tela que o plano punha na 2.3, junto com as letras acentuadas
(que o plano punha na 2.2). O `IPL_MAGIC` "RHBT" (D1) e a linha "RH Boot, baseado no hekate"
na aba "sobre" ficaram para depois: a marca foi feita depois da 2.3 ("D1 aplicada") e a linha
na 2.7 (E2.7-3).

### E2.2-1 — Letras acentuadas sem mexer no `res.pak`
- O Nyx desenha texto com 1 byte por letra (`LV_TXT_UTF8 0` no `bdk/libs/lv_conf.h`) e os bytes
  0xC0..0xF1 já são os símbolos do hekate (`lv_symbol_def.h`). Por isso Latin-1 direto não
  serve (0xE7 "ç" seria o símbolo de cópia). As letras ficam numa faixa livre:
  **0x80..0x98** = `áàâãéêíóôõúçÁÀÂÃÉÊÍÓÔÕÚÇè`.
- `nyx/nyx_gui/frontend/rhboot_fonte_pt.c` (novo, gerado): duas fontes `rhboot_pt_20` e
  `rhboot_pt_30` (8 bpp, bitmaps dentro do `nyx.bin`), ligadas no fim das páginas
  `interui_20`/`interui_30` com `lv_font_add` quando a tela abre. Não muda nenhum arquivo de
  fonte do hekate nem o `res.pak`.
- Gerador: `rhpack/apps/rhboot/rhboot_fonte.py <res.pak> <Inter-UI-Regular.ttf>`. Cada letra =
  a letra-base copiada do `res.pak` oficial (igual ao resto do texto) + só o acento, desenhado
  da Inter UI 2.5 (https://github.com/rsms/inter/releases/tag/v2.5, `Inter-UI-2.5.zip`,
  SHA-256 0a8a7462…7d05e7, licença SIL OFL 1.1 em `rhboot_fonte_pt-OFL.txt`), na escala da
  letra-base. O `res.pak` e o `.ttf` não entram no repositório; o `.c` gerado entra.
- No código o texto é escrito em UTF-8 e passa por `rh_pt()` (gui_rhboot.c), que troca só
  `0xC3 0x80..0xBF` pelos códigos acima. Os símbolos do hekate passam sem mudança.
- **Reaplicar num hekate novo:** se `interui_20.c`/`interui_30.c` ou o `res.pak` mudarem,
  rodar o gerador de novo com o `res.pak` do zip novo. Conferir que 0x80..0x98 continuam livres.

### E2.2-2 — Tela do RH Boot por cima do Nyx
- **Arquivos novos** (`nyx/nyx_gui/frontend/`): `gui_rhboot.c`/`.h` (tela, Joy-Con, leitura do
  ini/emuMMC/versão) e `rhboot_tema.h` (**todas as cores e o logo**: quadrado arredondado
  "RH" na cor de destaque, nome "RH Boot", ícones dos cartões).
- **Ganchos no hekate** (todos com `RH Boot:`):
  - `nyx/Makefile`: `OBJS += gui_rhboot rhboot_fonte_pt`.
  - `gui.c` `_nyx_main_menu()`: depois de montar o menu original, chama
    `rhboot_create_screen()`, menos quando o Nyx abriu no modo USB (`NYX_CFG_UMS`). O menu
    original continua montado embaixo; a barra de status e as linhas do Nyx (camada de cima)
    ficam escondidas enquanto a tela do RH Boot está aberta.
  - `gui.c` `_jc_virt_mouse_read()`: logo depois do botão Capture (print continua igual),
    passa o Joy-Con para `rhboot_jc_input()`. Na tela do RH Boot os botões escolhem direto e
    o cursor virtual não anda. Se outra janela do Nyx estiver por cima (acerto do relógio na
    primeira vez, aviso de microSD), o Joy-Con volta a ser o cursor normal.
  - `gui.c`/`gui.h`: `nyx_launch_entry(idx)` público, que chama o `_launch_hos(idx, 0)`
    original (o mesmo do botão "Launch").
- **Layout (1280x720):** topo com logo e "RH Boot" à esquerda, hora e bateria à direita;
  dois cartões 540x330 lado a lado com ícone (fonte `hekate_symbol_120` do próprio hekate:
  "armazenamento" para a NAND, "átomo" para a emuNAND), título e uma linha; embaixo a caixa
  "Usar padrão" (esquerda) e o botão "Avançado" (direita); rodapé com A Iniciar, X Usar
  padrão, + Avançado e "RH Pack v<versão>". O cartão da emuNAND começa selecionado
  (borda grossa na cor de destaque). A caixa é um botão desenhado (o Nyx não compila o
  `lv_cb` do LVGL).
- **Entradas pelo nome** no `bootloader/hekate_ipl.ini`: `[NAND original]` e `[emuNAND]`,
  contadas como o botão "Launch" e o autoboot contam (só seções `[ ]`, sem o `[config]`).
  Entrada ou ini faltando → aviso "Use Avançado > Nyx original"; nada é gravado.
- **emuNAND existe?** Como o Nyx: `load_emummc_cfg()` (o mesmo `emuMMC/emummc.ini`) com
  `enabled` diferente de 0. Para emuMMC em arquivo (`sector=0`) confere também
  `<path>/eMMC/00`, que o bootloader exige. Sem emuMMC o cartão vira "Criar emuNAND" com a
  linha "Cópia da NAND no microSD, para usar a Atmosphère" (texto nosso; o pedido só deu a
  linha da emuNAND).
- **Botões:** ←/→ (direcional ou analógico, Joy-Con esquerdo ou direito; Lite com o eixo Y
  invertido como no Nyx) escolhem o cartão; A inicia; X = "Usar padrão"; + = "Avançado".
  No "Avançado": A abre "Nyx original", B ou + voltam. Nos avisos: A ou B fecham. Botões que
  já estavam apertados quando a tela abre são ignorados. Toque: tocar num cartão escolhe e
  inicia; a caixa, o botão "Avançado", "Nyx original", "Voltar" e "OK" também.
- **Nesta etapa:** "NAND original" e "Entrar na emuNAND" iniciam as entradas; "Avançado"
  mostra só "Nyx original" (fecha a tela do RH Boot e deixa o Nyx completo, em inglês);
  "Criar emuNAND" e "Usar padrão" mostram "Em breve" (a caixa volta a ficar desmarcada).
- **Versão:** `rhpack/version.json` (novo, `{"nome": "RH Pack", "versao": "0.1"}`). O
  `build.py` copia para `rhpack/version.json` no microSD e para o build se a versão for
  diferente da do `packages.json`. O RH Boot lê `"versao"` do microSD; sem o arquivo mostra
  "RH Pack v?".
- **Conferido no PC** antes do console: o LVGL do hekate e o `gui_rhboot.c` compilados para
  Linux com o `res.pak` oficial, desenhando a tela em imagem (com e sem emuMMC, seleção,
  Avançado, "Em breve", "Nyx original"). O índice iniciado pela NAND original foi 1 (certo
  para o `hekate_ipl.ini` do pack).
- Tamanhos: payload 110324 B (igual à 2.1: o bootloader não mudou), `nyx.bin` 498669 B (+25,7 KB).

---

## Etapa 2.3 — Botão "Criar emuNAND" (16/12/2026)

O pedido da 2.3 trouxe para cá o "Criar emuNAND" que o plano punha na 2.5. Pedido sem
confirmação: os pontos em aberto foram decididos com o padrão mais seguro e estão marcados
**(padrão escolhido)**.

### E2.3-1 — Fluxo
Tocar ou apertar A no cartão "Criar emuNAND" abre a janela **Criar emuNAND**:
- Mostra o tamanho da emuNAND, o espaço livre no microSD e, se faltar, "Faltam X GB" em vermelho.
- Caixa **"Antes, fazer backup de BOOT0, BOOT1 e PRODINFO no microSD"**, que vem marcada
  (toque ou X desmarca).
- Botões "Voltar" (B) e "Iniciar" (A).

"Iniciar" roda em ordem, numa janela com barra de progresso e o aviso
**"Não desligue o console nem tire o microSD até terminar."**:
1. **Backup** (se marcado). Ver E2.3-2.
2. **Espaço livre.** Ver E2.3-3. Se faltar, mostra quanto falta e para; a emuNAND não começa.
3. **Cópia da NAND** com o `dump_emummc_file()` do Nyx, sem mudanças. Ele cria
   `emuMMC/SDxx/eMMC/` (BOOT0, BOOT1, 00, 01…), o marcador `file_based` e grava o
   `emuMMC/emummc.ini` só no fim.
4. **Resultado.** Só vale se o `emummc.ini` aponta para a pasta nova e ela tem `file_based`
   e `eMMC/00`. Então o cartão vira "Entrar na emuNAND", sem reiniciar, e aparece o aviso
   "emuNAND criada".

**Nada formata o microSD:** só o modo "emuMMC em arquivo" (o modo em partição do Nyx, que
formata, não é usado). Na eMMC só há leitura.

### E2.3-2 — Backup de BOOT0, BOOT1 e PRODINFO
- O código de cópia é o do Nyx: `_dump_emmc_part()`, com cópia e conferência.
- O único gancho no hekate é a função `rhboot_dump_emmc_part()`, no fim de
  `fe_emmc_tools.c`, declarada no `.h`. Ela só chama o `_dump_emmc_part()` original, que é
  `static`. Não se usou o `dump_emmc_selected(PART_BOOT)` porque ele não diz qual parte falhou:
  o `res` da BOOT1 apaga o da BOOT0. Também não há tipo que copie só o PRODINFO; o
  `PART_SYSTEM` copia todas as partições menos USER.
- **Lugar:** o mesmo do backup do Nyx:
  - `backup/<número da eMMC>/BOOT0`
  - `backup/<número da eMMC>/BOOT1`
  - `backup/<número da eMMC>/partitions/PRODINFO`
- **Tamanhos:**
  - BOOT0 e BOOT1: `boot_mult << 17`, como o Nyx usa.
  - PRODINFO: o tamanho da partição na GPT.
- **Conferência:** durante o backup, `n_cfg.verification` vai para **2 ("Full")** se estiver
  menor, e volta ao valor do usuário depois. Nada é gravado no `nyx.ini`. São só ~12 MiB.
  **(padrão escolhido)**
- **Backup que já existe** **(padrão escolhido)**:
  - Com o tamanho certo: fica como está e não é copiado de novo. Assim um bom backup antigo
    não é trocado por uma cópia nova que pode falhar.
  - Com outro tamanho: o RH Boot não sobrescreve. Para e pede para conferir pelo PC, ou
    desmarcar o backup.
  - Assim a janela do Nyx "An existing backup has been detected! POWER/VOL" nunca aparece.
- **Se o backup falhar,** a emuNAND não é criada. O aviso mostra as últimas linhas do registro
  do Nyx, em inglês, como "Detalhes".
- O backup nunca entra no git nem no zip: a lista "nunca no zip" do `build.py` já tem
  `*boot0*`, `*boot1*` e `*prodinfo*.bin`.

### E2.3-3 — Espaço livre
- **Conta:** tamanho exato da emuNAND (BOOT0 + BOOT1 de 4 MiB cada, como o
  `dump_emummc_file()` grava, + GPP = `emmc_storage.sec_cnt`) + **folga de 1 GB**
  (`FOLGA_MIB = 1024`). **(padrão escolhido)** A folga cobre a sobra de clusters do FAT32 e
  deixa espaço para o firmware da 2.7 (~0,4–0,7 GB).
- **Quando:** conferido depois do backup, antes da cópia, com o espaço livre lido de novo
  (`f_getfree`). Na janela de confirmação a mesma conta, somando o backup que falta, aparece
  como prévia.
- **Mensagem se faltar:** "Faltam X GB no microSD. A emuNAND precisa de Y GB (NAND + folga
  de 1 GB); livres: Z GB." 1 GB = 1024 MiB, como o Windows mostra.

### E2.3-4 — Proteções extras
Todas **(padrão escolhido)**:
- **Bateria:** se estiver abaixo de **20%** e sem carregador, não começa ("Bateria fraca").
- **Cancelar:** a combinação do Nyx, segurar **VOL+ e VOL-** juntos, continua valendo e está
  escrita na tela. Durante a cópia, toque e Joy-Con não fazem nada.
- **Falha ou cancelamento:** o `emummc.ini` não é gravado, então nada é ativado. O RH Boot
  apaga só o que a cópia deixou na pasta **nova** `emuMMC/SDxx`: BOOT0, BOOT1, 00..99 e as
  pastas, se ficarem vazias. Ele nunca apaga uma pasta com `file_based`. Sem isso, a cópia
  incompleta ocuparia o espaço e a próxima tentativa daria "Falta espaço".
- **Previsão da pasta:** é a mesma conta do Nyx, a primeira `emuMMC/SDxx` que não existe.
- **Tarefa única:** o trabalho roda numa tarefa LVGL de uma vez só
  (`lv_task_create` + `lv_task_once`, como o Nyx faz com o modo USB), fora da leitura do
  toque e do Joy-Con. A tela é redesenhada pelo `manual_system_maintenance()` do próprio
  código do Nyx.
- **Antes de iniciar a emuNAND:** o RH Boot confere se `atmosphere/kips/hoc.kip` existe; se
  faltar, avisa em vez de deixar o hekate parar com erro.

### E2.3-5 — "Entrar na emuNAND" com Horizon OC
- Já era assim desde a 2.2: a entrada `[emuNAND]` do `hekate_ipl.ini` do pack tem
  `kip1=atmosphere/kips/hoc.kip`, `emummcforce=1` e `secmon=atmosphere/exosphere.bin`.
- O ini só tem `[NAND original]` e `[emuNAND]`: não há entrada da emuNAND sem o Horizon OC.
- O `build.py` para com erro se o `hoc.kip` não vier na release do Horizon OC.

### E2.3-6 — Arquivos
- `nyx/nyx_gui/frontend/gui_rhboot.c`: seção "Criar emuNAND", nossa.
- `rhboot_tema.h`: cores da barra e dos avisos.
- `fe_emmc_tools.c` / `.h`: gancho `rhboot_dump_emmc_part()`, marcado `RH Boot:`.
- **Para reaplicar num hekate novo:** conferir que `_dump_emmc_part()`, `dump_emummc_file()`,
  `update_emummc_base_folder()` e `emmcsn_path_impl()` têm a mesma assinatura, e que o
  `emmc_tool_gui_t` tem os mesmos campos.

### E2.3-7 — Conferido no PC
O simulador da 2.2, com stubs da eMMC e do microSD sobre uma pasta, rodou estes casos:

| Caso | Resultado |
|---|---|
| Sucesso | Backup das 3 partes com conferência 2, depois volta para 1. Pasta `SD00` com `file_based`. `emummc.ini` gravado. O cartão vira "Entrar na emuNAND" e o A inicia o idx 2. |
| Falta espaço | Faz o backup, mostra quanto falta e não cria a emuNAND. |
| Falha na cópia | Apaga a pasta incompleta e mostra os detalhes. |
| Cancelamento | Apaga a pasta incompleta. |
| Bateria fraca | Não começa. |
| Backup desmarcado | Copia sem fazer o backup. |
| Backup já existente | Fica como está. |
| Backup com tamanho errado | Não é sobrescrito e a criação para. |
| `hoc.kip` faltando | Mostra o aviso. |

O simulador também achou um erro antes do console: sem `lv_task_once`, a tarefa da cópia
rodaria de novo sem parar.

**Tamanhos:** payload 110324 B (o bootloader não mudou); `nyx.bin` 508005 B (+9,1 KB;
limite 16 MiB).

### D1 aplicada — marca "RHBT" (depois da 2.3)
Estava no plano da 2.2 e ficou para trás; aplicada aqui.
- `Makefile` e `loader/Makefile`: `IPL_MAGIC := 0x54424852 #"RHBT"` (original `0x43544349`
  "ICTC"). O dos dois tem que ser igual: a marca lida no arquivo é a do `loader`.
- `bootloader/main.c` `_launch_payload()`: antes de `is_ipl_updated()`, confere a marca do
  `update.bin`; sem "RHBT" (ou arquivo curto demais) chama com `force=true`. Resultado:
  | `bootloader/update.bin` | o que o RH Boot faz |
  |---|---|
  | RH Boot, mesma versão | nada (igual ao hekate) |
  | RH Boot mais velho | regrava com ele mesmo (igual ao hekate) |
  | RH Boot mais novo | executa (atualização pelo RH Pack) |
  | hekate oficial / outro | **não executa** e regrava com o RH Boot |
  No hekate original, um `update.bin` com outra marca só era ignorado; agora também é trocado.
- `atmosphere/reboot_payload.bin`: sem mudança de código. Com `updater2p=1` (está no
  `hekate_ipl.ini` do pack) o RH Boot já regrava qualquer arquivo sem a marca dele.
- Conferido no zip: marca "RHBT" no offset 0x118 de `payload.bin` e `bootloader/update.bin`;
  `bootloader/payloads/hekate_oficial.bin` continua "ICTC". Payload 110396 B.
- O `_nyx_load_run()` aceitar só o Nyx da mesma versão ficou para depois da D1 e foi feito na
  2.4 (E2.4-5).
- Para reaplicar num hekate novo: trocar `IPL_MAGIC` nos dois Makefiles e refazer o trecho de
  `_launch_payload()` (procure "RH Boot (D1)").

---

## Etapa 2.4 — Caixa "Usar padrão" (16/12/2026)

Pedido: a caixa marcada, junto com uma opção, grava o autoboot dessa opção no
`hekate_ipl.ini` com 3 s de espera. Com padrão salvo, a tela mostra só "Iniciando <opção> em
3..." e liga. Durante a contagem, VOL- (o botão do hekate, confirmado na 2.0) abre o menu.
Caixa desmarcada + escolher uma opção desliga o autoboot.

### E2.4-1 — Menu: quando o ini é gravado (`gui_rhboot.c`)
- Marcar ou desmarcar a caixa (toque ou X) **só muda a tela**. O ini é gravado quando uma opção
  é iniciada (cartão ou A), logo antes de `nyx_launch_entry()`:
  - marcada → `autoboot=<índice da entrada>`, `autoboot_list=0`, `bootwait=3`;
  - desmarcada → `autoboot=0` (o `bootwait` fica como está).
- Grava com `create_config_entry()` do Nyx, **sem mudá-lo** (mesmo caminho do botão "Save" de
  Options). Só reescreve o arquivo quando algo muda (escolher de novo o mesmo padrão não grava).
- Se a gravação falhar, mostra "Não consegui gravar o padrão…" e **não inicia**, para o
  usuário não achar que o padrão ficou salvo. Os valores antigos de `h_cfg` voltam.
- **Padrão razoável (anotado):** "Criar emuNAND" com a caixa marcada não grava nada (não é
  iniciar uma opção). Depois de criada, o cartão vira "Entrar na emuNAND" e, ao entrar com a
  caixa marcada, o padrão é gravado.
- Ao abrir o menu (ex.: depois de VOL- na contagem), a caixa aparece marcada e o cartão do
  padrão selecionado quando `autoboot` aponta para `[NAND original]` ou `[emuNAND]` (e, para a
  emuNAND, ela existe). Autoboot apontando para outra entrada (feito no Nyx original) aparece
  como caixa desmarcada; só é trocado se o usuário iniciar algo pelo menu do RH Boot.
- Com a caixa marcada aparece ao lado a linha "Liga sozinho em 3 s. Segure VOL- para voltar
  aqui." (**padrão razoável:** sem ela não há como descobrir o VOL-).
- O "Em breve" saiu do código: era o último uso (`_em_breve` apagada).

### E2.4-2 — Bootloader: tela da contagem (`bootloader/main.c`, `bootloader/gfx/gfx.c`/`.h`)
- O hekate mostra o logo (ou `bootlogo.bmp`) com a barrinha do `render_ticker`. Para a tela
  ficar só com o texto pedido, foi preciso mexer no bootloader (a 2.0 previa só o ini, mas o
  logo do hekate não mostra texto). Mudança mínima, num bloco só, **antes** do bloco original
  do logo em `_auto_launch()`:
  - autoboot normal (ligou o console): `_rh_contagem()` mostra "Iniciando <nome da seção> em
    N..." e "Segure VOL- para abrir o menu", conta de N até 1 (N = `bootwait`, com a mesma trava
    `> 20 → 3` do hekate) e lê `btn_read_vol() == BTN_VOL_DOWN` a cada 10 ms, **a mesma regra
    do `render_ticker`** (só VOL- sozinho). Cancelou → `goto out` → menu, como no original.
  - depois, `boot_wait = 0`, então o bloco do logo do hekate não roda.
  - L4T (`special_path == -1`) e `BOOT_CFG_FROM_LAUNCH` (logs ligados no Nyx) ficam com o
    comportamento original.
  - **Padrão razoável (anotado):** opção escolhida no menu (b_cfg com `BOOT_CFG_AUTOBOOT_EN`)
    não espera: mostra só "Iniciando <opção>..." e liga. No hekate original ela esperava o
    `bootwait` com o logo; com `bootwait=3` no ini, toda escolha no menu levaria 3 s à toa.
    A checagem final de VOL- do hekate (`bootwait=0`) continua lá.
- Texto: o framebuffer do bootloader é de pé (720x1280). `gfx_rh_texto_land()` (nova, em
  `gfx.c`) desenha "deitado" com a fonte 8x8 do próprio hekate ampliada (4x o título, 2x a
  dica): ponto (x, y) da tela vista na horizontal → `fb[(1279 - x) * 720 + y]`, a mesma
  rotação que o `README_BOOTLOGO.md` pede para o `bootlogo.bmp` (paisagem girada 90° no
  sentido anti-horário). Só ASCII: os nomes das entradas (`NAND original`, `emuNAND`) não têm
  acento.
- Cores do `rhboot_tema.h` (o mesmo arquivo do Nyx; `main.c` inclui
  `../nyx/nyx_gui/frontend/rhboot_tema.h`): fundo `RH_COR_FUNDO`, texto `RH_COR_TEXTO` e
  `RH_COR_TEXTO_2`.
- `bootlogo.bmp` não é mais usado nas entradas HOS (continua valendo para L4T).

### E2.4-3 — Conferido no PC
- Simulador (LVGL do hekate + `gui_rhboot.c`, como na 2.3):
  - sem padrão → marca → inicia emuNAND: grava `autoboot=2, autoboot_list=0, bootwait=3`;
  - sem padrão → marca → NAND original: grava `autoboot=1`;
  - padrão NAND salvo: menu abre com a caixa marcada e o cartão NAND selecionado; desmarca e
    inicia → grava `autoboot=0`;
  - padrão emuNAND salvo, desmarca e inicia → `autoboot=0`;
  - caixa marcada + "Criar emuNAND" → nada gravado.
- Tela da contagem: desenhada no PC com a fonte do `gfx.c` e a mesma conta de rotação.
- Build: `build.py` rc=0, sem avisos novos; `payload.bin` 111596 bytes com "RHBT" em 0x118
  (`update.bin` igual).
- **Não testado no console:** contagem, VOL-, a orientação real do texto e o aviso do Nyx trocado.

### E2.4-5 — Nyx de outra versão não é carregado (item do plano da 2.2)
- `bootloader/main.c` `_nyx_load_run()`: o hekate já avisava "Old Nyx GUI found!" para Nyx
  **mais velho** e seguia (sem mudança). Agora um Nyx de versão **diferente e mais nova** (ex.: a
  pasta `bootloader` de um hekate oficial novo copiada por cima) **não é carregado**: a tela
  mostra "Arquivo trocado: bootloader/sys/nyx.bin… Copie o RH Pack para o microSD de novo." e,
  depois de um botão, o bootloader cai no menu de texto do próprio hekate (o caminho normal
  quando o Nyx não carrega; dá para iniciar entradas e desligar por ele).
- **Limite:** o `nyx.bin` do hekate oficial da **mesma** versão (6.5.6 / Nyx 1.9.5) tem o mesmo
  número e continua sendo carregado (abre o Nyx sem a tela do RH Boot). Diferenciar exigiria uma
  marca no `nyx.bin`; fica anotado, sem mudança.
- Texto só em ASCII (sem acentos), porque a fonte do bootloader não tem acentos.

### E2.4-4 — Para reaplicar num hekate novo
1. `bootloader/gfx/gfx.c`/`.h`: copiar `gfx_rh_texto_land()` (usa só `_gfx_font` e `gfx_ctxt`).
2. `bootloader/main.c`: o bloco "RH Boot (plano 2.2)" em `_nyx_load_run()`; o `#include` do
   `rhboot_tema.h`, as funções `_rh_tela_iniciando()`/
   `_rh_contagem()` antes de `_auto_launch()` e o bloco "RH Boot (2.4)" logo depois de
   `char *special_path = ini_check_special_section(cfg_sec);`. Conferir se o hekate novo ainda
   usa `btn_read_vol() == BTN_VOL_DOWN` no `render_ticker`.
3. `gui_rhboot.c` não depende do hekate além de `h_cfg` e `create_config_entry()`.

## Etapa 2.5 — Avançado > Undervolt (16/12/2026)

Pedido do Rholow (16/12/2026), feito nesta etapa; no plano acima era a "2.6". Overclock e
undervolt valem **só na emuNAND**: o `hoc.kip` só entra na entrada `[emuNAND]`
(`kip1=atmosphere/kips/hoc.kip`); a `[NAND original]` usa `stock=1` e `emummc_force_disable=1`,
sem kip. Nada disso mudou.

### E2.5-1 — Undervolt ligado desde o primeiro boot (conferido, sem mudança)
- O `build.py` já grava o `hoc.kip` com `tools/patch_hoc_kip.py`: GPU HiOPT (`marikoGpuUV=2`),
  vmin 610, CPU sem undervolt (`marikoCpuUVLow = marikoCpuUVHigh = 0`) = **Padrão** da tabela D2/D4.
  Conferido no `build/pack/atmosphere/kips/hoc.kip` com `patch_hoc_kip.py --so-ler`.
- Um único `hoc.kip` para OLED e Lite (os dois são Mariko). O `config/horizon-oc/config.ini` do
  `sd-overlay` não tem seção de perfil → clocks de fábrica (perfil "Original" do RH Perfis) e não
  tem `is_first_load` nem `crc32` → no primeiro boot o sysmodule lê o kip ("Horizon OC has been
  installed").

### E2.5-2 — Onde o nível é gravado (conferido no código do Horizon OC 2.6.2, commit 2381f857)
- **`atmosphere/kips/hoc.kip`, tabela CUST:** quem aplica o undervolt no boot é o loader
  (`pcv_mariko.cpp` `CpuVoltDfll()`), lendo a tabela de dentro do kip. Só mudam os 8 bytes de
  `marikoCpuUVLow`/`marikoCpuUVHigh` (offsets 160 e 164 a partir do "CUST", iguais ao
  `patch_hoc_kip.py`).
- **`config/horizon-oc/config.ini`, seção `[values]`:** o sysmodule guarda ali uma cópia
  (`mariko_cpu_uv_low`, `mariko_cpu_uv_high`, nomes de `common/include/hocclk/config.h`) e o
  `crc32` do kip em decimal (`crc32.cpp`, CRC32 padrão; `config.cpp` lê com `strtoul` e não escreve
  valores iguais ao padrão do código, que é 0). Em `kip.cpp` `GetKipData()`: `crc32` igual → relê o
  kip para o config; `crc32` diferente (e `is_first_load=0`) → **grava o config no kip**, o que
  desfaria o nível. Por isso o RH Boot grava o kip **e** o config: tira `crc32`,
  `mariko_cpu_uv_low` e `mariko_cpu_uv_high` da `[values]` e põe os novos logo depois de
  `[values]` (nível 0 = sem as duas chaves). O resto do arquivo (perfis `[A111…]` etc.) fica igual.
- **Padrão razoável (anotado):** não usa `is_first_load=1` (o caminho do LEIA-ME de recuperação),
  porque ele faz o Horizon OC mostrar "Horizon OC has been installed" a cada troca de nível; com o
  `crc32` certo o sysmodule aceita o kip sem aviso.
- Sem `config.ini` no microSD: só grava o kip (o sysmodule faz a primeira carga lendo o kip).

### E2.5-3 — Conferências antes de gravar (`rhboot_uv.c`)
- Tabela CUST única, inteira no arquivo, `custRev=7`, `kipVersion=262`, os campos de sanidade do
  `patch_hoc_kip.py` e a GPU da tabela (HiOPT, vmin 610); UV gravado dentro da escala do Horizon
  OC (0..12). Se não bater, mostra o motivo e não muda nada (aponta para o
  `rhpack/recuperar-oc/LEIA-ME.txt`).
- Só grava valores da tabela D2/D4 (`rh_uv_gravar()` recusa nível fora de 0..5).
- Antes de mexer, copia o kip para `rhpack/undervolt/hoc.kip.bak`. Grava só os 8 bytes, relê o
  arquivo inteiro e confere (8 bytes novos, resto idêntico). Se falhar, devolve o kip inteiro.
- `config.ini`: grava em `config.ini.rhboot`, relê e confere, apaga o antigo e renomeia. Se o
  config falhar, o kip volta como estava (senão o Horizon OC desfaria o nível).
- Só no Switch com chip novo (`h_cfg.t210b01`); no Erista mostra "só para OLED e Lite". Sem
  emuNAND, pede para criar primeiro.

### E2.5-4 — Tela e níveis (`gui_rhboot.c`)
- Avançado agora tem 2 itens: "Nyx original" e "Undervolt" (direcional cima/baixo, A abre, B volta).
- Lista: Padrão (0/0) e Níveis 1 a 5, cada um com "CPU Low N / High N, GPU HiOPT" e o estado:
  "Em uso" (o que está no kip), "Estável", "Testar" (o próximo), "Travou, testar de novo" ou
  "Bloqueado". **Um nível por vez:** liberados = Padrão, os já confirmados e o seguinte.
  Bloqueado mostra "Bloqueado: confirme antes o nível N como estável."
- Escolher o nível que já está no kip só inicia a emuNAND. Escolher o Padrão ou um nível já
  confirmado grava e inicia, sem teste. Escolher o próximo nível abre "Testar o nível N" (explica
  o que fazer se travar: segurar POWER 12 s e ligar de novo) → "Testar e iniciar".
- Iniciar a emuNAND daqui não mexe no "Usar padrão" (fora o teste, ver E2.5-5).

### E2.5-5 — Nível em teste e a pergunta
- Estado em **`sdmc:/rhpack/undervolt.ini`** (`[undervolt]`: `estavel`, `teste`, `anterior`,
  `travou`, `autoboot_on`, `autoboot`, `autoboot_list`, `bootwait`). Não vai no zip; sem o
  arquivo = nada confirmado. O nível em uso é sempre lido do kip (copiar o pack de novo volta o
  kip para o Padrão e a lista mostra isso).
- Ao testar, em ordem: grava o estado (`teste=N`, `anterior`, autoboot de antes) → desliga o
  autoboot (`autoboot=0` com `create_config_entry()`) → grava o nível → inicia a emuNAND.
  Se um passo falhar, desfaz os anteriores e mostra o erro.
- No boot seguinte o autoboot está desligado, então o Nyx abre e o RH Boot mostra por cima de
  tudo **"O nível N ficou estável?"** com "Sim, ficou estável" e "Não, travou" (sem "B": precisa
  responder). **Padrão razoável:** a seleção começa no "Não" (voltar é sempre seguro).
  - Sim: `estavel=N` (libera o N+1).
  - Não: grava o `anterior` no kip e no config (o último nível confirmado, ou o Padrão) e marca
    `travou=N`. Se a gravação falhar, mostra o erro e a pergunta volta no próximo boot.
  - Depois: religa o autoboot com os valores de antes **só se ele estava ligado**, e a caixa
    "Usar padrão" e o cartão voltam a mostrar o padrão.
- `anterior` = nível em uso se já confirmado; se o kip tinha um valor fora da tabela (mexido no
  Horizon OC), volta para o último nível confirmado.

### E2.5-6 — Conferido no PC
- Simulador (LVGL do hekate + `gui_rhboot.c` + `rhboot_uv.c` com o `hoc.kip` real do build e um
  `config.ini` com `crc32`, `is_first_load=0` e uma seção de perfil):
  1. autoboot=2 → Avançado > Undervolt > Nível 1 > Testar: `undervolt.ini` com `teste=1`,
     `autoboot_on=1`, `autoboot=2`; ini com `autoboot=0`; kip com UV 1/1 (só 2 bytes diferentes do
     original, `.bak` igual ao original); config com `crc32` = CRC32 real do kip novo e as duas
     chaves; perfil intacto; inicia a entrada 2.
  2. Boot seguinte: pergunta aparece; Sim → `estavel=1`, `autoboot=2` de volta.
  3. Nível 2 testado; Não → kip volta para 1/1, `travou=2`, `crc32` certo, autoboot religado.
  4. Nível 3 bloqueado mostra o aviso; Padrão → kip igual byte a byte ao original, chaves de UV
     fora do config, `crc32` certo.
- Build: `build.py` rc=0, sem avisos novos.
- **Não testado no console:** o undervolt de verdade, a pergunta depois de travar e o Horizon OC
  aceitando o `config.ini` gravado.

### E2.5-7 — Para reaplicar num hekate ou Horizon OC novo
- Arquivos: `nyx/nyx_gui/frontend/rhboot_uv.c` / `.h` (novos), `gui_rhboot.c` (Avançado,
  Undervolt, pergunta), `nyx/Makefile` (`rhboot_uv` no `OBJS`). Nenhum arquivo do hekate mudou
  nesta etapa.
- Horizon OC novo: conferir de novo a escala (D4), o layout da CUST (`patch_hoc_kip.py`,
  `CUST_REV`/`KIP_VERSION` e offsets em `rhboot_uv.c`), os nomes das chaves e o `crc32` em
  `config.h`/`config.cpp`/`crc32.cpp` e a regra do `GetKipData()` em `kip.cpp`.

## Etapa 2.6 — Avançado > Atualizar firmware da emuNAND (16/12/2026)

O RH Boot **só copia** o firmware da NAND original para o microSD; quem instala na emuNAND é o
RH Launcher (estilo Daybreak). Nada de firmware é baixado, nem fica no repositório ou no zip: a
cópia sai do próprio console e vai para `sdmc:/rhpack/firmware-emunand/`.
**Desde o prompt 5 (E5-8) os caminhos desta etapa são outros:** `rhpack/firmware-emunand*` →
`switch/rh-launcher/firmware*` (`firmware.tmp/`, `firmware.ini`) e `rhpack/pedido-firmware.ini`
→ `switch/rh-launcher/pedido-firmware.ini`. O texto abaixo ficou como foi escrito.

### E2.6-1 — Fluxo (`rhboot_fw.c` `rh_fw_copiar()`)
1. Lê o `emummc.ini`: precisa de emuNAND **em arquivos** (`emummc/…/eMMC/00`); emuNAND em
   partição é recusada (o RH Boot só cria em arquivos, E2.3).
2. Lê o package1 do BOOT0 da NAND original e confere com `pkg1_identify()` e o fuse de keygen
   (`fuse_read_odm_keygen_rev()` ≤ `HOS_MKEY_VER_MAX`+1). Desconhecido → **para sem copiar**:
   "O firmware da NAND original (package1 de AAAAMMDD) é mais novo do que o RH Boot conhece
   (hekate 6.5.6, até o 23.x). Nada foi copiado. Espere uma versão nova do RH Pack."
3. Gera as chaves BIS **só na RAM** (`hos_bis_keygen()`, keyslots do SE) com o console de texto
   do hekate mudo (`gfx_con.mute`), para as chaves não irem para a tela/log. Deriva a chave do
   cabeçalho dos NCAs (keyslots 8/9).
4. Monta a SYSTEM da NAND original (`bis:`) com **proteção contra escrita** (o `diskio` do Nyx
   devolve `RES_WRPRT` e `nx_emmc_bis_write_block()` também recusa com o gancho ligado) e lê a
   versão; depois monta a SYSTEM da emuNAND do mesmo jeito e lê a versão dela.
5. Compara (E2.6-3), lista e confere os NCAs de `Contents/registered`, confere o espaço livre,
   copia para `rhpack/firmware-emunand.tmp/` (passo 1 de 2), desmonta, **apaga as chaves**
   (keyslots 0..10), confere cada arquivo por SHA-256 (passo 2 de 2), renomeia para
   `rhpack/firmware-emunand/` e grava `rhpack/firmware-emunand.ini`.
6. Tela final: **"Firmware copiado. Abra o RH Launcher para instalar."** com a versão copiada e a
   da emuNAND, e "Iniciando a emuNAND em 3 s..." + botão "Iniciar agora". **Padrão razoável:**
   a contagem de 3 s existe porque, depois que o Horizon começa, a mensagem não aparece mais.
   Inicia a entrada `[emuNAND]` do `hekate_ipl.ini` (com o `hoc.kip`).
- Em qualquer saída (erro, recusa, cancelamento): desmonta, apaga a pasta `.tmp`, apaga as chaves
  e fecha a eMMC. Nunca grava na NAND original nem na emuNAND.
- Antes de começar (`gui_rhboot.c` `_fw_pode()`): emuNAND criada, entrada `[emuNAND]` e
  `hoc.kip` presentes, bateria ≥ 20% ou carregador ligado (mesma regra do Criar emuNAND).
- **Cancelar:** segurar VOL+ e VOL- juntos durante a cópia ou a conferência (a pasta `.tmp` é
  apagada).

### E2.6-2 — Chaves e cabeçalho dos NCAs
- **Gancho no hekate** (`nyx/nyx_gui/hos/hos.c` / `.h`): `hos_rh_nca_header_keys(ks_crypt,
  ks_tweak)`, logo antes de `hos_dump_cal0()`. Acha a master key 0 pela corrente `mkey_vectors`
  (igual ao `hos_bis_keygen()`), faz `kek = unwrap(mkey0, aes_kek_generation_source)`,
  `unwrap(header_kek_source)`, `unwrap(aes_key_generation_source)` e decifra os 32 bytes do
  `header_key_source`. Fontes conferidas no TegraExplorer (`key_sources.inl`) e no Atmosphère
  (`fssrv_nca_crypto_configuration.cpp`):
  `header_kek_source = 1F12913A4ACBF00D4CDE3AF6D523882A`,
  `header_key_source = 5A3ED84FDEC0D82631F7E25D197BF5D0 1C9B7BFAF628183D71F64D73F150B9D2`.
- Cabeçalho do NCA = AES-XTS, setor 0x200, tweak "Nintendo" (número do setor big-endian). Usa
  `se_aes_crypt_xts_sec_nx()` (XTS padrão, o mesmo do BIS). **Não** usa `se_aes_crypt_xts()`
  do bdk: ele multiplica o tweak em big-endian (não é XTS padrão; o hekate nem o usa).
- Confere a magia `NCA3` em 0x200; tipo de conteúdo em 0x205 (1 = Meta).
- Keyslots apagados no fim: **0..10** (BIS 0–5, master key 7, cabeçalho 8/9 e os de trabalho).
  Os 11..15 (do hardware/TSEC) ficam como o hekate deixa.

### E2.6-3 — Versões e recusas
- **Como lê a versão** (o mesmo método do `FirmwareDump.te` do TegraExplorer): no save do ncm
  `bis:/save/8000000000000120`, procura o id do título `0100000000000809` (SystemVersion) em
  bytes (`09 08 00 00 00 00 00 01`), versão = u32 LE em +8, tipo em +12 tem de ser 2
  (SystemData). Fica com o **maior** valor achado. Formato: `maior<<26 | menor<<20 | patch<<16`.
- **Limite (anotado):** se o save tiver uma entrada velha com versão maior (por exemplo, NAND
  original que já levou downgrade), a versão lida sai maior que a real. É o mesmo limite do
  TegraExplorer; não acontece num console que só atualizou.
- emuNAND **mais nova** que a NAND original → recusa (downgrade), explicando "Atualize a NAND
  original primeiro (online, sem CFW)". Mesma versão → "Nada a copiar". Só copia quando a NAND
  original é mais nova (o patch conta: 20.1.2 > 20.1.1).
- Firmware desconhecido (E2.6-1, passo 2) → para antes de gerar qualquer chave de NCA e antes de
  apagar qualquer coisa.

### E2.6-4 — O que é copiado e como
- Todos os NCAs de `SYSTEM:/Contents/registered` (a pasta inteira do firmware, como o "Dump
  Firmware" do TegraExplorer). NCA guardado como pasta (bit de arquivo, partes `00`, `01`, …) é
  juntado num arquivo só. Arquivos que não são `.nca` são ignorados.
- **Nomes no estilo Daybreak** (conferido em `sysupdater_service.cpp` do Atmosphère): pasta
  plana, meta = `<id>.cnmt.nca`, o resto = `<id>.nca`. Precisa de pelo menos 1 meta, senão para.
- **Conferência:** o id do NCA é o começo do SHA-256 do arquivo inteiro; cada cópia é relida do
  microSD e o SHA-256 tem de bater com o nome. Tamanho também é conferido.
- **Pasta temporária:** copia em `rhpack/firmware-emunand.tmp/` e só no fim renomeia. **Padrão
  razoável (anotado):** a pasta antiga `rhpack/firmware-emunand/` e o `.ini` antigo são apagados
  antes de copiar (assim o espaço conta para a cópia nova); se a cópia falhar ou for cancelada,
  a cópia antiga se perde — ela sempre pode ser refeita da NAND original.
- **Espaço:** livres + pasta antiga + `.tmp` antiga ≥ tamanho do firmware + 32 MB de folga.
  Senão: "Falta espaço no microSD: o firmware precisa de X, livres Y. Nada foi copiado."
- `rhpack/firmware-emunand.ini` (para o RH Launcher):
  ```
  # Firmware copiado da NAND original pelo RH Boot. O RH Launcher instala na emuNAND.
  [firmware]
  versao=20.1.0
  versao_num=1343225856
  emunand_antes=19.0.1
  pkg1=20250206
  pasta=rhpack/firmware-emunand
  arquivos=…
  cnmt=…
  bytes=…
  ```
  `versao_num` em decimal no formato da E2.6-3. O RH Launcher deve recusar instalar se a pasta não
  existir, se o `.ini` faltar ou se a emuNAND já estiver em `versao`.

### E2.6-5 — Leitura da emuNAND e gancho no BIS
- A emuNAND em arquivos é lida direto do microSD: `<caminho>/eMMC/00` tem a GPP (GPT no setor 1);
  a tabela de clusters do FatFS (`f_lseek(CREATE_LINKMAP)`) dá o setor de cada pedaço e
  `sdmmc_storage_read(&sd_storage, …)` lê em bruto. Funciona com o arquivo fragmentado. Só
  leitura.
- **Gancho no bdk** (`bdk/storage/nx_emmc_bis.c` / `.h`, linhas `// RH Boot (2.6)`): ponteiro
  `nx_emmc_bis_rh_read` (NULL = comportamento original). Ligado, as leituras do BIS (`normal` e
  `cached`) vão para ele em vez da eMMC, e `nx_emmc_bis_write_block()` recusa qualquer escrita.
  Assim o mesmo código de chaves/BIS do hekate lê a SYSTEM da emuNAND.

### E2.6-6 — Modo automático (pedido do RH Updater)
- **Arquivo:** `sdmc:/rhpack/pedido-firmware.ini`. **Formato:**
  ```
  # Pedido de cópia do firmware para a emuNAND (criado pelo RH Updater)
  [pedido]
  acao=copiar-firmware
  origem=rh-updater
  ```
  Só `[pedido]` com `acao=copiar-firmware` é obrigatório; outras chaves (`origem`, etc.) e
  comentários `#` são aceitos e ignorados. O RH Updater deve gravá-lo e reiniciar o console.
- **Bootloader** (`bootloader/main.c`, depois de `skip_list:`, linhas `// RH Boot (2.6)`): no boot
  normal, se o arquivo existe, ignora o autoboot e abre o menu (Nyx). Boot vindo de uma entrada
  escolhida no menu (`BOOT_CFG_FROM_LAUNCH`) ou de autoboot forçado não é afetado.
- **Nyx:** ao abrir o RH Boot, lê o pedido e **apaga o arquivo antes de copiar** (válido ou não),
  para que um travamento no meio não vire um laço de reinícios. Válido → abre direto "Atualizando
  o firmware (pedido do RH Updater)", copia sem nenhum toque e, no fim, mostra a mesma tela de
  sucesso e inicia a emuNAND sozinho depois de 3 s. Inválido → aviso "não é um pedido de cópia…
  Foi apagado." e fica no menu.
- Erro ou recusa no modo automático → mostra o motivo + "O pedido do RH Updater foi apagado." e
  fica no menu (não inicia nada sozinho).
- Se houver uma pergunta do Undervolt pendente (E2.5-5), ela vem primeiro; a cópia automática
  começa depois da resposta e do OK.

### E2.6-7 — Conferido no PC
- **Lógica** (`rhboot_fw.c` real + `ff.c`, `diskio.c` do Nyx, `nx_emmc_bis.c` com o gancho e o
  `ini.c` do bdk, compilados em 32 bits no PC; SE simulado em software; **só chaves de teste
  falsas**, nenhuma chave de console): imagens geradas com NCAs cifrados em XTS padrão, saves do
  ncm, SYSTEM FAT32 cifrada como BIS, GPT, BOOT0 e um microSD com o `00` da emuNAND em 13 pedaços.
  - Sucesso (NAND 20.1.0, emu 19.0.1): pasta igual à esperada byte a byte, NCA em partes juntado,
    `.cnmt.nca` certo, arquivo não-NCA ignorado, pasta antiga substituída, `.ini` certo, keyslots
    0..10 zerados, **0 escritas na NAND** (SHA-256 da imagem igual antes e depois).
  - Recusas: emu 21.0.0 e 20.1.1 > 20.1.0 (downgrade); mesma versão; package1 20270101;
    keygen 24 (23 passa); emuNAND em partição; pouco espaço ("precisa de 36 MB, livres 25 MB").
  - Erros: NCA corrompido (SHA-256 não confere, `.tmp` apagada); chave de cabeçalho errada;
    cancelamento a 50%. Em todos: NAND intacta e keyslots zerados.
  - Pedido: sem arquivo, válido, com comentário e espaços, `acao=outra`, lixo.
- **Tela** (simulador com o LVGL do hekate e o `gui_rhboot.c`): Avançado com 3 itens, confirmação,
  barra nos 2 passos, tela final com contagem e início da entrada `[emuNAND]`; telas de recusa;
  pedido automático sem toque; pedido + pergunta do Undervolt; pedido inválido.
- Build: `build.py` rc=0, sem avisos nos arquivos novos ou mudados.
- **Não testado no console:** a derivação das chaves reais (BIS e cabeçalho), o layout real do
  save do ncm, o tempo da cópia com um firmware de verdade (~300–600 MB), o Erista (TSEC) e o
  gancho do bootloader.

### E2.6-8 — Para reaplicar num hekate novo
- Arquivos novos: `nyx/nyx_gui/frontend/rhboot_fw.c` / `.h`. `nyx/Makefile` (`rhboot_fw` no
  `OBJS`). Mudanças em `gui_rhboot.c` (Avançado, telas do firmware, pedido no fim do
  `rhboot_create_screen()`).
- Ganchos em arquivos do hekate: `hos.c`/`hos.h` (`hos_rh_nca_header_keys`),
  `bdk/storage/nx_emmc_bis.c`/`.h` (`nx_emmc_bis_rh_read`), `bootloader/main.c` (pedido).
- hekate novo: conferir `hos_bis_keygen()`, `mkey_vectors`, `gen_kekseed`/`gen_keyseed`,
  `HOS_MKEY_VER_MAX`, a tabela do `pkg1_identify()` (o texto "até o 23.x" em `rhboot_fw.c`
  acompanha a última entrada), `se_aes_crypt_xts_sec_nx()` e a leitura do BIS.

## Etapa 2.7 — Revisão final do RH Boot e pacote (16/12/2026)

Pedido: revisar o RH Boot inteiro contra este arquivo, corrigir o que faltasse sem pedir
confirmação, fechar licença/créditos/código-fonte no zip e escrever `docs/testes.md`.

### E2.7-1 — Cada mudança no hekate está registrada (revisão)
Comparado o fork com o commit da 2.1 (`6df01cf`, hekate v6.5.6 sem mudanças):
`git diff 6df01cf HEAD -- rhpack/apps/rhboot`. São **14 arquivos do hekate com ganchos** e
14 arquivos nossos (lista no `UPSTREAM.txt`). Todo trecho mudado tem o comentário "RH Boot".

| Arquivo do hekate | Gancho | Registro |
|---|---|---|
| `Makefile`, `loader/Makefile` | `IPL_MAGIC` "RHBT" | D1 aplicada |
| `bootloader/main.c` | marca do `update.bin` em `_launch_payload()` | D1 aplicada |
| `bootloader/main.c` | Nyx de outra versão em `_nyx_load_run()` | E2.4-5 |
| `bootloader/main.c` | `_rh_tela_iniciando()`/`_rh_contagem()` e bloco do autoboot | E2.4-2 |
| `bootloader/main.c` | pedido do firmware depois de `skip_list:` | E2.6-6 |
| `bootloader/gfx/gfx.c` / `.h` | `gfx_rh_texto_land()` | E2.4-2 |
| `bdk/storage/nx_emmc_bis.c` / `.h` | `nx_emmc_bis_rh_read` | E2.6-5 |
| `nyx/Makefile` | `OBJS += gui_rhboot rhboot_fonte_pt rhboot_uv rhboot_fw` | E2.2-2, E2.5-7, E2.6-8 |
| `nyx/nyx_gui/frontend/gui.c` / `gui.h` | `rhboot_jc_input()`, `nyx_launch_entry()`, `rhboot_create_screen()` | E2.2-2 |
| `nyx/nyx_gui/frontend/gui.c` | linha na aba "About" | E2.7-3 |
| `nyx/nyx_gui/frontend/fe_emmc_tools.c` / `.h` | `rhboot_dump_emmc_part()` | E2.3-2 |
| `nyx/nyx_gui/hos/hos.c` / `.h` | `hos_rh_nca_header_keys()` | E2.6-2 |

Corrigido na revisão:
- `UPSTREAM.txt` listava só os arquivos nossos até a 2.2 e mandava procurar `"RH Boot:"`, que
  não acha os ganchos marcados "RH Boot (2.6)" etc. Agora lista os arquivos nossos, os 14 do
  hekate e manda usar `grep -rn "RH Boot"`. A regra da "Base do RH Boot" foi corrigida igual.
- O plano da 2.7 pedia tirar a nota "Provisório" do `packages.json`: ela já não existia
  (conferido; nada a fazer).

### E2.7-2 — Licença, créditos e código-fonte no zip
Antes da 2.7 o zip não tinha **nenhum** arquivo de licença nem o código-fonte do RH Boot.
- **`rhpack/licencas/`** (novo no repositório; copiado para `rhpack/licencas/` no microSD):
  textos baixados das páginas originais no GitHub (raw da tag/branch principal):
  `GPL-2.0.txt` (o `LICENSE` do hekate v6.5.6; o do Atmosphère 1.12.3, Ultrahand, MissionControl
  e SwitchThemeInjector é o mesmo texto), `GPL-3.0.txt` (sys-ftpd), `ISC-nx-ovlloader.txt`,
  `Horizon-OC-avisos.txt` (as 10 linhas do topo do `LICENSE` do Horizon OC: partes CC-BY-4.0 e
  MIT; o resto é a GPLv2) e `OFL-1.1-InterUI.txt` (fonte dos acentos, E2.2-1).
- **`packages.json`:** cada item ganhou `licenca` (texto) e `licenca_arquivo` (nome em
  `licencas/`). O `build.py` para com erro se um item ativo não tiver `licenca` ou se o arquivo
  não existir. DBI: sem arquivo de licença publicado (freeware do duckbill); o DBIPatcher mostra
  MIT no README. Ficou escrito assim, sem inventar licença.
- **`rhpack/licencas/CREDITOS.txt`** (gerado pelo `build.py`): cada programa, página no GitHub,
  tag usada (do lock) e licença; o RH Boot com o crédito ao hekate/CTCaer, onde fica o código e
  a fonte Inter UI.
- **Código-fonte:** o `build.py` gera `build/RH-Boot-src-v0.1.zip` e põe uma cópia em
  `rhpack/fonte/RH-Boot-src-v0.1.zip` no pack. Conteúdo: pasta `RH-Boot-src-v0.1/` com os
  arquivos do fork como estão no git (`git ls-files -co --exclude-standard`; sem git, percorre a
  pasta pulando `build/`, `output/` e os gerados do `.gitignore` do hekate), sem o `CLAUDE.md`,
  mais `RH-BOOT-MUDANCAS.txt` (cópia deste arquivo) e `LEIA-ME-FONTE.txt` (como compilar).
  **Padrão razoável:** zip dentro do zip (o plano deixava escolher) para o `*.md` da lista
  "nunca no zip" não bater nos README do hekate. O zip da fonte passa pela mesma lista (só `.md`
  aceito); se achar algo, o build para.
- **Conferido:** o zip da fonte extraído numa pasta vazia, fora do repositório, compilou com o
  `build_rhboot.py` dele e gerou `payload.bin`, `nyx.bin` e os dois `.bso` **idênticos byte a
  byte** aos do pack.
- O `LEIA-ME.txt` do microSD ganhou a seção 12 (licenças, créditos e código-fonte).

### E2.7-3 — Linha do RH Boot na aba "About" do Nyx (pendência da 2.2)
- `gui.c` `_create_tab_about()`: um label novo, "**RH Boot** (RH Pack), baseado no hekate do
  **CTCaer**", alinhado embaixo do polvo, no espaço livre antes dos logos. O texto de créditos
  original não muda (nenhuma linha tirada nem movida). Só ASCII (fonte monoespaçada do hekate).
- Conferido no PC: a aba desenhada com o LVGL e o `res.pak` do hekate; a linha cabe entre o
  polvo e os logos, sem cobrir nada.

### E2.7-4 — Botões do console na tela do RH Boot (pendência do plano 2.3)
- Para o OLED sem Joy-Con: tarefa LVGL de 50 ms em `gui_rhboot.c` (`_task_botoes()`, só código
  nosso) lê `btn_read()` e manda para a mesma ação do Joy-Con (`_acao()`, separada do
  `rhboot_jc_input()` sem mudar o que ela faz):
  - **VOL-** = próximo (direita na tela inicial e na pergunta, baixo nas listas);
  - **VOL+** = anterior;
  - **POWER** = A;
  - **VOL+ e VOL- juntos** = B (voltar); na tela inicial = + (abre o "Avançado").
- Só conta o apertar (borda). Botões já apertados quando a tela abre são ignorados (ex.: o
  VOL- segurado na contagem do autoboot). Só vale com a tela do RH Boot por cima (o cursor do
  Joy-Con não conta); durante a cópia não faz nada (VOL+ e VOL- juntos continuam cancelando,
  do Nyx). A tarefa é apagada quando a tela fecha ("Nyx original").
- **Limite:** "Usar padrão" só por toque ou X do Joy-Con. Apertar VOL+ e VOL- juntos pode mover
  a seleção um passo antes (os dois raramente descem na mesma leitura).
- Conferido no simulador: VOL+ escolhe a NAND, os dois juntos abrem o Avançado, VOL- desce até
  "Atualizar firmware", os dois juntos voltam, POWER inicia a entrada 2; na pergunta do
  undervolt, VOL+ escolhe "Sim" e POWER confirma.

### E2.7-5 — `atmosphere/reboot_payload.bin` no zip
- O zip levava o `reboot_payload.bin` do Atmosphère (fusee). O plano da 2.2 diz que ele é sempre
  o RH Boot; no console o `updater2p=1` já o trocava no primeiro boot. Agora o `build.py` grava o
  RH Boot nele também (`RHBOOT_DESTINOS`), e o zip fica igual ao microSD depois do boot.
  No plano B (RH Boot não compilou) continua o do Atmosphère.

### E2.7-6 — LEIA-ME do microSD
- `sd-overlay/LEIA-ME.txt`: a seção 6 ainda mandava criar a emuNAND pelo menu do hekate
  ("emuMMC > Create emuMMC"). Reescrita para a tela do RH Boot (Criar emuNAND com backup,
  espaço, cancelar, Usar padrão, VOL-, botões sem Joy-Con, Nyx original). Seções novas:
  9 Undervolt, 10 Atualizar firmware da emuNAND, 12 Licenças; 11 "Atualizar o pack" avisa que o
  undervolt volta para o Padrão.
- `sd-overlay/rhpack/recuperar-oc/LEIA-ME.txt`: cita o Avançado > Undervolt > Padrão e o
  "Não, travou" antes do caminho pelo PC, o `rhpack/undervolt/hoc.kip.bak`, e um passo 4 opcional
  (apagar `rhpack/undervolt.ini`). O passo 3 usa "Entrar na emuNAND".

### E2.7-7 — Conferências do pacote final
- `update.bin` e `payload.bin`: marca **RHBT** no offset 0x118, iguais (111636 B);
  `atmosphere/reboot_payload.bin` = o mesmo arquivo.
- `bootloader/payloads/hekate_oficial.bin`: 110268 B, marca ICTC, SHA-256 5d45240b… (o oficial
  do zip da release v6.5.6).
- `nyx.bin` 540005 B (limite 16 MiB) com a linha do "About" e os textos da 2.6.
- Lista "nunca no zip": nada no zip do pack nem no zip da fonte. Conferência extra por nome:
  nenhum `.keys`, `.nca`, BIOS, ROM, `lockpick`, `.szs`, `sigpatch`/`sys-patch`,
  `firmware-emunand`, `pedido-firmware`, `undervolt.ini`, `backup/` ou `emuMMC/`. Os `.nsp`
  que aparecem são `exefs.nsp` de sysmodules e o `hbl.nsp` do Atmosphère (permitidos).

### E2.7-8 — `docs/testes.md`
- Checklist completo para o console, na ordem pedida: menu abre; NAND original; criar emuNAND
  (backup, aviso de espaço, progresso); entrar na emuNAND; Usar padrão e pulo da contagem;
  Avançado > Nyx original; teste de um nível de undervolt; Atualizar firmware da emuNAND. Antes,
  um bloco "0. Antes de começar"; cada item aponta para a decisão (E2.x-y).

### E2.7-9 — Para reaplicar num hekate novo
1. `git archive <tag>` do hekate novo por cima de `apps/rhboot` (menos os arquivos nossos de
   `UPSTREAM.txt`).
2. Refazer os ganchos da tabela da E2.7-1 (cada um aponta para a entrada com os detalhes).
3. Rodar `build.py`; conferir RHBT em 0x118, a aba "About" e a lista "nunca no zip".
4. Se mudar a licença de um componente, atualizar `rhpack/licencas/` e o `licenca` do
   `packages.json` pela página original no GitHub.

---

## RH Transfer — Etapa 3.0: levantamento das fontes (16/12/2026)

App homebrew `.nro` (libnx) do RH Pack, aberto pelo menu de homebrew dentro da emuNAND. Recebe
arquivos do celular ou do PC na mesma rede Wi-Fi, por QR Code ou link local, como no RhOS.
Código em `rhpack/apps/rhtransfer`; build em `rhpack/build` (fica só o `.nro` mais novo).

### E3.0-1 — O que foi encontrado
- **Repositório `Rholow/rhos`:** acesso de leitura e escrita. `main` em `44eb5ce` (RH Boot 2.7).
  `rhpack/apps/rhtransfer/` tem só o `CLAUDE.md`.
- **Branches antigos (só consulta, nada mudado):** `cloud/*` (12), `importa/rhos-2.5.0`,
  `pc/1o-boot-tela-preta`, `pc/revalidacao` — todos lidos.
  - Codificador de QR em C do RhOS antigo: `legado/sgo-os/src/sgo_qr.c`/`.h` (byte mode, nível L,
    versões 1–5, máscara fixa 0, até 37×37 módulos) e teste `legado/sgo-os/tests/test_qr.c`.
    Serve de referência; versão 5-L cabe ~106 bytes, o bastante para `http://IP:porta/?t=token`.
  - Telas com QR: login da Steam (`legado/sgo-os/src/ui.c` ≈ 1525–1604, `ui/src/login_steam.rs`).
- **Pasta "RhOS" do Google Drive (só leitura; o conector não tem permissão de mudar nada lá):**
  subpastas `RHOS - WORK`, `config`, `estados`, `saves`. Achados úteis:
  - Capturas da tela "Adicionar jogos" do RhOS (`emu-adicionar.png`, `emu-capa-qr.png`,
    `emu-ra-qr.png`): QR + link `http://<IP>:8478/?t=<16 hex>`, texto
    "1. Aponte a câmera do celular para o QR (ou digite o endereço no PC). 2. Cole o link … ou envie
    o arquivo. … Só funciona na mesma rede Wi-Fi do console, enquanto esta tela estiver aberta.",
    contador "2 jogos novos chegaram", "B Voltar".
  - `RESUMO.txt` (coleta do RhOS 3.0 v27 alfa): `rhos-emu: página para adicionar jogos na porta 8478`
    e uma linha `✓/✗` por arquivo recebido.
  - Cópias dos mesmos `sgo_qr.c`, `test_qr.c`, `test_qr.sh` e `ui.c`.

### E3.0-2 — O que falta (e o padrão escolhido)
- **Código do servidor de envio do RhOS (`rhos-emu`, Rust) não está em nenhum branch nem no Drive.**
  Padrão: reescrever em C/libnx seguindo o comportamento das capturas: porta **8478**, token
  aleatório de 16 hex no link (`?t=`), página HTML própria, envio do arquivo pelo navegador,
  servidor só enquanto a tela está aberta, contador de arquivos recebidos e B para sair.
- **"Cole o link de uma ROM"** (download pelo console) fica fora da v0.1: só envio de arquivo.
- **Codificador de QR:** o do RhOS só vai até a versão 5. Padrão: usar o
  `nayuki/QR-Code-generator` (MIT, arquivo C único, página original no GitHub) e manter o
  `sgo_qr.c` só como consulta. Licença vai para `rhpack/licencas`.
- **Interface:** Padrão: libnx + SDL2/SDL2_ttf do portlibs (fonte com acento); detalhes no plano da 3.1.

### E3.0-3 — devkitPro na nuvem
- `tools/preparar-nuvem.sh`: `apt.devkitpro.org` deu **403**; caiu nas imagens Docker oficiais
  `devkitpro/devkita64` e `devkitpro/devkitarm` (deu certo). devkitA64 **GCC 15.2.0**, libnx e
  portlibs (SDL2, SDL2_ttf, SDL2_image, freetype, libpng, zlib, curl, mbedtls) em `/opt/devkitpro`.
- Conferido: o exemplo `switch/graphics/printing/hello-world` compila e gera `.nro`.
- O tar avisou de um link simbólico (`keyrings`, do pacman) salvo como arquivo; não afeta o build.

### E3.0-4 — Regras desta trilha
- Commit e push direto no `main` ao fim de cada prompt (pedido do Rholow, 16/12/2026).
- Nada testado no console até o teste do Rholow.

## RH Transfer — Etapa 3.1: levantamento do envio e arquitetura (16/12/2026)

Detalhe completo em `rhpack/docs/rhtransfer-notas.md`. Nenhum código do app nesta etapa.

### E3.1-1 — Pasta de "Jogos para instalar"
- O rhpack não define pasta para jogos a instalar (procurado em `packages.json`, `build.py`,
  `sd-overlay/` e `docs/`). **Escolhida `/rhpack/instalar/`** no microSD: fica junto das outras
  pastas do pack (`rhpack/firmware-emunand`, `rhpack/undervolt`) e o DBI instala dela pelo
  "Instalar do cartão SD". Não vai no zip; o app cria. Aceita `.nsp`, `.nsz`, `.xci`, `.xcz`.
- Homebrew → `/switch/` (só `.nro`). Temas → `/themes/` (só `.nxtheme`; `.szs` recusado).

### E3.1-2 — Código de 4 dígitos no lugar da chave de 16 hex
- O QR leva `http://IP:8478/?c=<código>` (quem escaneia não digita). No PC, digita o código da tela.
- Código certo → cookie de sessão aleatório até o app fechar. 5 erros → código novo e 30 s de bloqueio.
  Y gera código novo. Nada gravado no microSD.

### E3.1-3 — Servidor e envio
- Porta **8478** (a do RhOS); se ocupada, 8479–8481. Servidor próprio em C numa thread, uma conexão
  por vez, só com a tela aberta. Sem biblioteca de servidor (mongoose é GPL-2.0, libmicrohttpd LGPL).
- Envio por `PUT /enviar` com o arquivo puro e `Content-Length` (não `multipart`): tamanho conhecido
  antes, gravação direta em blocos de 1 MiB, progresso pelo navegador.
- Arquivo grava como `<nome>.rht-parcial` e é renomeado no fim; apagado se a conexão cair.
  ≥ 4 GiB: `FsCreateOption_BigFile` (arquivo de concatenação do Horizon), funciona em FAT32 e exFAT.
- Já existe → recusa, salvo com "Substituir se já existir" marcado na página (desmarcado por padrão).

### E3.1-4 — Tela
- "Texto agora": SDL2 + SDL2_ttf com a fonte do próprio console (`pl`, lida na hora, não vai no pack),
  porque a fonte do `consoleInit` da libnx tem 256 caracteres de 1 byte, sem UTF-8 (faltam `ã`, `õ`). Se a fonte falhar, cai no
  `consoleInit` sem acento. "Gráfico depois": só o `tela.c` muda.

### E3.1-5 — Código antigo do envio
- O `emu/src/servir.rs` do `rhos-emu` não está em nenhum branch (o crate `emu/` nunca foi enviado ao
  GitHub) nem como arquivo no Drive; só descrito em `rhos-retomada.md`, `13-alfa27.md` e
  `13.6-jogos-drive.md`. Pode estar dentro do `ubuntu-backup.tar.gz` (68 GB) do Drive, que não dá para
  abrir na nuvem. Não é necessário: o app é escrito do zero (E3.0-2).

## RH Transfer — Etapa 3.2: esqueleto do app (16/12/2026)

### E3.2-1 — Nomes e caminhos no SD
- Pedido do Rholow: `.nro` em `sdmc:/switch/rh-transfer/rh-transfer.nro` e log em
  `sdmc:/switch/rh-transfer/log.txt`. Substitui o que as notas 4.2/4.11 diziam (`/switch/rhtransfer/` e
  `/rhpack/rhtransfer.log`). A pasta do código continua `rhpack/apps/rhtransfer`; o `TARGET` do Makefile
  é `rh-transfer`, e o build sai como `rhpack/build/rh-transfer.nro`.
- Log passa de 64 KB → vira `log.1.txt` (o anterior é apagado). Cada linha abre e fecha o arquivo,
  para não perder nada se o app travar.

### E3.2-2 — Template e build
- Makefile = template `templates/application` do `switchbrew/switch-examples` (página original no GitHub;
  conferido idêntico ao que vem no devkitPro). Mudanças: `TARGET`, `APP_TITLE/AUTHOR/VERSION`, `ICON`,
  `-DAPP_VERSION`, e as libs do SDL2_ttf pelo `pkg-config` do devkitPro + `-lm` no fim (sem ele o
  `libEGL.a` do Mesa não acha `powf`, `log2f` etc.).
- `compilar.sh` roda o `make`, apaga `rhpack/build/rh-transfer*.nro`/`rhtransfer*.nro` antigos e copia o novo.
- `icon.jpg` provisório (256×256, "RH Transfer", gerado com Pillow) até haver arte.

### E3.2-3 — Tela em texto
- Como decidido em E3.1-4: SDL2 + SDL2_ttf com a fonte do sistema (`pl`), por causa do "ç" de
  "Endereço". Se algo falhar, cai no `consoleInit` com as letras sem acento ("Endereco").
- O IP é conferido 1× por segundo: se o Wi-Fi conectar ou cair com o app aberto, a tela e o log mudam.
- A porta 8478 aparece na tela, mas **o servidor ainda não existe** nesta etapa: abrir o endereço no
  celular não funciona ainda.

### E3.2-4 — Link do .nro no GitHub
- O build fica fora do `main` (regra da raiz). Criar release no GitHub foi recusado nesta sessão da nuvem
  (HTTP 403, "releases não permitidas para este tipo de sessão"). Então o `.nro` vai sozinho (com um
  `LEIA-ME.md`) no branch de trabalho da sessão, `claude/bold-cerf-w5gt5g`, que não tem código: link
  https://github.com/Rholow/rhos/raw/claude/bold-cerf-w5gt5g/rh-transfer.nro
- A cada build novo, um commit novo nesse branch troca o arquivo (fica só o mais recente na árvore). Sem
  force-push. Se o Rholow preferir release, dá para criar à mão pelo site com o mesmo arquivo.

### E3.2-5 — Bibliotecas dentro do .nro
- Ligadas estaticamente: libnx (ISC), SDL2 e SDL2_ttf (zlib), FreeType (FTL), HarfBuzz (MIT), libpng
  (libpng), zlib (zlib), bzip2 (bzip2), Mesa/EGL/glapi e libdrm_nouveau (MIT). Lista em
  `apps/rhtransfer/TERCEIROS.md`; os textos completos vão para `rhpack/licencas/` quando o app entrar no zip.

## RH Transfer — Etapa 3.3: servidor web, código e página (16/12/2026)

### E3.3-1 — Servidor
- `source/servidor.c`: thread própria (pthread da libnx), sockets POSIX, uma conexão por vez,
  sempre `Connection: close`. Espera com `poll()` em fatias de 200 ms para ver o pedido de parada;
  cliente que não manda o pedido em 5 s é derrubado.
- Porta 8478; se estiver ocupada, tenta 8479–8481 (notas 4.4) e a tela mostra a porta usada.
- Só aceita IPs 10.x, 172.16–31.x e 192.168.x; o resto é fechado sem resposta e vai para o log.
  127.0.0.1 só é aceito no teste de PC (`-DRHT_TESTE_PC`), nunca no `.nro`.
- `+` (ou o sistema fechando o app) → `servidor_parar()` antes do `socketExit`: espera a thread e
  fecha a porta. O log registra "servidor: parado, porta N liberada".

### E3.3-2 — Rota do código: `POST /api/codigo` em vez de `POST /entrar`
- As notas (4.4) previam um formulário `POST /entrar` com redirecionamento. Troquei por
  `POST /api/codigo` respondendo JSON, porque a página já depende de JavaScript para o envio (PUT) e
  assim mostra "Código incorreto" sem recarregar. O cookie de sessão é o das notas:
  `rht=<16 hex>; HttpOnly; SameSite=Strict`, usado pelo envio na próxima etapa.
- 5 erros seguidos (de qualquer aparelho) → código novo na tela e 30 s sem aceitar código (notas 4.5).
  Nesta etapa a espera vale só para o código; a página continua abrindo.
- O código não é escrito no log (só "certo"/"errado" e o IP de quem tentou).

### E3.3-3 — Página embutida
- `data/pagina.html` vira `pagina_html.h` no build (regra `%.html` no Makefile, `bin2o`).
  Sem nada externo (sem fontes, CDN ou imagens), funciona sem internet.
- Campo do código (teclado numérico no celular), destinos "Jogos para instalar" (`/rhpack/instalar/`),
  "Homebrew" (`/switch/`) e "Temas" (`/themes/`), e botão de escolher arquivos que só lista nome e
  tamanho. Tudo travado até o código certo. O envio fica para a próxima etapa.
- `?c=` do QR (notas 4.5) fica para a etapa do QR.

### E3.3-4 — Teste no PC
- `apps/rhtransfer/testes/servidor-pc.sh` compila o `servidor.c` com gcc (log simulado) e confere
  página, código errado/certo, cookie, troca após 5 erros, espera, 404/405 e porta liberada.
  Também conferi a página num Chromium com tela de celular (código errado e certo).

## RH Transfer — Etapa 3.4: envio de arquivos (16/12/2026)

### E3.4-1 — Rotas: `GET /api/verificar` e `PUT /api/enviar`
- `PUT /api/enviar?d=<jogos|homebrew|temas>&n=<nome>&sub=<0|1>`, corpo = o arquivo puro, como nas
  notas 4.4 (lá era `/enviar`; ganhou o `/api/` para combinar com `/api/codigo`). Pede o cookie da
  sessão (401 sem ele) e `Content-Length` (411 sem ele ou com `chunked`).
- `GET /api/verificar?d=..&n=..&t=<bytes>`: a página pergunta antes de cada arquivo se ele pode ir
  (sessão, destino, nome, extensão, espaço) e se já existe. Assim os erros chegam antes de mandar o
  arquivo, e não no meio de um envio.
- `GET /info` e `GET /estado` das notas não foram feitos: a página já sabe os destinos e o fim de cada
  arquivo vem na resposta do PUT.
- Se o PUT for recusado logo no começo, o servidor lê e descarta o resto do corpo por até 10 s, para
  o navegador conseguir ler a resposta em vez de ver a conexão cortada.
- `Expect: 100-continue` (curl manda; navegador não) é atendido, senão o curl espera 1 s à toa.

### E3.4-2 — Recebimento em blocos de 1 MiB
- Buffer estático de 1 MiB na thread do servidor: `recv` até encher (ou o arquivo acabar) e grava
  naquele deslocamento. O arquivo nunca fica inteiro na memória.
- No console, `source/gravar.c` usa o sistema de arquivos do Horizon direto (`fsFsCreateFile` já com o
  tamanho final, `fsFileWrite`, `fsFileFlush`). A partir de 4 GiB usa `FsCreateOption_BigFile`
  (notas 4.6). No teste do PC o mesmo módulo usa arquivos comuns.
- Espaço livre conferido antes: tamanho + 16 MiB (507 se não couber).
- Pilha da thread do servidor fixada em 256 KiB.

### E3.4-3 — "Substituir?"
- As notas previam uma caixa "Substituir se já existir" para a fila toda. O pedido da etapa é a página
  perguntar, então cada arquivo que já existe mostra "Já existe X em /pasta/. Substituir?" com os
  botões **Sim, substituir** e **Não**. Pergunta na própria página, não `confirm()`, porque alguns
  celulares bloqueiam caixas repetidas.
- O servidor confere de novo: já existe e `sub=0` → 409, nada é gravado.
- Com `sub=1`, o antigo só é apagado depois que o novo chegou inteiro (notas 4.6).

### E3.4-4 — Arquivo pela metade
- O arquivo chega como `<nome>.rht-parcial` na pasta de destino e só é renomeado no fim.
- Apagado se a conexão cair, se a página cancelar, se nada chegar em 30 s, se der erro de gravação ou
  se o app fechar no meio. O log diz quanto tinha chegado.
- Ao abrir, o app apaga `*.rht-parcial` que tenham sobrado nas três pastas, até 16 por pasta a cada
  abertura.
- A página mostra "Cancelado. O Switch apaga o arquivo incompleto." ou "A conexão caiu…". A tela mostra
  "Falhou: nome (motivo; incompleto apagado)" em vermelho. O servidor não sabe distinguir cancelado de
  conexão caída; os dois aparecem como "a conexão caiu ou o envio foi cancelado".
- Queda de conexão ou 401 param a fila. Recusa de um arquivo (409, 415, 507…) só pula esse arquivo.

### E3.4-5 — Nomes e extensões
- Conferidos em `source/destinos.c` (notas 4.6): só o nome, sem `..`, sem `\ / : * ? " < > |` nem
  controle, sem espaço no começo, sem espaço ou ponto no fim, UTF-8 válido, até 200 bytes.
- Extensões por destino: Jogos `.nsp .nsz .xci .xcz`, Homebrew `.nro`, Temas `.nxtheme`, sem diferenciar
  maiúsculas. `.szs` é recusado com o aviso da regra do pack. O seletor de arquivos da página já filtra
  pela extensão do destino escolhido.

### E3.4-6 — Tela
- Tela com 14 linhas (texto 28 px em vez de 34 px): endereço, código, arquivo chegando
  ("Recebendo: nome para /pasta/", "X de Y (N%), V/s"), contadores e os 4 últimos resultados.
- Os resultados aparecem como "OK: nome em /pasta/" (verde) e "Falhou:"/"Recusado:" (vermelho). Uso texto
  e não ✓/✗ porque não sei se a fonte do sistema tem esses símbolos.
- `+` durante um envio só avisa ("aperte + de novo para cancelar e sair"); o segundo `+` em até 4 s
  cancela, apaga o incompleto e sai.
- `appletSetMediaPlaybackState(true)` enquanto o app está aberto (notas 4.9), para o console não apagar
  a tela nem dormir no meio de um envio.
- O botão Y (código novo) das notas continua de fora.

### E3.4-7 — Testes no PC e o que só o console mostra
- `testes/servidor-pc.sh` agora compila também `destinos.c`, `gravar.c` e `estado.c` e confere 41 casos.
  Os envios cobertos:
  - arquivo pequeno, dois seguidos e um de 5 MB com acento no nome, todos byte a byte;
  - já existe (409) e substituir;
  - extensão e `.szs` recusados, `../` e destino inventado;
  - sem espaço (507);
  - conexão cortada no meio e app fechado no meio, com o `.rht-parcial` apagado;
  - sobra apagada ao abrir.
- Chromium com tela de celular: dois arquivos, "Substituir?" com Não e Sim, e cancelar no meio de um
  envio lento.
- Só o console mostra:
  - o caminho do Horizon (`fsFsCreateFile`, `fsFileWrite`, BigFile ≥ 4 GiB);
  - a velocidade real;
  - o desenho da tela nova;
  - o que acontece com HOME ou sono.

## RH Transfer — Etapa 3.5: tela gráfica com QR Code (16/12/2026)

### E3.5-1 — Tela gráfica com SDL2, sem imagens
- O `tela.c` foi reescrito como tela gráfica. Usa só SDL2, SDL2_ttf e a fonte do console, as mesmas bibliotecas da
  tela de texto (notas 4.7), sem biblioteca nova de desenho (sem SDL2_gfx): cantos arredondados, barra,
  ícones ✓/✗ e QR são retângulos e linhas desenhados no próprio código.
- Disposição em 1280×720:
  - cabeçalho com o estado do Wi-Fi e o IP;
  - QR Code num quadro branco à esquerda (360 px);
  - cartão "1. câmera / link, 2. código em 4 caixas, 3. destino";
  - cartão do arquivo chegando, com barra, "X de Y (N%)", MB/s e tempo restante;
  - coluna "Últimos" com os 4 últimos resultados;
  - rodapé com o aviso "Concluído"/"Falhou" ou a tecla + Sair.
- Os textos viram texturas guardadas de um quadro para o outro (até 64), para a tela gastar pouco
  processador enquanto o servidor recebe.
- `main.c` só preenche `TelaInfo`; a formatação (tamanho, MB/s, tempo) foi para o `tela.c`.
- A reserva em texto (`consoleInit`) continua, sem QR, se a fonte do sistema não abrir.

### E3.5-2 — QR Code: nayuki/QR-Code-generator (MIT)
- `third_party/qrcodegen/qrcodegen.c/.h` foram copiados sem mudanças da pasta `c/` do
  https://github.com/nayuki/QR-Code-generator (commit `9a217d4`). A licença, que fica no Readme do projeto, está
  em `third_party/qrcodegen/LICENSE.txt` e em `rhpack/licencas/MIT-QR-Code-generator.txt`.
- Correção **M**, versão 1–10 automática, máscara automática; zona quieta de 4 módulos; módulo em pixels
  inteiros (cantos nítidos). O QR só é refeito quando muda o IP, a porta ou o código.
- **O link do QR leva o código:** `http://IP:PORTA/?c=1234`.
  - A página preenche e confere o código sozinha, depois tira o `?c=` da barra de endereço
    (`history.replaceState`).
  - O servidor não grava a query no log, então o código continua fora do log.
  - Se o código mudar (5 erros), o QR muda junto.
- O link mostrado em texto não leva o código (no PC, a pessoa digita o código).

### E3.5-3 — "Destino atual"
- O destino é escolhido no celular, não no console. A tela mostra o destino do arquivo que está
  chegando, ou do último que chegou (`Estado.rotulo` + `pasta`). Antes do primeiro envio aparece
  "escolha na página (Jogos, Homebrew ou Temas)".

### E3.5-4 — Velocidade e tempo restante
- Velocidade média desde o início do arquivo, sempre em **MB/s** (base 1024, vírgula decimal), na tela e
  na página. Só aparece depois de 1 s.
- Tempo restante = falta ÷ velocidade média, escrito como "falta 35 s", "falta 6 min 20 s" ou
  "falta 1 h 05 min".

### E3.5-5 — Aviso "Concluído"
- **Tela:** a faixa verde no rodapé "✓ Concluído: nome em /pasta/" fica 6 s. Se o próximo arquivo já começar,
  a faixa continua lá. Numa falha, a faixa é vermelha e diz o motivo. Nos "Últimos", a linha do arquivo
  passa a começar com "Concluído:" em vez de "OK:".
- **Página:** cada arquivo tem sua barra, que fica verde no fim, e a linha "✓ Concluído: gravado em
  /pasta/nome · tamanho em tempo (MB/s)". O resumo final diz "Concluído. N de N arquivos enviados.".
- Na tela, nomes compridos são cortados no meio ("começo...fim"), para a pasta continuar visível.
- Correção de passagem: a linha de falha dizia "incompleto apagado" mesmo quando a exclusão falhava. Agora
  diz "NÃO apagado" nesse caso, como o log.

### E3.5-6 — Testes no PC
- `testes/tela-pc.sh` (novo) compila o `tela.c` com `-DRHT_TESTE_PC`, usando SDL2 do Linux e a fonte DejaVu
  no lugar da fonte do console.
  - Desenha 10 situações em imagens: sem Wi-Fi, pronto, recebendo 500 MB, concluído, segundo arquivo
    chegando, falha, ocioso, aviso de sair, código novo e sem servidor.
  - Lê o QR das imagens com o OpenCV: os três links conferem e não há QR quando não há link.
- `testes/servidor-pc.sh`: 41/41.
- Chromium com tela de celular, abrindo `/?c=<código>`:
  - o código é aceito sozinho e o `?c=` some da URL;
  - dois `.nro` (293 KB e 38 MB, com o envio limitado a 8 MB/s) chegam idênticos;
  - aparecem a barra, os MB/s, "falta N s" e "✓ Concluído: gravado em /switch/…".
- Só o console mostra:
  - a fonte do sistema (métricas diferentes da DejaVu);
  - se o celular lê o QR na tela de verdade;
  - quanto a tela pesa no processador durante um envio grande.

## RH Transfer — Etapa 3.6: arquivos acima de 4 GB e console acordado (16/12/2026)

### E3.6-1 — FAT32 ou exFAT: teste de 4 GiB
- A libnx não tem função que diga o sistema de arquivos do microSD, e o app não lê o setor de boot.
- Ao abrir, antes de aceitar conexões, a thread do servidor cria um arquivo vazio
  `sdmc:/switch/rh-transfer/.teste-fs.rht`, pede 4 GiB para ele (`fsFileSetSize`) e apaga. **(padrão escolhido)**
  - aceitou → **exFAT**;
  - recusou com erro de falta de espaço (fs, códigos 30 a 45) → **não identificado** (pouco espaço);
  - recusou com outro erro, e 1 MiB foi aceito → **FAT32**;
  - qualquer outra falha → não identificado.
- O log ganha a linha `microSD: FAT32 (4 GiB recusado (rc 0x…), 1 MiB aceito)` ou
  `microSD: exFAT (arquivo de teste de 4 GiB aceito (N ms))`. O rodapé da tela mostra o resultado.
- Não identificado: confere de novo quando chegar um arquivo acima de 4 GB (aí há espaço para o teste).
- Risco, só o console mostra: no exFAT, quanto o pedido de 4 GiB demora (o tempo vai no log). Se o FAT do
  Horizon zerar o espaço em vez de só reservar, a abertura fica mais lenta.

### E3.6-2 — "Acima de 4 GB"
- Limite = maior arquivo do FAT32: `0xFFFFFFFF` bytes. Um arquivo de exatamente 4 GiB (`0x100000000`) já
  passa do limite. Partes de no máximo `0xFFFF0000` bytes (o tamanho que o Horizon usa).

### E3.6-3 — Arquivo dividido (FAT32, `.nsp` e `.xci` em Jogos)
- `.rht-parcial` vira uma pasta. Cada parte (`00`, `01`, …) é criada com o tamanho dela quando a escrita
  chega nela; a anterior recebe `fsFileFlush` e é fechada.
- No fim: confere que a última parte foi escrita, marca a pasta com `fsdevSetConcatenationFileAttribute`
  (pedido do prompt 3.6) e renomeia com `fsFsRenameFile`; se o Horizon recusar, `fsFsRenameDirectory`
  (o atributo vai junto).
- Falha no meio: a pasta inteira é apagada (`fsFsDeleteDirectoryRecursively`, só em caminhos que
  terminam em `.rht-parcial`). Ao abrir, sobras de pastas `.rht-parcial` também são apagadas.
- Substituir um dividido: o Horizon vê o dividido como arquivo, então "Já existe" e "Substituir" funcionam
  igual.
- Não usei `FsCreateOption_BigFile` (etapa 3.4), que gera o mesmo formato, porque o prompt pediu o
  atributo de concatenação explícito. No exFAT o arquivo agora é comum (antes era BigFile acima de 4 GiB).
- `.nsz` e `.xcz` acima de 4 GB no FAT32 são recusados, como pede o item 3 ("qualquer outro arquivo").
- FAT32 não identificado: `.nsp`/`.xci` grandes vão divididos (funciona nos dois); os outros tentam arquivo
  comum e, se o Horizon recusar, recebem o aviso do FAT32. No exFAT, se o arquivo comum grande for
  recusado, um `.nsp`/`.xci` tenta dividido.

### E3.6-4 — Aviso do FAT32
- `GET /api/verificar` (antes de cada arquivo) e `PUT /api/enviar` respondem **413** com
  "Arquivo maior que 4 GB: o microSD em FAT32 não aceita." A página mostra a mensagem no item, e os
  outros arquivos da fila continuam.
- Respostas de sucesso trazem `"partes":N`; a página escreve "em N partes (microSD em FAT32)". O aviso
  "Concluído" da tela termina com "(N partes)".

### E3.6-5 — Console sem dormir durante o envio
- `appletSetMediaPlaybackState(true)` e, a partir do 5.0.0, `appletSetAutoSleepDisabled(true)` quando
  um arquivo começa a chegar. **(padrão escolhido)**
- Libera os dois **10 s depois** do último arquivo, para não ligar e desligar entre os arquivos da fila.
  Também libera ao sair. O log mostra `sono: bloqueado (envio em andamento)` e `sono: liberado`.
- Sem envio o console volta a escurecer e dormir pelas regras do sistema (antes ficava bloqueado com o
  app aberto, notas 4.9). Apertar o botão de energia ainda põe o console para dormir.

### E3.6-6 — Build na estrutura do pack
- `compilar.sh` grava em `rhpack/build/switch/rh-transfer/rh-transfer.nro` (o mesmo caminho do microSD) e
  apaga o `.nro` de antes, inclusive o antigo `rhpack/build/rh-transfer.nro`.

### E3.6-7 — Testes no PC e o que só o console mostra
- `testes/servidor-pc.sh`: 79/79. Simula FAT32, exFAT e não identificado (`RHT_FS`) com limites menores
  (`RHT_LIMITE` = 3 000 000 bytes, `RHT_PARTE` = 1 000 000 bytes: o bloco de 1 MiB cai entre duas partes).
  - partes 00 a 03 com o tamanho certo e iguais ao original quando juntadas;
  - "Já existe" e "Substituir" num dividido, `.XCI` maiúsculo, arquivo no limite;
  - `.nsz` e `.nro` grandes recusados com o aviso;
  - envio cortado no meio da 3ª parte sem sobras, e a sobra de pasta `.rht-parcial` apagada ao abrir.
- Teste à parte com os limites reais: um `.nsp` de 4,5 GB, simulando FAT32, chegou em `00` (4 294 901 760
  bytes = `0xFFFF0000`) e `01`, iguais ao original quando juntados. Um `.nro` de exatamente 4 GiB foi
  recusado e um de `0xFFFFFFFF` bytes foi aceito.
- No PC o atributo de concatenação é simulado por um arquivo `.rht-concatenacao` dentro da pasta.
- Só o console mostra:
  - se o teste de 4 GiB acerta FAT32 e exFAT;
  - se o atributo e o renomear funcionam no Horizon;
  - se o DBI instala o dividido;
  - se o console fica acordado durante o envio.

## RH Launcher — Etapa 4 (prompt 4): menu de homebrew do pack (17/12/2026)

App `.nro` (libnx + SDL2) em `rhpack/apps/rhlauncher`, que substitui o `hbmenu.nro` da raiz do microSD.
Não usa chave nenhuma. Material consultado: este repositório (RH Boot, RH Transfer) e a pasta "RhOS" do
Drive (só leitura; nenhum material de menu de homebrew encontrado lá, nada mudado).

### E4-1 — Base: hbmenu com o visual do RH
- `TARGET := hbmenu` no Makefile (mesmo template do RH Transfer, E3.2-2) + `SDL2_image` pelo
  `pkg-config` do devkitPro. `compilar.sh` apaga o `.nro` antigo e grava `rhpack/build/hbmenu.nro`
  (mesmo caminho do microSD). NACP: "RH Launcher", "RH Pack", 0.1.0; ícone `icon.jpg` (gerado por
  `gerar-icone.py`, 256×256).
- Abre os apps como o hbmenu: `envSetNextLoad(caminho, argv)` e sai do `main`; o hbloader abre o app e,
  quando ele fecha, abre o launcher de novo. O argv é o caminho do `.nro` (entre aspas se tiver espaço).
  Se `envHasNextLoad()` for falso (não veio do hbloader), mostra o erro em vez de sair.
- Tela: a mesma do RH Transfer (fonte do console pelo `pl`, mesmas cores, cartões arredondados e o
  rodapé com os botões em círculos: A Abrir · Y Favorito · L R Aba · + Sair). Reserva em texto
  (`consoleInit`, sem acentos e sem ícones) se a fonte ou o SDL falhar, para o menu nunca ficar sem tela.
- Cima/baixo andam (segurando repete: 0,4 s e depois 0,08 s); esquerda/direita pulam 6 (uma página).
  **(padrão escolhido)** Toque na tela fica para depois.

### E4-2 — Lista de apps
- `sdmc:/switch/*.nro` e `sdmc:/switch/<pasta>/*.nro` (um nível, como o hbmenu). Pula `hbmenu.nro`
  (também se estiver em `/switch/`), arquivos ocultos e os `._*` do macOS, e pastas com nome `.nro`.
  Até 512 apps.
- Nome, autor e versão do NACP da seção de assets (`ASET`). Idioma: o do sistema
  (`nacpGetLanguageEntry`, que cai no primeiro preenchido). Sem assets ou sem NACP: o nome do arquivo
  sem `.nro`; um `.nro` inválido também aparece assim (o hbloader é quem recusa ao abrir).
- Ícone: o JPEG da seção de assets, lido com SDL2_image só quando o app aparece na tela (até 3 por
  quadro) e no máximo 48 na memória (os menos usados saem), por causa da memória do modo Álbum. Sem
  ícone: ícone padrão do RH (quadrado azul com "RH"), desenhado pelo app.
- Ordem: fixos, favoritos (por nome), o resto por nome (sem diferenciar maiúsculas).

### E4-3 — Fixos
- **NXThemes Installer** (`NXThemesInstaller.nro`) e **RH Transfer** (`rh-transfer.nro`), nessa ordem,
  reconhecidos pelo nome do arquivo em `/switch/` ou numa subpasta. Alfinete azul e "Fixo".
- Aparecem no topo de **Todos** e **Favoritos**; em **Recentes**, só se foram abertos (com o alfinete).
- Fixo que falta no microSD: continua no topo, apagado, com "Não encontrado: envie X para /switch/";
  A mostra o aviso. **(padrão escolhido)**
- Y num fixo: aviso "X é fixo e não pode ser desfixado"; nada muda.

### E4-4 — Favoritos e recentes
- `sdmc:/switch/rh-launcher/rhlauncher.ini` (a pasta é criada se faltar; o arquivo vazio é criado na
  primeira abertura):
  ```ini
  [favoritos]
  app=/switch/DBI/DBI.nro
  [recentes]
  app=/switch/rh-transfer/rh-transfer.nro
  ```
  Caminhos sem `sdmc:` (aceita com também). Recentes: o mais novo primeiro, 10 no máximo, sem repetir;
  gravados **antes** do `envSetNextLoad`. Um recente cujo arquivo sumiu não aparece, mas fica no `.ini`.
- Gravação: `rhlauncher.ini.tmp` → apaga o antigo → renomeia (o FAT não sobrescreve no `rename`).
- Aba Favoritos vazia mostra só os fixos; Recentes vazia mostra "Nenhum app aberto ainda".
- Até 128 favoritos.

### E4-5 — Aviso de app pesado pelo Álbum
- `appletGetAppletType() == AppletType_LibraryApplet` → modo Álbum (vai para o log com o tipo).
  Topo da tela: pílula amarela "Modo Álbum: memória limitada" (no lugar do "N apps").
- `sdmc:/switch/rh-launcher/pesados.txt`: um nome de arquivo por linha, `#` comenta, sem diferenciar
  maiúsculas; aceita sem `.nro` e com caminho (vale só o nome). Vem no zip (`sd-overlay`) com
  `OlympusPort.nro` e `RH-Emu.nro`; se faltar, o app cria igual. **(padrão escolhido:** os nomes de
  arquivo exatos desses dois apps ainda não existem; se o `.nro` tiver outro nome, é só editar o arquivo.)
- Apps da lista têm a etiqueta "Pesado" (amarela no modo Álbum). A num deles no modo Álbum abre a caixa
  "Este app precisa de memória cheia. Abra pelo jogo fixo segurando R." com **Abrir mesmo assim** e
  **Voltar** (Voltar vem marcado; B também volta). Pelo jogo fixo abre direto.
- Atualizar o pack substitui o `pesados.txt` (anotado em `instalacao.md`).

### E4-6 — App fixo: `override_config.ini` (muda o pedido)
- O prompt pedia `program_id_0` vazio com `override_key_0=!R`. Conferido no código do Atmosphère
  (`libstratosphere/source/cfg/cfg_override.board.nintendo_nx.inc`, branch master):
  - `program_id_0` **é** o Álbum por padrão; com o valor vazio o `strtoul` dá 0 e **o Álbum deixa de
    abrir o menu** (o item 4 depende dele);
  - `!` quer dizer "abre o menu **sem** segurar a tecla"; para "segurando R" a tecla é `R` sem `!`.
- Por isso: `program_id_0=010000000000100D` + `override_key_0=!R` (Álbum como hoje) e o app fixo no
  segundo lugar, **`program_id_1=` vazio + `override_key_1=R`**, que bate com o texto do aviso
  ("Abra pelo jogo fixo segurando R"). `program_id_1` vazio vira 0, que nenhum programa usa: não faz
  nada até o ID ser posto. `override_any_app=false` continua.
- Passo a passo para pôr o ID: `rhpack/docs/instalacao.md`. O RH Setup (prompt 6) deve gravar no
  `program_id_1`.

### E4-7 — Forwarder (preparação para o prompt 5b)
- **ID do título: `0552484C41000000`.** Faixa `05xxxxxxxxxxxxxx`, a que as ferramentas de forwarder de
  homebrew usam (fora da faixa `0100…` dos títulos da Nintendo); `52 48 4C 41` = "RHLA" em ASCII; termina
  em `000` com os 13 bits de baixo zerados, como um ID de aplicativo base (sem colidir com atualização
  `…800` nem DLC). Anotado também em `apps/rhlauncher/forwarder/LEIA-ME.md`.
- Ícone: `apps/rhlauncher/forwarder/icon.jpg` (256×256 JPEG, o mesmo do `.nro`).
- `.gitignore` da raiz: `*.keys`, `prod.keys` e `*.nsp` (os dois de antes + `prod.keys` explícito).
- Lista "nunca no zip" do `build.py`: `.nsp` só passa em `atmosphere/hbl.nsp` e em
  `atmosphere/contents/*/exefs.nsp` (sysmodules). Antes, qualquer arquivo chamado `exefs.nsp` passava em
  qualquer pasta. `.keys` e sigpatches continuam recusados como antes.

### E4-8 — Build e zip
- `build.py` ganhou `instalar_apps_nro()`: roda `apps/rhlauncher/compilar.sh` e
  `apps/rhtransfer/compilar.sh`, põe `hbmenu.nro` na raiz (no lugar do hbmenu oficial do zip do
  Atmosphère) e `switch/rh-transfer/rh-transfer.nro`, e grava os SHA-256 no `packages.lock.json`.
  O RH Transfer entra no zip aqui (antes ficava fora), porque é fixo no launcher.
- Se um app não compilar (sem devkitPro), o build avisa em letras grandes, grava
  `build/AVISO-APPS-NRO-NAO-COMPILARAM.txt` e segue: sem o RH Launcher fica o hbmenu oficial.
- Licenças das bibliotecas dos `.nro` (pendência E3.2-5): `rhpack/licencas/Bibliotecas-apps-nro.txt`,
  textos copiados das páginas originais (GitHub; bzip2 do sourceware, que não tem GitHub; Mesa e
  libdrm_nouveau do aviso MIT dos cabeçalhos instalados pelo devkitPro, porque a API do GitHub estava
  fechada na sessão). O `CREDITOS.txt` ganhou a linha dos apps.
- O código do RH Boot não foi mexido (nenhum arquivo de `apps/rhboot` mudou). O `build.py` compila o
  RH Boot como antes, mas a imagem Docker do devkitARM baixada hoje tem o **GCC 15.2.0** (a de E2.1-2
  era a 16.1.0), então `payload.bin`, `nyx.bin` e os `.bso` deste zip não são byte a byte iguais aos
  do build anterior (payload 111652 B; antes 111636 B). Compilando duas vezes aqui, sai o mesmo
  binário. O `packages.lock.json` tem os SHA-256 novos.
- Nesta sessão o devkitPro estava disponível (`tools/preparar-nuvem.sh`): o `hbmenu.nro` foi compilado
  na nuvem.

### E4-9 — Testes no PC e o que só o console mostra
- `apps/rhlauncher/testes/logica-pc.sh`: microSD falso (`testes/gerar-sd.py` monta `.nro` com `ASET`,
  ícone e NACP) e 34 conferências — hbmenu fora, um nível de subpasta, ocultos, NACP/ícone, sem assets,
  idioma, fixos e ordem, Y em fixo, favoritos, recentes (10, sem repetir), `.ini` gravado e lido de novo,
  `pesados.txt` padrão e editado, fixo faltando, pasta recriada.
- `apps/rhlauncher/testes/tela-pc.sh`: desenha 9 telas em PNG (Todos, modo Álbum, caixa de app pesado
  com as duas opções, Favoritos, Recentes vazia e com apps, rolagem, fixo faltando). Conferidas a olho.
- O prompt falava em `rhpack/testes.md`; o arquivo de testes que existe é `rhpack/docs/testes.md`, e a
  parte 9 dele é a do RH Launcher. `rhpack/docs/instalacao.md` é novo (o RH Launcher e o app fixo);
  `como-instalar.md` continua com o RH Boot e aponta para ele.
- Só o console mostra: `envSetNextLoad` e a volta ao launcher; o tipo de applet pelo Álbum e pelo jogo
  fixo; a fonte do sistema; a memória no modo Álbum com muitos ícones; o `override_config.ini`.

---

## RH Updater — Etapa 5 (prompt 5): atualizar componentes e firmware da emuNAND (17/12/2026)

Plano em `docs/plano-rhupdater.md`. A pasta "RhOS" do Drive não foi consultada nesta etapa: o
RhOS antigo não tinha atualizador, e as fontes (Daybreak, API do GitHub) vêm das páginas
originais.

### E5-1 — Aba "RH Updater" dentro do RH Launcher
- 4ª aba do L/R (Todos / Favoritos / Recentes / **RH Updater**), mesmo visual. Linhas: "Atualizar
  tudo (N)", "Firmware" e uma por componente (instalada → nova, pílula com o estado). Controles:
  A atualiza, X procura de novo, L/R aba, + sai. Na 1ª entrada procura sozinha.
- O trabalho (rede, zip, microSD, firmware) roda numa thread; a tela só lê uma cópia do estado.
  Enquanto trabalha ou com janela aberta, L/R e + não valem, e a tela não apaga
  (`appletSetMediaPlaybackState`).
- Ao abrir com um firmware copiado esperando, o launcher abre direto nesta aba, na janela de
  instalação (E5-10). `APP_VERSION` do launcher: 0.2.0.

### E5-2 — Bibliotecas
- libcurl 7.69.1 (`switch-curl`, TLS pelo serviço ssl do console), jansson 2.11 e minizip 1.3.1,
  todas dos portlibs do devkitPro. Textos das licenças (das páginas originais, nas tags dessas
  versões) em `licencas/Bibliotecas-apps-nro.txt`; tabela em `apps/rhlauncher/TERCEIROS.md`.
- Pedidos com User-Agent genérico (`RH-Launcher-Updater`) e sem login: nada do usuário vai junto.
  Sem token, a API do GitHub aceita 60 pedidos por hora por IP; uma procura usa ~14.

### E5-3 — `updater.ini` e `versoes.ini`
- `sdmc:/switch/rh-launcher/updater.ini` vem no zip (`sd-overlay`) e a mesma cópia vai dentro do
  `.nro` (bin2o); se o arquivo sumir, o launcher cria de novo. Chaves: `repositorio`, `arquivo`,
  `destino`, `somente`, `excluir`, `renomear`, `versao` (`ultima`/`aprovada`), `grupo`,
  `reiniciar`, `firmware`, `rh`, `launcher`, `extra_rh`, `pacote` (nome no `packages.json`, só
  para o build). `[geral]`: `preservar=` e `aprovados=`.
- Componentes: Atmosphère, Horizon OC, RH Boot, Hekate oficial, RH Launcher, RH Transfer, DBI,
  MissionControl, Ultrahand, sys-ftpd-light, NXThemes Installer — repositórios os mesmos do
  `packages.json`; RH Boot/Launcher/Transfer no `Rholow/rhos`. **Padrão escolhido:** o
  nx-ovlloader não tem linha própria (o `sdout.zip` do Ultrahand já traz) e o `dbi.config` não é
  atualizado (é configuração do usuário).
- O `build.py` confere o `updater.ini` contra o `packages.json` (repositório e arquivos iguais) e
  contra a lista "nunca" antes de baixar qualquer coisa; erro para o build.
- `versoes.ini` (`[versoes] Nome=tag`, `[estado] preparado=0/1`): o `build.py` grava com as tags
  do lock (RH: `v<versão do pack>`); o app atualiza a cada instalação.
- Recusa: item cujo nome, repositório, arquivo ou destino aponte para chaves, firmware,
  sigpatches/sys-patch, Lockpick, jogos/`.nsp` (a mesma lista do `build.py`, em `regras.c`) fica
  "Recusado" e nunca é baixado. Um zip que traga um arquivo desses é abortado sem gravar nada
  (só `*.md` de documentação é pulado, porque `*.md` está na lista como ROM de Mega Drive).
  Exceções iguais às do build: `atmosphere/hbl.nsp` e `atmosphere/contents/*/exefs.nsp`.

### E5-4 — Atmosphère e Horizon OC: versão aprovada pelo RH
- O `dist.zip` do Horizon OC traz o `exosphere.bin` e o `hoc.kip` recompilados para **um**
  Atmosphère (2.6.2 → 1.12.3). Subir só o Atmosphère pela "última release" quebraria o boot da
  emuNAND. **Padrão escolhido:** os dois têm `versao=aprovada` e `grupo=base`: sobem juntos e só
  para a versão escrita no `rh-aprovados.ini` da última release do `Rholow/rhos` (o `build.py`
  gera com as versões fixas do `packages.json`). Sem essa lista os dois ficam "Travado".
- O `hoc.kip` do `dist.zip` é excluído; vem o `hoc.kip` da release do RH (`extra_rh=`, com os
  valores do `patch_hoc_kip.py`). Ao trocar, o undervolt volta ao "Padrão".
- Se um do grupo não pode (erro, travado, aviso de firmware), o outro também não vai.

### E5-5 — Componentes do RH e a release do `Rholow/rhos`
- O `build.py` grava em `build/release/`: `RH-Boot.zip` (payload.bin, bootloader/update.bin,
  atmosphere/reboot_payload.bin, bootloader/sys/nyx.bin e os `.bso`), `RH-Launcher.nro`
  (→ `hbmenu.nro`), `rh-transfer.nro`, `hoc.kip` e `rh-aprovados.ini` (com o `pkg1_max` do RH
  Boot). Publicar = criar a release `v<versão>` (não pre-release) com esses arquivos
  (`instalacao.md`).
- **Em aberto:** o `Rholow/rhos` é privado; sem login o GitHub responde 404 e o console mostra
  "Sem release estável (ou repositório privado)" no RH Boot/Launcher/Transfer e "Travado" no
  Atmosphère/Horizon OC. O app não leva token (seria segredo no `.nro`). Para funcionar, as
  releases precisam ficar num repositório público (trocar `Rholow/rhos` no `updater.ini`).

### E5-6 — Firmware suportado pelo Atmosphère
- O firmware vem do `setsysGetFirmwareVersion`. As notas das releases do Atmosphère dizem
  "Basic support was added for X" / "Support was added for X"; o RH Updater lê até 30 releases e
  usa o **maior** X citado nas releases publicadas até a versão alvo (o texto antigo se repete
  nas notas novas). Se o firmware do console for maior (ou não der para ler), a linha fica
  amarela ("Confira"): "Atualizar tudo" pula o grupo, e A na linha pergunta "Atualizar mesmo
  assim" com **Voltar** marcado.

### E5-7 — Instalação
- Antes: internet (nifm), espaço (arquivos × 3 + 64 MB, e de novo o total descompactado) e
  bateria: abaixo de 30% sem carregador, janela "Ligue o carregador" que segue sozinha (B cancela).
- Baixa em `switch/rh-launcher/tmp/<n>/`, confere o SHA-256 do campo `digest` da API (quando
  existe), extrai em `tmp/` (CRC do zip conferido) e só então move cada arquivo por cima.
  `tmp/` é apagado no fim, com erro ou sem.
- **Protegidos:** `payload.bin`, `bootloader/update.bin`, `atmosphere/reboot_payload.bin`,
  `bootloader/sys/nyx.bin`, `bootloader/sys/*.bso`, `hbmenu.nro` e `atmosphere/kips/hoc.kip` só
  podem vir de item `rh=1` (ou do `extra_rh`); de outro item são pulados. Os três payloads
  precisam da marca `RHBT` (0x118, D1), senão nada do item é instalado. O hekate oficial só grava
  `bootloader/payloads/hekate_oficial.bin` (`somente=` + `renomear=`), e um `updater.ini` que tente
  renomear algo de outro item para um protegido é recusado.
- **Preservados:** arquivos que já existem e casam com `preservar=` (`hekate_ipl.ini`,
  `bootloader/ini/*`, `atmosphere/config/*`, `config/*.ini`, `exosphere.ini`, os `.ini`/`.txt` do
  launcher, `dbi.config`) não são trocados.
- **Arquivo em uso:** se trocar falha, grava `<arquivo>.rhnovo` e anota em `pendentes.ini`; o
  launcher troca ao abrir de novo (depois do reinício). Reinicia no RH Boot no fim quando algum
  item tem `reiniciar=1` ou sobrou pendente: lê o `payload.bin`, exige `RHBT`, manda para o
  `bpc:ams` (SetRebootPayload, 65001; a libnx não tem esse comando, foi escrito à mão) e reinicia
  (`appletRequestToReboot`, reserva `spsmShutdown(true)`). No Mariko o Atmosphère ignora o
  payload e o modchip carrega o `payload.bin` (que é o RH Boot) — mesmo resultado.
- Só o RH Launcher atualizado (sem reiniciar): `envSetNextLoad("sdmc:/hbmenu.nro")` e sai; o
  hbloader abre a versão nova.

### E5-8 — Caminhos do firmware (muda a D5)
- Como o prompt 5 pede: `sdmc:/switch/rh-launcher/firmware/` (antes `rhpack/firmware-emunand/`),
  `firmware.tmp/`, `firmware.ini`, `pedido-firmware.ini`, `sysnand_fw.txt` e
  `ler-sysnand.flag`, todos em `switch/rh-launcher/`. Mudados no RH Boot (`rhboot_fw.h`,
  `gui_rhboot.c`, `bootloader/main.c`) e nos textos.

### E5-9 — Versão da NAND original "a cada boot"
- O bootloader não tem as chaves do BIS nem espaço (≈ 3,5 KB livres no payload) para ler a
  SYSTEM. **Padrão escolhido:** quando o RH Boot liga a **NAND original**, o bootloader grava
  `switch/rh-launcher/ler-sysnand.flag` (gancho `// RH Boot (5)` antes dos 3 `hos_launch`). No
  boot seguinte, com o sinal (ou sem o `sysnand_fw.txt`), o autoboot é cancelado, o Nyx lê a
  versão (package1 + versão da SYSTEM, só leitura, chaves só na RAM e apagadas no fim; ~1 s),
  grava `sysnand_fw.txt` e liga a entrada padrão (segurar VOL- fica no menu). A cópia do
  firmware também grava o arquivo. Assim o arquivo está sempre certo: a NAND original só muda
  de versão quando é ligada.
- `sysnand_fw.txt`: `[nand_original]` `versao=`, `versao_num=`, `pkg1=`, `rhboot_suporta=`
  (o package1 está na tabela do RH Boot), `rhboot_pkg1_max=`, `erro=`.
- `RH_FW_PKG1_MAX` (`rhboot_fw.h`) = última entrada das tabelas de package1 do bootloader e do
  Nyx; o `build.py` confere e grava em `rh-aprovados.ini` (`[rh_boot] pkg1_max=`), para o RH
  Updater saber se já existe RH Boot para um firmware novo.

### E5-10 — Instalação do firmware na emuNAND (lógica do Daybreak)
- `source/amssu.c` é o cliente do `ams:su` do Daybreak (`troposphere/daybreak`, Atmosphère,
  **GPLv2**), adaptado e com crédito no cabeçalho. Por isso o `hbmenu.nro` do RH Launcher é
  distribuído nos termos da GPLv2 (código no repositório; anotado no `CREDITOS.txt`,
  `TERCEIROS.md` e `Bibliotecas-apps-nro.txt`).
- Passos como o Daybreak com "Preserve settings": GetUpdateInformation (confere a versão da
  pasta) → ValidateUpdate → SetupUpdate (1 MiB de memória de transferência, exFAT se a pasta
  tiver) → RequestPrepareUpdate com progresso → ApplyPreparedUpdate → reinício no RH Boot →
  apaga `firmware/`. Nada de reset de fábrica.
- **Padrão escolhido (exFAT):** instala com o driver exFAT quando a cópia tem. Se a cópia não
  tem e a emuNAND **hoje** tem o driver (título 010000000000081B na NAND do sistema, lido pelo
  ncm), recusa: o microSD exFAT pararia de abrir. Sem exFAT nos dois lados, instala sem (microSD
  FAT32, o recomendado do pack).
- **Só com o carregador ligado** (a janela espera o carregador). A janela mostra a versão
  copiada, a da emuNAND, o tamanho e o espaço livre.
- Uma cópia com versão igual ou menor que a da emuNAND é apagada ao abrir o launcher, sem
  perguntar.

### E5-11 — Estados da linha "Firmware"
| Situação | Linha | A faz |
|---|---|---|
| Ligado na NAND original | "só na emuNAND" | nada |
| Falta `sysnand_fw.txt` | "reinicie uma vez" | nada |
| Firmware copiado mais novo que a emuNAND | **Instalar** | janela de instalação (E5-10) |
| NAND original = emuNAND | **Preparar** | atualiza Atmosphère (+Horizon OC) e RH Boot se houver versão nova, reinicia; depois (ou se já estão em dia) mostra: "Agora você pode atualizar a NAND original pelo jeito normal da Nintendo (Configurações do sistema > Sistema > Atualização do sistema)." e grava `preparado=1` (a mensagem volta ao abrir a aba) |
| NAND original mais nova, Atmosphère e RH Boot instalados a suportam | **Atualizar firmware** | grava `pedido-firmware.ini` e reinicia no RH Boot (E2.6-6), que copia sem mostrar o menu e volta para a emuNAND |
| NAND original mais nova, existem versões que a suportam | **Preparar** | atualiza o que falta e reinicia |
| NAND original mais nova e sem Atmosphère ou RH Boot para ela | **Esperar** | aviso |
| package1 que o RH Boot instalado não conhece | **Preparar** se o `pkg1_max` da release cobre, senão **Esperar** | |
| emuNAND mais nova | nada a fazer | |
- O botão manual pedido no prompt já existia (RH Boot > Avançado > "Atualizar firmware da
  emuNAND", E2.6); só o caminho mudou.

### E5-12 — Testes no PC e o que só o console mostra
- `apps/rhlauncher/testes/updater-pc.sh`: compila a lógica com `-DRHL_TESTE_PC` e roda 12
  cenários (79 conferências) contra um GitHub falso local (`servidor-falso.py`) e um microSD
  falso: ver versões, atualizar um app, atualizar tudo, recusas, RH Boot sem RHBT, arquivo em
  uso, SHA-256 errado, bateria baixa, firmware não confirmado, release do RH privada, estados
  do firmware, instalação do firmware copiado. **Todas passaram.** `tela-pc.sh` desenha 8 telas
  do updater; `logica-pc.sh` continua 34/34.
- `.nro` compilado na nuvem com o devkitPro (só avisos de truncamento de texto); RH Boot
  compilado (payload 111.832 B). Build completo do pack: zip conferido, `build/release/` gerado.
- Só o console mostra: TLS/curl de verdade, `nifm`, bateria, `ams:su`, reinício pelo `bpc:ams`
  (Erista) e pelo modchip (Mariko), leitura da SYSTEM da NAND original e o tempo da instalação.

## Forwarder do RH Launcher — Etapa 5b (prompt 5b) (17/12/2026)

Objetivo: um `.nsp` com o ícone "RH Launcher" no menu do Switch que abre `sdmc:/hbmenu.nro` com memória
cheia. Script no repositório: `rhpack/tools/forwarder.py` (sem chave dentro).

### E5b-1 — Forwarder base: `switchbrew/nx-hbloader` (o original)
- O fork do natinusala (hbloader que lê `romfs:/nextNroPath`) é de 2019 e **não compila** com a libnx
  atual (`IpcParsedCommand`, `fatalSimple`, `threadCreate` com 6 argumentos).
- O nx-hbloader original (página original no GitHub, licença ISC) já abre um `.nro` pelo caminho:
  `#define DEFAULT_NRO "sdmc:/hbmenu.nro"`, que é exatamente o caminho do RH Launcher. Não precisa de
  romfs nem de patch no código. O script só confere que o `DEFAULT_NRO` continua igual e troca o
  ID do título e o nome no `hbl.json` (vira o `main.npdm`).
- Compilado na nuvem em `/tmp/rhforwarder` (commit `82b9512`, sem avisos). Conferido: o ID
  `0552484C41000000` está no `main.npdm`, e o `control.nacp` tem nome "RH Launcher" e autor "Rholow".
- Rodando como aplicativo, o hbloader ganha a memória do aplicativo, e o RH Launcher e o que ele abre
  rodam com memória cheia, como no jogo fixo com R.

### E5b-2 — `.nsp`: exefs + control, sem romfs e sem logo
- `exefs/main` (`hbl.nso`) + `exefs/main.npdm`; `control/control.nacp` (nacptool, versão 1.0.0) +
  `control/icon_AmericanEnglish.dat` (`apps/rhlauncher/forwarder/icon.jpg`, 256×256 JPEG baseline).
- hacBrewPack com `--keyset <cópia temporária> --titleid 0552484C41000000 --noromfs --nologo`;
  keygeneration padrão do hacBrewPack (a mais baixa, abre em qualquer firmware).
- Nome do arquivo: `RH Launcher [0552484C41000000].nsp`. Autor do forwarder: **Rholow** (o
  `forwarder/LEIA-ME.md` dizia "RH Pack"; corrigido).

### E5b-3 — Nesta sessão o `.nsp` **não** foi gerado
- **hacBrewPack:** `https://github.com/The-4n/hacBrewPack` não pôde ser baixado nesta sessão na nuvem
  (o clone pede login, o que no GitHub significa repositório inexistente ou fechado, e o acesso pela
  sessão recusa o repositório). A regra é usar só a página original, então nenhum fork nem cópia foi
  usado. No PC, o script baixa da página original; se ela não existir mais, ele para com erro no clone.
- **prod.keys:** o arquivo existe em `RhOS/prod.keys` no Drive (14 053 bytes; só o nome e o tamanho
  foram consultados). **Não foi baixado.** O conector do Drive não salva o arquivo em disco: devolve o
  conteúdo inteiro, em base64, dentro da conversa. Isso poria a chave no histórico da sessão,
  o que o prompt 5b proíbe ("nunca registre em log") e o CLAUDE.md também ("chaves nunca entram na
  nuvem"). Tratei como "não consegui acessar o Drive do jeito permitido": esta parte parou, sem
  inventar chave nem baixar de outro lugar. Nada foi lido, criado ou mudado no Drive.
- Por isso não existe ainda `RhOS/forwarders` no Drive. A subpasta deve ser criada pelo usuário
  ao enviar o primeiro `.nsp`.
- (Superado em 18/12/2026: os forwarders saem no GitHub Actions, workflow `forwarders`; nada roda no PC.)
  Caminho escolhido na época: o script roda **no PC** do usuário, onde a chave já está:
  `python3 rhpack/tools/forwarder.py --keyset /caminho/da/prod.keys`. Ele copia a chave para
  `/tmp/rhforwarder/keys/prod.keys` (permissão 600), nunca a lê nem imprime, e apaga `/tmp/rhforwarder`
  inteira num `finally`. Ele recusa uma chave, um `--tmp` ou uma `--saida` dentro do repositório.
- `/tmp/rhforwarder` desta sessão foi apagada no fim (só tinha código-fonte e builds; nunca teve chave).

### E5b-4 — Repositório
- `.gitignore` da raiz já tinha `*.nsp`, `*.keys` e `prod.keys` (conferido). Nenhum `.nsp` ou chave
  no git.
- O check do `build.py` já recusa `*.keys` e `*.nsp` no zip e na release, exceto `atmosphere/hbl.nsp`
  e `atmosphere/contents/*/exefs.nsp` (sysmodules), como estava desde a etapa 4.
- Instalação no console: `docs/instalacao.md`, seção "Ícone RH Launcher no menu do Switch":
  baixar de `RhOS/forwarders`, copiar para `switch/rh-launcher/`, DBI → Browse SD Card → o `.nsp` →
  Install → SD Card, só na emuNAND.

## RH Setup e extras — Etapa 6 (prompt 6) (17/12/2026)

Assistente da primeira vez (`rhpack/apps/rhsetup`, `.nro` com libnx + SDL2, a mesma tela do RH Launcher)
e os extras no `packages.json`. As escolhas feitas sem perguntar estão em "Escolhas do Claude Code"
(no fim deste arquivo, antes das Pendências). `docs/horizon-oc.md` não existe no repositório (nem uma
seção "RH Setup e extras" aqui antes deste prompt); o que vale do Horizon OC está nas E2.5-x e no
`packages.json`.

### E6-1 — Plano das telas
Cabeçalho "RH Setup", passo "1 de 3"… e o mesmo rodapé de botões do RH Launcher
(A Escolher · X Pular · B Voltar · + Sair). Cada tela pode ser pulada (X); B volta uma tela.
1. **Tema** — lista os `.nxtheme` de `sdmc:/themes/` (e um nível de subpasta), por nome. A abre o
   NXThemes Installer já instalando o tema: o NXThemes 3.0.2 aceita argumento
   (`installtheme=<caminho>`, com `(_)` no lugar de espaço; `SwitchThemesNX/source/main.cpp`,
   `GetArgsInstallList`). Sem nenhum `.nxtheme`: texto de como mandar um pelo RH Transfer para
   "Temas". Sem o NXThemes no microSD: o passo a passo para aplicar à mão.
2. **Perfil do Horizon OC** — Original (padrão), Seguro, Desempenho. Modelo pelo
   `setsysGetProductModel`: Aula = OLED, Hoag = Lite, Iowa (Switch V2, Mariko) = arquivos do OLED
   (o Horizon OC 2.6.2 só trata o Hoag diferente em `GetMaxAllowedHz`). Erista e outros: só Original.
   Mostra os MHz de cada perfil lidos de `config/horizon-oc/rhpack/<perfil>-<modelo>.ini`.
3. **App fixo** — lista os jogos e apps instalados (`nsListApplicationRecord` +
   `nsGetApplicationControlData`) com nome, ID e a etiqueta "Demo" (bit 0 do `attribute_flag` do NACP);
   as demos vêm primeiro. Primeiro item: "Nenhum". Texto: abrindo o app entra o homebrew com memória
   cheia; segurando R abre o jogo normal; sugestão de demo grátis; vale depois de reiniciar.
4. **Fim** — resumo (tema, perfil e modelo, app fixo) e o aviso de reiniciar se o app fixo mudou.

### E6-2 — Arquivos que o RH Setup grava
- `sdmc:/config/horizon-oc/config.ini`: a seção `[A111111111111111]` (perfil global). Original apaga a
  seção; Seguro/Desempenho trocam a seção pelas chaves `[values]` do arquivo do modelo. É o que o
  pacote "RH Perfis" do Ultrahand faz. Resto do arquivo intacto; hoc.kip e undervolt não são tocados.
- `sdmc:/atmosphere/config/override_config.ini`, seção `[hbl_config]` (ver E6-3).
- `sdmc:/switch/rhsetup/estado.ini` (tela atual, escolhas, `concluido=`) e `log.txt`.
- Gravação sempre por `.tmp` → apaga o antigo → renomeia (como o RH Launcher, E4-4).

### E6-3 — App fixo no `program_id_0` (muda a E4-6)
O prompt 6 pede `program_id_0` = app escolhido com `override_key_0=!R` (abrir = homebrew com memória
cheia; segurando R = jogo). Para o Álbum continuar abrindo o RH Launcher (E4-5), ele vai para o
`program_id_1=010000000000100D` com `override_key_1=!R` (o Atmosphère aceita 8 pares,
`cfg_override.board.nintendo_nx.inc`). Sem app fixo, o arquivo fica como no zip: `program_id_0` =
Álbum com `!R` e sem `program_id_1`. O aviso de app pesado do RH Launcher passa a dizer "Abra pelo
app fixo" (sem "segurando R").

### E6-4 — Primeira abertura pelo RH Launcher (a menor mudança)
No `main.c` do RH Launcher, antes da tela: se `sdmc:/switch/rhsetup/rhsetup.nro` existe e o
`estado.ini` do RH Setup não tem `concluido=1`, o launcher chama `envSetNextLoad` para o RH Setup e
sai. Contra laço de travamento: antes de abrir, o launcher cria `sdmc:/switch/rhsetup/abrindo`; o RH
Setup apaga ao começar. Se o arquivo ainda estiver lá, a última abertura falhou e o launcher não
abre o RH Setup sozinho (vai para o log). Como fica em `/switch/rhsetup/`, o RH Setup aparece na lista
do RH Launcher para abrir de novo. Ao abrir o NXThemes, o RH Setup grava `concluido=0` e a tela 2:
quando o NXThemes fecha, o hbloader abre o launcher, que abre o RH Setup de novo na tela 2.

### E6-5 — Código (`rhpack/apps/rhsetup`)
- `source/assistente.c`: as 4 telas, o estado e as ações (sem SDL nem pad, testável no PC).
  `source/arquivos.c`: leitura e troca de seção de `.ini`, perfis do Horizon OC, `override_config.ini`,
  `estado.ini`. `source/sistema.c`: modelo, apps instalados, temas, `envSetNextLoad` (no PC, dados
  falsos). `source/tela.c`: as funções de desenho copiadas do RH Launcher + a tela do assistente
  (lista à esquerda, cartão de explicação à direita, passos no lugar das abas) e a reserva em texto.
- `Makefile` do template do RH Launcher (`TARGET := rhsetup`, "RH Setup", 0.1.0, só SDL2 + SDL2_ttf);
  `compilar.sh` grava `rhpack/build/switch/rhsetup/rhsetup.nro`; ícone por `gerar-icone.py`.
- Testes no PC: `testes/logica-pc.sh` (43 conferências: temas, argv do NXThemes, vírgula recusada,
  volta do NXThemes na tela 2, perfis OLED/Lite, Original apaga só a seção, app fixo e "Nenhum",
  outra seção do `override_config.ini` intacta, B/X/+, concluído) e `testes/tela-pc.sh` (11 imagens:
  as 4 telas, caixas, sem temas, sem NXThemes, Lite, Erista, lista longa). Conferidas a olho.
- RH Launcher: `abrir_rhsetup()` no `main.c` (E6-4), constantes em `config.h`, o texto do aviso de app
  pesado ("Abra pelo app fixo (escolhido no RH Setup).") em `tela.c` e no `pesados.txt` padrão.
  `testes/logica-pc.sh` do RH Launcher: 34/34.
- Docs: `instalacao.md` (app fixo pelo RH Setup e à mão no `program_id_0`), `testes.md` partes 9, 12 e 13.
- Só o console mostra: NXThemes recebendo o argumento, `nsListApplicationRecord` no modo Álbum,
  `setsysGetProductModel`, a volta pelo hbloader e o `override_config.ini` depois de reiniciar.

### E6-6 — Drive
Pasta "RhOS" do Drive procurada (só leitura) por setup/assistente/override/nxtheme/`program_id_0`:
nada encontrado para o RH Setup; nada copiado nem mudado lá. A `prod.keys` não foi baixada.

### E6-7 — Extras no `packages.json` (parte B)
Todos ativos, das páginas originais. Repositórios conferidos pelo `git ls-remote`/`info/refs`
(resposta 200, sem redirecionamento: nenhum mudou de dono). Versões do dia (17/12/2026):

| Item | Repositório | Arquivo da release | Tag | Destino | Licença |
|---|---|---|---|---|---|
| Homebrew App Store | fortheusers/hb-appstore | `appstore.nro` | v2.3.2 | `switch/appstore/` | GPLv3 |
| PortNX | CostelaCNX/PortNX | `PortNX-v*.zip` (traz `switch/PortNX/PortNX.nro`) | v2.2.0 | raiz | GPLv3 |
| JKSV | J-D-K/JKSV | `JKSV.nro` | `12/02/2025` | `switch/JKSV/` | GPLv3 |
| sys-con | cathery/sys-con | `sys-con-*.zip` | v0.6.5 | raiz | GPLv3 |
| SysDVR | exelix11/SysDVR | `SysDVR.zip` | v6.3 | raiz | GPLv2 |
| Status Monitor | masagrator/Status-Monitor-Overlay | `Status-Monitor-Overlay.zip` | 1.4.1 | raiz | GPLv2 |

- **PortNX e a `prod.keys`:** o README só diz "prod.keys accessible to the homebrew", sem caminho; o código
  da v2.2.0 (`source/install/CryptoUtils.cpp`) gera a chave de cabeçalho pelo `spl` do console e não abre
  nenhum `.keys`. O LEIA-ME manda pôr em `switch/prod.keys` (o lugar comum dos homebrews) e diz que é
  do usuário. Nada pré-configurado (sem `config.json`).
- **Status Monitor:** o original é o do masagrator (o do `dist.zip` do Horizon OC é o fork do ppkantorski,
  baixado pelo `build.sh` do Horizon OC). 1.4.1 (19/05/2026) é feito com a libtesla; o README do
  Ultrahand diz "Existing Tesla overlays (`.ovl`) work as they are" (o Ultrahand troca o Tesla Menu).
  Só o console confirma. O `.ovl` do fork fica fora (`excluir` do Horizon OC no `packages.json` e no
  `updater.ini`) para não haver dois com o mesmo nome. Se o original não abrir no console, voltar ao fork
  (tirar o `excluir` e desligar o item).
- **`build.py`:** a tag descoberta pelo redirecionamento agora aceita `/` (a do JKSV é `12/02/2025`).
- **`updater.ini`:** os extras entram no RH Updater, **menos o JKSV**: as tags são datas `MM/DD/AAAA` e o
  RH Updater compara versões pelos números (12/02/2025 pareceria mais nova que 01/15/2026).
- sys-con e SysDVR são sysmodules com `boot2.flag`: ligados no boot (o prompt pede todos ativos).

### E6-8 — Build (parte C)
- `build.py`: o RH Setup entra em `APPS_NRO` (`apps/rhsetup/compilar.sh` → `switch/rhsetup/rhsetup.nro`),
  em `RH_COMPONENTES` e em `build/release/rhsetup.nro`. `updater.ini`: seção `[RH Setup]` (`rh=1`,
  `destino=/switch/rhsetup/`), para o RH Updater atualizar pela release do Rholow/rhos.
- `LEIA-ME.txt`: parte 5 (a demo para o app fixo), parte 11 (atualizar desfaz o app fixo), parte 13 (RH Setup e
  cada tela) e parte 14 (uma linha por extra; a `prod.keys` do PortNX).
- Build de 17/12/2026: 251 entradas, 52,6 MB (52.647.762 bytes); conferência "nunca no zip": nada
  encontrado. Nenhum arquivo teve de sair do pack. Os apps do RH foram compilados na nuvem
  (`tools/preparar-nuvem.sh` já tinha deixado o devkitPro pronto).

## Streaming — Etapa 7 (prompt 7): GeForce NOW, Xbox Cloud Gaming e Moonlight (18/12/2026)

Três clientes de streaming no pack, no RH Launcher e no RH Updater, mais o plano dos forwarders
(o workflow que gera os `.nsp` vem no próximo prompt). As escolhas feitas sem perguntar estão em
"Escolhas do Claude Code" (C7-x).

### E7-1 — Repositórios e releases
Conferidos pelo `git ls-remote`/clone das páginas originais (leitura). Nesta sessão a API e os
downloads do github.com estavam fechados para repositórios de terceiros (403 do proxy da sessão,
até para o hekate, que baixava antes), então **nenhum `.nro` foi baixado** e o lock não ganhou os
SHA-256 (ver Pendências). O nome de cada arquivo da release saiu dos scripts de release de cada
repositório.

| No pack | Repositório | Arquivo da release | Última tag estável vista | Destino | Licença |
|---|---|---|---|---|---|
| GeForce NOW | OpenCloudGaming/OpenNOW-Switch | `SwitchNOW-*.nro` → `opennow.nro` | v0.0.12 | `switch/opennow/` | MIT |
| Xbox Cloud Gaming | rmrf404/green-nx | `green-nx.nro` | v1.0.30 (há v1.0.31pre2) | `switch/green-nx/` | GPLv3 |
| Moonlight (streaming do PC) | XITRIX/Moonlight-Switch | `Moonlight-Switch1-*.nro` → `moonlight.nro` | v1.5.0 | `switch/moonlight/` | GPLv3 |

- **OpenNOW mudou de lugar:** `OpenCloudGaming/OpenNOW` (o do prompt) é o cliente do PC e não tem
  `.nro`. O README dele aponta o cliente do Switch: `OpenCloudGaming/OpenNOW-Switch` (mesmo dono).
  O `.nro` da release se chama `SwitchNOW-<versão>.nro` (`.github/workflows/switch-release.yml`,
  `scripts/package-release.sh`) e o app guarda conta e ajustes em `switch/SwitchNOW/` (nome herdado,
  README). Licença MIT: `licencas/MIT-OpenNOW-Switch.txt` (LICENSE do commit `730704d`).
- **green-nx:** o README manda copiar `green-nx.nro` e guarda tokens em `switch/green-nx/`. O workflow
  só gera artefato; o nome da release vem do README. As tags `…preN` devem ser pre-release: o build e
  o RH Updater só pegam a última estável (`releases/latest`).
- **Moonlight-Switch:** a release tem `.nro` do Switch 1 e `.zip` do Switch 2
  (`scripts/ci/collect_release.py`: `Moonlight-Switch1-<tag>.nro`). Só o do Switch 1 entra. O README
  sugere `switch/Moonlight-Switch/`; o prompt pede `switch/moonlight/moonlight.nro` e assim ficou
  (o app cria `switch/Moonlight-Switch/` para ajustes e log, como antes).
- `packages.json`: os três com `versao: latest`, `renomear` e `nomes_conhecidos` (para o build sem API).
  `nomes_conhecidos` foi **deduzido dos scripts**, não visto na página da release: se o nome não bater,
  o build para com erro claro (`escolher_assets`) e é só corrigir.

### E7-2 — RH Launcher
- `config.h`: tabela `RHL_NOMES_*` (nome do arquivo → nome mostrado): `opennow.nro` = "GeForce NOW",
  `green-nx.nro` = "Xbox Cloud Gaming", `moonlight.nro` = "Moonlight (streaming do PC)". O nome do RH
  vale no lugar do nome do NACP (`apps.c`, `adicionar`).
- O aviso "abra pelo app fixo, não pelo Álbum" é o de app pesado (E4-5, E6-4): os três entram no
  `pesados.txt` do `sd-overlay` e no padrão que o launcher cria (`RHL_PESADOS_PADRAO`).
- `testes/logica-pc.sh`: 36/36 (2 novas: `pesados.txt` padrão e o nome do Moonlight).

### E7-3 — RH Updater
- `updater.ini`: seções `[GeForce NOW]`, `[Xbox Cloud Gaming]` e `[Moonlight (streaming do PC)]`, das
  releases originais, com `pacote=` apontando para o `packages.json`. `build.py` conferiu: 20
  componentes. `UPD_MAX_COMP` subiu de 20 para 32 (o leitor parava no 20º).

### E7-4 — Forwarders (plano; o workflow vem no próximo prompt)
Mesma base do RH Launcher (E5b): `switchbrew/nx-hbloader` com o `DEFAULT_NRO` trocado pelo caminho do
app, `.nsp` com exefs + control, sem romfs e sem logo. IDs na faixa `05…` de homebrew, com "RHL" +
uma letra em ASCII, terminando em `000` como o do RH Launcher; nenhum repete o do RH Launcher
(`0552484C41000000`, "RHLA") nem o do RH-Emu (`0552484C45000000`, "RHLE").

| Forwarder (nome no menu) | Abre | Title ID | Letra | Ícone |
|---|---|---|---|---|
| GeForce NOW | `sdmc:/switch/opennow/opennow.nro` | `0552484C47000000` | G | o ícone do próprio `.nro` (seção ASET da release) |
| Xbox Cloud Gaming | `sdmc:/switch/green-nx/green-nx.nro` | `0552484C58000000` | X | o ícone do próprio `.nro` (seção ASET da release) |
| Moonlight (streaming do PC) | `sdmc:/switch/moonlight/moonlight.nro` | `0552484C4D000000` | M | o ícone do próprio `.nro` (seção ASET da release) |

- Autor no NACP: Rholow (como o do RH Launcher). Arquivos: `<Nome> [<Title ID>].nsp`.
- O ícone sai do `.nro` baixado na hora do workflow (o mesmo que o RH Launcher mostra), convertido
  para 256×256 JPEG baseline; nada de ícone de terceiros guardado no repositório.
- **18/12/2026 — forwarders pelo GitHub Actions:** workflow `forwarders` (só manual: todos, rhemu, rhlauncher, geforcenow, xboxcloud ou moonlight) gera os cinco `.nsp` com a chave do segredo `PROD_KEYS` (arquivo temporário apagado no fim), monta por `tools/nsp_pack.py` (o hacBrewPack original não existe mais), confere com o hactool e publica só como artefato de 1 dia, nunca na release nem no zip; o nome no menu do Moonlight é "Moonlight"; só instala com sigpatches, que não fazem parte do pack; segredo ainda não criado (`rhemu/docs/decisoes.md` D-59, D-60, D-79; `rhemu/docs/pendencias.md` P-4).

### E7-5 — Documentos
- `LEIA-ME.txt` parte 15 (os três, abrir pelo app fixo, contas, e a linha do Sunshine
  `LizardByte/Sunshine` no PC, que o Rholow instala por conta própria).
- `docs/testes.md` parte 14 (abrir pelo app fixo, entrar na conta, rodar um jogo de teste).

## Escolhas do Claude Code

Escolhas feitas sem perguntar no prompt 6 (regra do prompt: escolher o padrão mais razoável, anotar e seguir).

- **C6-1 — App fixo no `program_id_0` e Álbum no `program_id_1`** (E6-3). O prompt pede o app no
  `program_id_0` com `!R`; para o Álbum não deixar de abrir o RH Launcher, ele foi para o `program_id_1`.
  Muda a E4-6 (que punha o app no `program_id_1` com `R`).
- **C6-2 — Perfil do Horizon OC é uma seção do `config.ini`, não um arquivo.** O prompt fala em apagar ou
  copiar `config/horizon-oc/profiles/A111111111111111.ini`; esse arquivo é do layout da 3.0. O Horizon OC
  2.6.2 do pack lê o perfil global da seção `[A111111111111111]` do `config/horizon-oc/config.ini` (como o
  "RH Perfis" já faz desde o prompt 1). O RH Setup troca essa seção.
- **C6-3 — Switch V2 (Iowa) usa os arquivos do OLED; Erista só tem Original.** O Horizon OC 2.6.2 só trata o
  Lite (Hoag) diferente nos limites portáteis.
- **C6-4 — Primeira abertura**: arquivo `abrindo` apagado pelo RH Setup **ao sair** (não ao começar), para
  um travamento não virar laço (E6-4). `concluido=1` também ao sair pelo "+" no meio.
- **C6-5 — Ao abrir o RH Setup de novo pela lista**, ele começa no passo 1 e marca "Atual" no perfil e no app
  que estão gravados; fechar no meio não faz o launcher abrir o assistente sozinho de novo.
- **C6-6 — Demos primeiro na lista de apps** (bit "Demo" do NACP), com a etiqueta "Demo", porque o prompt
  sugere usar uma demo grátis.
- **C6-7 — Temas com vírgula ou aspas no nome são recusados** com aviso: o NXThemes separa a lista de
  temas do argumento por vírgula.
- **C6-8 — Sem ícones dos jogos na lista do app fixo** (só nome e ID): menos memória no modo Álbum.

- **C6-9 — Destinos dos extras sem pasta no prompt:** JKSV em `switch/JKSV/`; PortNX, sys-con, SysDVR e
  Status Monitor como vêm nos zips (raiz).
- **C6-10 — Status Monitor original (masagrator 1.4.1) no lugar do fork do Horizon OC** (E6-7).
- **C6-11 — JKSV fora do RH Updater** (tags em data, E6-7).
- **C6-12 — `prod.keys` do PortNX em `switch/prod.keys`** no LEIA-ME (o PortNX não diz o caminho, E6-7).

Escolhas do prompt 7 (streaming):

- **C7-1 — OpenNOW pelo OpenCloudGaming/OpenNOW-Switch** (o link oficial do autor; o OpenNOW é o do PC).
- **C7-2 — Pasta e nome `switch/opennow/opennow.nro`** (o `.nro` da release é `SwitchNOW-<versão>.nro`;
  renomeado para o padrão `switch/<nome>/<nome>.nro`). Os dados continuam em `switch/SwitchNOW/`.
- **C7-3 — Só o `.nro` do Switch 1 do Moonlight** (`Moonlight-Switch1-*.nro`).
- **C7-4 — Aviso de "abrir pelo app fixo" pelo `pesados.txt`** (o mecanismo que já existe), sem tela nova.
- **C7-5 — Nomes do RH no lugar do nome do NACP** só para estes três (tabela em `config.h`).
- **C7-6 — `UPD_MAX_COMP` de 20 para 32** (folga para mais componentes).
- **C7-7 — Title IDs `0552484C47000000` (G), `0552484C58000000` (X) e `0552484C4D000000` (M)** e ícone tirado
  do próprio `.nro` da release (E7-4).
- **C7-8 — Sem os SHA-256 no lock nesta sessão:** downloads do GitHub fechados; nada inventado. O próximo
  build com acesso grava (o `build.py` já confere com o `digest` do GitHub quando a API responde).

Escolhas do prompt 8 (fechamento, 22/12/2026):

- **C8-1 — A sessão de 18/12 não deixou nada no main.** Não havia `build.yml` nem script de conferência no `main`
  nem em outro branch (último commit: `0b234a7`). O fechamento foi feito do começo.
- **C8-2 — `docs/horizon-oc.md` não existia** (já anotado na etapa 6). Criado agora com o que o pack usa do
  Horizon OC, tirado do `packages.json`, do `patch_hoc_kip.py`, do `sd-overlay` e das E2.5-x.
- **C8-3 — Lockpick_RCM e `.szs` liberados** nos CLAUDE.md, docs, `.gitignore` e checagem do zip (pedido do
  Rholow). O pack não traz nenhum dos dois: só entram se estiverem em `rhpack/meus-arquivos`. O RH Updater
  (`regras.c`) continua recusando baixar os dois e o RH Transfer continua aceitando só `.nxtheme`: são regras
  dos apps, não da checagem do zip.
- **C8-4 — `rhpack/tools/forwarder.py` virou histórico:** ao ser chamado, avisa que os forwarders saem no
  Actions e sai. O arquivo não foi apagado.
- **C8-5 — `rhemu/docs/teste-fase1.md`, `teste-s1.md` e `medir-fps.md` ficam como histórico.** Os dois primeiros
  já diziam isso no topo; o que vale é o `teste-final.md`.
- **C8-6 — As partes do build passam entre os jobs pelo cache do Actions.** A cota de artifacts da conta estava
  cheia ("Artifact storage quota has been hit"; este repositório não tinha nenhum artifact guardado) e
  derrubava o build no envio, com tudo compilado. O artifact de 3 dias continua, mas falhar nele não derruba o
  build; os builds saem do cache assim que a release é publicada. Release não conta nessa cota. O
  `forwarders.yml` (não mexido) depende de artifact: com a cota cheia, ele falha em "Publicar como artefato".
- **C8-7 — Versões travadas:** nada mais usa `latest` no `packages.json`; troca de versão só de propósito. Tabela
  "versão usada x mais nova" abaixo.
- **C8-8 — DBI PT-BR 921 foi republicado pelo autor:** a mesma tag 921 do DBIPatcher ganhou arquivos novos em
  21/12/2026 (v0.0.124, enviados pelo `rashevskyv`, dono do repositório; a página avisa "Release updated" e lista
  as mudanças: tailandês, árabe e húngaro, correção no Activity log). O `DBI.nro` e a tradução mudaram de
  SHA-256 e `translation_PTBR.bin` virou `translation_ptbr.bin`. O build parou por causa do lock, como devia. Os
  arquivos de 17/12 não estão mais na página, então valem os novos: SHA-256 trocados no lock e nome trocado no
  `packages.json`, no `updater.ini` e no teste do RH Updater. O conteúdo do `DBI.nro` não foi analisado; a
  origem é a página original. Se a tag for trocada de novo, o build para e mostra quem enviou e quando.
- **C8-9 — `build.py` confere todos os componentes antes de parar** e lista todos os problemas de uma vez. Ele
  também para se algum app do RH não compilar ou faltar (antes seguia sem o app).
- **C8-10 — RH-Emu:** o workflow `RH-Emu` só testa, não gera arquivo; o `build.yml` compila o `rhemu.nro` do
  mesmo código do `main` e só publica se o `testar-ci.sh` passar. Os testes levam uns 40 min: o resultado fica
  em cache pelo código do RH-Emu, e só estouro do limite de tempo do ctest dá direito a uma 2ª tentativa.
  Entrou no RH Updater (`[RH-Emu]`) e o `pesados.txt` passou de `RH-Emu.nro` para `rhemu.nro`, o nome real (o
  aviso de "abra pelo app fixo" não aparecia).
  Game Boy, Game Boy Color, Mega Drive, Master System, Game Gear, Game Boy Advance e PlayStation entraram no
  `main` durante este fechamento (S4b, D-81 a D-84, completa) e vão na v0.1: LEIA-ME, pastas de jogos e licenças
  (SameBoy, ares, ymfm, SkyEmu e Cult-of-GBA, em `RH-Emu-avisos.txt`) acompanharam. A BIOS do GBA dentro do
  `rhemu.nro` é a livre do Cult-of-GBA (MIT), escrita do zero, não a da Nintendo; a do PlayStation é a do dono.
- **C8-16 — Build do `main` não é mais cancelado por push novo:** o novo espera o atual terminar (só o último
  fica na fila). Com ~40 min de testes do RH-Emu e pushes seguidos da S4b, dois builds foram cancelados perto do
  fim e a pré-release nunca saía. A v0.1 sai por um run de versão, que não é cancelado e passa pelos
  mesmos testes.
- **C8-17 — Tag `v0.1` pelo Actions:** o push da tag foi recusado nesta sessão (HTTP 403). A release sai por
  **Run workflow** com `versao` = `v0.1`, e o próprio Actions cria a tag. O mesmo caminho serve para a v0.2.
- **C8-18 — 1ª tentativa da v0.1 parada pelo teste `nes`:** passou de 25 min no qemu duas vezes seguidas (máquina
  lenta do Actions; o mesmo código passou em outro run). Nada foi publicado. A sessão do RH-Emu dividiu o teste em
  três, que correm juntos, e o problema sumiu.
- **C8-19 — "Resource not accessible by integration" ao publicar:** o token do Actions não cria tag num commit cujos
  workflows são diferentes dos do `main` atual. Acontece se um push mudar `.github/workflows` enquanto um build antigo
  termina; o build seguinte publica. Para uma versão: não mudar workflow enquanto ela roda, ou rodar de novo.
- **C8-11 — A release leva também os arquivos que o RH Updater procura** (`RH-Boot.zip`, os `.nro` do RH,
  `hoc.kip`, `rh-aprovados.ini`). São os mesmos do zip.
- **C8-12 — RH Updater e repositório privado:** o console não entra no GitHub com conta, então não enxerga as
  releases do `Rholow/rhos` privado. LEIA-ME avisa e ensina a atualizar pelo zip.
- **C8-13 — `rhpack/meus-arquivos` fora da checagem do RH-Emu:** o `testar-ci.sh` recusa `.bin` e `.szs` no git
  e falharia com um Lockpick_RCM ou tema lá. O `build.yml` e o `rhemu.yml` tiram a pasta só do índice da cópia
  do Actions; a checagem dela é a do `build.py`. O código do RH-Emu não mudou.
- **C8-14 — `.nsp` que ficam no zip:** só os 8 que fazem parte do próprio Atmosphère e dos sysmodules
  (`atmosphere/hbl.nsp` e os `exefs.nsp` em `atmosphere/contents`). Sem eles o homebrew e os sysmodules não
  funcionam. Nenhum forwarder nem jogo; a checagem recusa qualquer outro `.nsp`.
- **C8-15 — Conferência automática:** `tools/conferir.py` roda em todo build, com os itens da etapa 2 do prompt 8
  e a checagem dos dois zips, e derruba o build se algum falhar.

Versões da v0.1 (conferidas no Actions em 22/12/2026): **nenhum item tinha release mais nova**. O build refaz esta
tabela a cada vez (log de "Montar (build.py)"); é por ela que a próxima versão começa.

| Item | Usada | Mais nova em 22/12/2026 |
|---|---|---|
| Hekate | v6.5.6 | v6.5.6 |
| Atmosphère | 1.12.3 | 1.12.3 |
| Horizon OC | 2.6.2 | 2.6.2 |
| Ultrahand Overlay | v2.6.5 | v2.6.5 |
| nx-ovlloader | v2.0.4 | v2.0.4 |
| DBI (PT-BR) | 921 | 921 |
| DBI (config) | 912ru | 912ru |
| MissionControl | v0.16.2 | v0.16.2 |
| NXThemes Installer | nxt-3.0.2 | nxt-3.0.2 |
| sys-ftpd-light | 1.0.5 | 1.0.5 |
| Homebrew App Store | v2.3.2 | v2.3.2 |
| PortNX | v2.2.0 | v2.2.0 |
| JKSV | 12/02/2025 | 12/02/2025 |
| sys-con | v0.6.5 | v0.6.5 |
| SysDVR | v6.3 | v6.3 |
| Status Monitor | 1.4.1 | 1.4.1 |
| OpenNOW | v0.0.12 | v0.0.12 |
| green-nx | v1.0.30 | v1.0.30 |
| Moonlight-Switch | v1.5.0 | v1.5.0 |

O Atmosphère 1.12.3 é o que o `ams_ver.txt` do Horizon OC 2.6.2 pede (`tools/conferir.py` lê no commit da release).

## Pendências
- Nada do RH Boot foi testado num console de verdade: seguir `docs/testes.md`. Só no PC
  (simulador da tela; no Atualizar firmware, chaves de teste falsas).
- ~~Instalação do firmware copiado: RH Launcher (lendo `rhpack/firmware-emunand.ini`, E2.6-4).
  Pedido automático de cópia: RH Updater (E2.6-6).~~ Feito na etapa 5 (E5-10, E5-11).
- E2.4-5: um `nyx.bin` do hekate oficial da **mesma** versão ainda é carregado (sem a tela do
  RH Boot). Exigiria uma marca própria no `nyx.bin`; anotado, sem mudança.
- Tempo real das cópias (emuNAND e firmware), exFAT e Erista (TSEC) só no console.
- RH Transfer: código do servidor de envio do RhOS (rhos-emu, Rust) não encontrado; reescrito do zero (E3.0-2).
  Talvez esteja no `ubuntu-backup.tar.gz` (68 GB) do Drive (E3.1-5); não aberto.
- RH Transfer: conferir no console o que acontece com o envio ao apertar HOME ou o console dormir (notas 4.9).
- ~~RH Transfer: textos das licenças das bibliotecas do `.nro` em `rhpack/licencas/` e linha no `CREDITOS.txt` ao entrar no zip (E3.2-5).~~ Feito na etapa 4 (E4-8).
- RH Launcher: nada testado no console (seguir `docs/testes.md`, parte 9). Toque na tela fica para depois (E4-1).
- RH Launcher: confirmar o nome de arquivo `.nro` do OlympusPort no `pesados.txt` quando existir (E4-5). O do RH-Emu é `rhemu.nro` (C8-10).
- ~~RH Launcher: instalar o firmware copiado pelo RH Boot (`rhpack/firmware-emunand.ini`, E2.6-4) continua pendente; não entrou neste prompt.~~ Feito na etapa 5.
- RH Updater: nada testado no console (seguir `docs/testes.md`, parte 10).
- RH Updater: publicar as releases do RH num repositório **público** (ou deixar o `Rholow/rhos`
  público) para RH Boot/Launcher/Transfer e a lista aprovada funcionarem no console (E5-5).
- ~~RH Updater: criar a primeira release `v0.1` com os arquivos de `build/release/` (E5-5).~~ Feito no prompt 8 pelo workflow `build`.
- ~~Forwarder `.nsp` do RH Launcher: gerar no PC com `tools/forwarder.py`.~~ Feito no GitHub Actions (workflow
  `forwarders`, D-79/D-80). Falta só o teste no console (`docs/testes.md`, parte 15).
- ~~RH Setup (prompt 6): gravar o ID do app fixo em `program_id_1` (não em `program_id_0`, E4-6).~~ Mudou no prompt 6: app fixo em `program_id_0`, Álbum em `program_id_1` (E6-3, C6-1).
- RH Setup: nada testado no console (seguir `docs/testes.md`, parte 12).
- ~~Streaming (prompt 7): rodar o `build.py` com acesso às releases do GitHub para baixar OpenNOW-Switch,
  green-nx e Moonlight-Switch e gravar os SHA-256 no `packages.lock.json`; conferir se os nomes de
  `nomes_conhecidos` (deduzidos dos scripts de release) batem (E7-1).~~ Feito no
  prompt 8: os nomes batem e os SHA-256 estão no lock.
- Streaming: forwarders dos três (workflow no próximo prompt, IDs em E7-4) e testes no console
  (`docs/testes.md`, parte 14).

## Prompt A: auditoria e correções da v0.1 (23/12/2026)

A lista do que estava errado está em `auditoria-v0.1.md`.

- **C9-1 — RH Updater quando o console não enxerga as releases do RH Pack.** 404 no repositório do RH = privado,
  inexistente ou sem release: as cinco partes do RH mostram "Pelo zip" / "Atualize pelo zip da release" (não é erro, não
  entra na contagem de erros). Limite de pedidos (403/429) e falha de rede continuam erro, porque passam sozinhos.
  A release do RH é pedida uma vez só por procura.
- **C9-2 — Atmosphère e Horizon OC.** Sem a lista aprovada, a combinação aprovada é a que está instalada (o zip só traz
  pares aprovados). "Em dia" se não há mais nova na página original; "Travado" só se há, com o motivo na linha e o texto
  inteiro no A. Um dos dois já certo não segura mais o outro. O "Preparar" do firmware não diz mais que está pronto
  quando uma consulta falhou ou quando o RH Boot só atualiza pelo zip.
- **C9-3 — `switch/rh-launcher/fonte-rh.ini`** é o único lugar com o endereço das partes do RH e da lista aprovada. Vale
  para tudo que tem `rh=1`; um `repositorio=` antigo nessas seções é ignorado. Aceita `dono/nome` ou o link colado;
  vazio ou inválido = tudo pelo zip. Continua apontando para `Rholow/rhos`. Se sumir, o RH Launcher cria de novo.
- **C9-4 — `extra_rh` com dois destinos:** o `hoc.kip` novo também vai para `rhpack/recuperar-oc/`, para a cópia de
  recuperação ser sempre da mesma versão do Atmosphère instalado.
- **C9-5 — Forwarders e cota de artifacts.** O `forwarders.yml` começa num job à parte (sem a chave) que apaga pela API
  todos os artifacts antigos do repositório, menos os de execuções em andamento. Se o envio falhar, o job "Resultado"
  lê a anotação do upload e termina com "COTA DE ARTIFACTS CHEIA" e o que fazer, ou com a mensagem do GitHub se for
  outra coisa. Tudo em `tools/artefatos.py`, testado com uma API falsa (`tools/testes/artefatos_teste.py`).
- **C9-6 — Forwarders com o repositório público:** o workflow avisa que o artefato fica visível por 1 dia para quem tem
  conta no GitHub. Não bloqueia: publicar ou não é escolha do Rholow.
- **C9-7 — `rhpack/terceiros.lock`** (era `packages.lock.json`) é a lista única do que vem de fora: 20 arquivos dos 19
  itens com endereço, SHA-256 e tamanho; `nx-hbloader` e `hactool` por commit; imagens do devkitPro por digest. O build
  só lê (antes regravava a própria trava). Para com o motivo se um arquivo mudou, sumiu ou não está na lista, e olha
  todos os itens antes de parar. O cache de downloads só vale se a API confirmar que a origem continua igual. O que
  entrou em cada build fica em `rhpack/build/montado.json`, fora do git.
- **C9-8 — Aceitar uma troca ou subir uma versão:** mudar `versao` no `packages.json` (se for o caso) e rodar
  `python3 -I rhpack/tools/terceiros.py fixar "Item"` na nuvem; ele mostra o antes e o depois.
- **C9-9 — DBI PT-BR 921**, republicado pelo autor em 21/12/2026 (C8-8). SHA-256 fixados e conferidos de novo em
  23/12/2026, baixando da página original: `DBI.nro`
  `c600be16cc4835129ed28d441e2cfc56a5dbdbe208f2117c4254dd07a041a3ae`; `translation_ptbr.bin`
  `9d6ae5758333575d24321060eda135cb2b1c2370017ad1388cc4929f09809dd2`.
- **C9-10 — Ícones dos forwarders de streaming** saem do mesmo `.nro` que está no pack, não da última release.
- **C9-11 — Minutos do Actions** (troca a C8-16 e a parte de testes da C8-10): o `build` roda por push só quando muda
  `rhpack/` (sem `.md`), os scripts de compilar ou o próprio workflow. Push só em `rhemu/` roda só o `RH-Emu`; quando ele
  fica verde no `main`, chama o `build`, e o `rhpack/tools/decidir.py` só deixa montar se o que vai no pack mudou desde
  a última pré-release. Os testes do RH-Emu não se repetem no `build`: ele procura um run verde do `RH-Emu` com o mesmo
  código. Sem esse run, monta e confere mas não atualiza a pré-release; numa versão final, roda os testes ali mesmo.
- **C9-12 — Cache:** cada parte compilada (RH Boot, os três `.nro` do RH, `rhemu.nro`) fica guardada pelo código dela e
  pela imagem (`tools/chaves-cache.sh`), dividida entre os dois workflows. A imagem do devkitPro (2 a 3 GB) não vai para
  o cache: baixar do cache leva o mesmo que baixar do Docker Hub e tomaria a cota de 10 GB. O ganho vem de nem baixar a
  imagem quando a parte já está compilada. Downloads de terceiros ficam no cache pelo `terceiros.lock`.
- **C9-13 — Concurrency por job:** um run repetido do mesmo commit cancela o anterior enquanto ele compila, monta ou
  testa. O job Publicar tem grupo próprio e nunca é cancelado; e um build mais velho que termina depois não volta a
  pré-release para trás. O artifact de 3 dias saiu: só gastava a cota.
- **C9-14 — Consoles do RH-Emu num arquivo só:** o pack lê `rhemu/consoles.json` (o Prompt B cria, gerado pelo build do
  `rhemu`). Dele saem as pastas de jogos, a lista do LEIA-ME e a conferência. Enquanto não existir, vale
  `rhpack/consoles-reserva.json`, no mesmo formato. Se o arquivo do `rhemu` existir com erro, o build para em vez de usar
  a reserva calado. Diferença com o `sistemas.cpp` vira aviso, não erro.
- **C9-15 — PSP entra como pronto**, com a pasta `jogos/psp`: já roda desde a S5, e o LEIA-ME avisa que faltam os vídeos e
  parte das músicas (P-18 do RH-Emu). `extensoes` lista só o que abre de verdade: `.chd`, `.pbp` e `.cso` ficam de fora.
- **C9-16 — LEIA-ME sem depender de o repositório ser público ou privado:** ele estava privado e apareceu público em
  23/12/2026. Os textos valem nos dois casos (404 = entre com a conta; "Pelo zip" = o console não enxergou).
- **C9-17 — Pré-release nunca fica vazia:** o build de `d0b089f` falhou ao publicar. O GitHub recusa (403) mover a tag para
  um commit com workflows diferentes dos do `main` atual, e os arquivos já tinham sido apagados. Agora a tag vem
  primeiro, os arquivos são trocados um a um, e o `decidir.py alvo` escolhe um commit que o GitHub aceita.
- **C9-18 — Teste do RH Boot** (`rhpack/apps/rhboot/testes/menu-pc.sh`): o simulador das etapas 2.x não tinha sido
  guardado; este fica no repositório e roda no `build`. Usa o código de verdade do menu, do undervolt e dos `.ini` com o
  LVGL do hekate; só o hardware é falso. São 18 situações (criar emuNAND, falta de espaço, cancelar, Usar padrão, sem
  hoc.kip, só com VOL/POWER, undervolt com Sim e Não, pedido de firmware) e nenhum texto pode sair da janela. Não
  cobre a cópia da NAND, o boot nem o toque de verdade: isso é do teste no console.
- **C9-19 — `_ler_ini()` do RH Boot olha o tipo da seção antes do nome:** linha em branco do `hekate_ipl.ini` não tem nome
  e o código lia o endereço 0. No console não travava; achado pelo teste novo.
- **C9-20 — Os testes de tela rodam no `build`**, com SDL2 e OpenCV; a lista do que instalar está em
  `tools/preparar-testes.sh`, que o `preparar-nuvem.sh` também roda.

## Prompt B: unificação e v0.1 até o PSP (23/12/2026)

- **C10-1 — `rhemu/consoles.json` sai da tabela do RH-Emu.** A ferramenta `rhemu-consoles` (`rhemu/src/tools/consoles.cpp`)
  escreve o arquivo a partir de `rhemu/src/core/sistemas.cpp`: `pronto` = o console tem núcleo (vídeo, som e controle);
  `extensoes` = as da tabela menos `.chd`, `.cso`, `.cdi`, `.pbp` (P-16) e o `.exe` solto do PS1, que é programa de teste;
  `aviso` = campo novo da tabela (PS1 e PSP). O build do PC grava `rhemu/build/consoles.json` a cada compilação e o teste
  `consoles` do CI falha se o arquivo do git não for igual. O primeiro arquivo gerado saiu igual à reserva, então o pack e o
  LEIA-ME não mudam. A reserva `rhpack/consoles-reserva.json` foi apagada; sem o arquivo do RH-Emu o build para.
- **C10-2 — Um roteiro só para o teste no console: `rhpack/docs/teste-final.md`.** Ele dá a ordem (preparar o microSD,
  RH Boot, RH Transfer, RH Setup, RH Launcher, RH Updater, extras, RH-Emu console por console, streaming, forwarders, o
  que mandar) com os nomes exatos. `testes.md` e `rhemu/docs/teste-final.md` não foram apagados: viraram o detalhe de cada
  parte (o que a tela mostra, as linhas do log, o número da decisão), com um aviso no topo apontando para o roteiro único.
  O RH Transfer vem antes do RH Setup para o passo "Tema" ter um `.nxtheme`.
- **C10-3 — v0.2 = S6 (PS2), S7 e os chips de vídeo e som de Dreamcast, Saturn, N64, DS e 3DS.** Da S7 antiga, a entrada
  no pack, o forwarder, o RH Updater e o roteiro já estão feitos; ficam os saves na nuvem e o que sobrou do app.
- **C10-4 — Release refeita no lugar pelo Actions.** A sessão da nuvem não pode apagar release nem tag (o proxy responde
  403). O passo "Release da versão" do `build.yml`, num Run workflow com uma versão cuja tag é de outro commit, apaga a
  release e a tag e cria as duas de novo no commit do build, com os arquivos novos. Mesma versão no mesmo commit: só troca
  os arquivos, como antes.

## Prompt Forwarders: os .nsp com o repositório público (23/12/2026)

- **C11-1 — Forwarders com o repositório público, por decisão do dono.** O Prompt B não rodou o `forwarders.yml` porque o
  repositório estava público (PLANO, item 6). A trava era só essa decisão: o workflow já só avisava (C9-6). O dono decidiu
  rodar com o repositório público e torná-lo privado ele mesmo logo depois. O workflow continua sem trava de visibilidade
  e o aviso agora também lembra de deixar o repositório privado.
- **C11-2 — Nome do artefato com a versão do pack:** `forwarders-v0.1` em "todos" (a versão vem de `versao` no
  `rhpack/packages.json`) e `forwarders-v0.1-<app>` para um só. Retenção continua 1 dia. Os guias trocaram
  `forwarders-todos` por `forwarders-v0.1`.
- **C11-3 — Chave:** o passo da chave roda com `set +x` e um `trap` que apaga os arquivos intermediários (`entrada`,
  `decod`) se ele falhar no meio; o passo "Apagar a chave" (`if: always()`) passa `shred` em todo arquivo da pasta
  temporária, não só na `prod.keys`. O resto já estava certo: `umask 077`, pasta 700 e arquivo 600 em `$RUNNER_TEMP`,
  cada valor com `::add-mask::`, nada impresso, o hactool só com o caminho e a saída dele limpa de hexadecimal longo,
  e o artefato só com `$RUNNER_TEMP/forwarders/*.nsp`, conferido depois do envio.

## Prompt Forwarders + Rejunção: v0.1 completa com os forwarders (23/12/2026)

O prompt pede para anotar como C11-1, C11-2...; esses números já eram do Prompt Forwarders acima, então a numeração
continua no C11-4.

- **C11-4 — Os forwarders entram nos zips da release (decisão do dono; o prompt chama de C11-1).** Substitui a regra
  antiga (D-59, D-60, E5b e a raiz do `CLAUDE.md`) de que os `.nsp` dos forwarders nunca iam para release ou zip: os
  cinco entram em `rhpack/instalar/` nos dois zips (`RH-Pack-v0.1.zip` e `RH-Pack-v0.1-microSD.zip`), com o repositório
  público e sem prazo de retenção. O `forwarders.yml` perdeu o passo que avisava do repositório público e o
  `retention-days: 1` (o artefato fica com o padrão do repositório e o build apaga depois de publicar). Continua proibido:
  `.nsp` solto na release, qualquer outro `.nsp` (jogo) no zip ou em `meus-arquivos`, e chave, firmware, BIOS ou jogo em
  qualquer lugar.
- **C11-5 — O `build.yml` chama o `forwarders.yml` (`workflow_call`)** a cada pack montado, passando só o segredo
  `PROD_KEYS` (nada de `secrets: inherit`). A chave continua só no job dos forwarders: arquivo em `$RUNNER_TEMP` com
  `umask 077`, pasta 700 e arquivo 600, cada valor com `::add-mask::`, nunca impressa, `trap` nos intermediários e
  `shred` no passo "Apagar a chave" com `if: always()`. O job do pack só baixa o artefato com os `.nsp`.
- **C11-6 — Title ID ligado ao zip.** Sem a chave, o `.nsp` não mostra o Title ID. O `forwarders_ci.py` agora escreve
  no log, para cada um, `pronto: <arquivo> [<Title ID>] (<bytes>, sha256 <SHA-256>)` logo depois de o hactool conferir
  Title ID, NACP, ícone, npdm e CNMT. A conferência do build lê esse log e exige que cada `.nsp` dos dois zips tenha o
  mesmo SHA-256 e o Title ID esperado.
- **C11-7 — Pasta dos forwarders no microSD: `rhpack/instalar/`**, a mesma do destino "Jogos para instalar" do RH Transfer,
  que o `teste-final.md` (parte 9) e o LEIA-ME (parte 14) mandam abrir no DBI (Browse SD Card > rhpack > instalar). Só os
  cinco nomes do `forwarders_ci.py` são liberados, e só nessa pasta; um `.nsp` (ou `.xci`, `.nsz`, `.nca`) em
  `meus-arquivos` para o build. O LEIA-ME, parte 14, diz que eles já vêm no zip.
- **C11-8 — A conferência lê os logs do Actions.** `conferir.py --logs-run <run>` (no `build.yml`) e `--so-logs <run>`
  (no fim do `forwarders.yml`) baixam os logs dos jobs já terminados do run e falham se acharem um nome de chave da
  `prod.keys` seguido de valor, uma linha de `title.keys` ou a `prod.keys` em base64. Só o número da linha aparece, nunca
  o conteúdo. O segredo o GitHub já troca por `***`; esta é a segunda trava. Arquivo de chave, firmware, BIOS ou jogo nos
  zips continua pela lista "nunca no zip" do `build.py`, agora com os forwarders liberados só pelo nome e pelo lugar.
- **C11-9 — Raiz do `CLAUDE.md`:** a regra "Nenhum .nsp no zip nem na release" ganhou a exceção dos cinco forwarders em
  `rhpack/instalar/` dentro dos zips (C11-4). `.nsp` solto na release continua proibido.
- **C11-10 — RH Updater e RH Setup com o repositório público e depois privado: nada a corrigir.** Conferido em
  23/12/2026: sem login, `api.github.com/repos/Rholow/rhos/releases/latest` responde 200 com a v0.1 e os sete arquivos
  que o RH Updater lê (`RH-Boot.zip`, `RH-Launcher.nro`, `rh-transfer.nro`, `rhsetup.nro`, `rhemu.nro`, `hoc.kip`,
  `rh-aprovados.ini`); os zips com os forwarders não mudam esses nomes. Com o repositório privado a mesma consulta dá
  404, e o código já trata (C9-1, C9-2): as cinco partes do RH mostram "Atualize pelo zip da release", o Atmosphère e o
  Horizon OC ficam na combinação instalada, e os outros programas seguem pelas páginas originais, que são públicas. O
  `updater-pc.sh` testa os dois casos (parte 10, "repositório privado"): 115 certos, 0 falhas. O RH Setup não usa a
  rede (só lê e grava arquivos do microSD), então não depende do repositório: `logica-pc.sh` sem falha. O `payload.bin`
  continua sendo o RH Boot.
- **C11-11 — "A release tem só os dois zips"** = os únicos zips do pack são `RH-Pack-v0.1.zip` e
  `RH-Pack-v0.1-microSD.zip`, os dois com os forwarders, e nenhum `.nsp` solto. Os sete arquivos do RH Updater (C11-10)
  ficam: sem eles o console não acha as partes do RH (C9-1).
