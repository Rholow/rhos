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
  Para reaplicar num hekate novo: `grep -rn "RH Boot:"` mostra todos os pontos tocados.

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
**Riscos:** magic diferente quebra o "atualizar hekate" normal (é o que queremos, mas vira
regra: atualização só pelo RH Pack); fontes a mais aumentam o `nyx.bin` (limite de memória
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
**Faz:** poucos níveis fixos (Desligado / Leve / Médio) para o OLED (Mariko), gravando na
tabela CUST do `atmosphere/kips/hoc.kip`, com as mesmas conferências do
`tools/patch_hoc_kip.py` (CUST única, `custRev 7`, `kipVersion 262`); antes de gravar, copia o
kip para `rhpack/recuperar-oc/hoc.kip.bak`; depois ajusta `config/horizon-oc/config.ini`
(`is_first_load=1`, tira `crc32=`) para o sysmodule reler o kip.
**Arquivos:** `nyx/nyx_gui/frontend/rhboot_uv.c` / `.h` (novos), `gui_rhboot.c`, `nyx/Makefile`.
Não toca no código de energia do hekate.
**Riscos:** **o maior risco do RH Boot.** Valores errados → emuNAND trava/reinicia; layout do
kip muda a cada versão do Horizon OC (recusar se não bater, nunca "chutar"); Lite (Mariko) e
OLED usam os mesmos campos mas limites diferentes; o undervolt nunca vale para a NAND original
(o `hoc.kip` só entra na entrada `[emuNAND]`); precisa decidir os valores com dados do
Horizon OC (fora desta etapa).

### 2.7 — Avançado: Atualizar firmware da emuNAND + pacote final
**Faz:** o botão explica o passo e inicia a **emuNAND** (nunca a NAND original); a
atualização é feita pelo Daybreak dentro do HOS, com o firmware que o usuário põe no microSD
(o firmware nunca vem no pack). Opcional, a decidir: abrir o Daybreak direto.
Fecha o pack: código-fonte do RH Boot junto (GPLv2), LEIA-ME, revisão das decisões.
**Arquivos:** `gui_rhboot.c`; `rhpack/sd-overlay/LEIA-ME.txt`; `rhpack/build.py` (gera
`build/RH-Boot-src-v0.1.zip` do `apps/rhboot`, separado do zip do pack ou como um único
arquivo dentro dele, para não esbarrar no `*.md` da lista "nunca no zip");
`rhpack/packages.json` (tira a nota "Provisório").
**Riscos:** atualizar a emuNAND para um firmware que o Atmosphère/Horizon OC do pack ainda
não suporta (mostrar a versão máxima suportada); usuário confundir e atualizar a NAND original
(a tela tem de dizer claramente "emuNAND"); queima de fusíveis só acontece ao iniciar a NAND
original atualizada sem `autonogc` — manter `autonogc=1`.

---

## Pendências para confirmar com o usuário
1. Magic próprio ("RHBT") no 2.2: confirma que o RH Boot deve recusar `update.bin` de hekate
   oficial?
2. Valores dos níveis de undervolt (2.6).
3. No 2.7: só iniciar a emuNAND com instruções, ou tentar abrir o Daybreak direto?
4. Branch: o trabalho desta sessão fica no branch `claude/youthful-cerf-5w2yt7` (criado a
   partir do `main` atual); o merge no `main` é decisão sua.
