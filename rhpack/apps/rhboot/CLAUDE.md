# rhpack/apps/rhboot

Siga as regras do CLAUDE.md da raiz. Responda sempre em português do Brasil.

Mudou o menu? Rode `testes/menu-pc.sh [pasta]`: testa todas as telas no PC, com hardware falso, e salva as imagens na pasta.

Menu principal (`nyx/nyx_gui/frontend/gui_rhboot.c`): NAND original, emuNAND (Criar/Entrar), "Usar padrão", "Avançado" e,
por último, "Desligar" (D2-3: `power_set_state(POWER_OFF_RESET)`, o mesmo do "Power Off" do Nyx, sem abrir o Nyx e sem
gravar nada). Os casos `desligar` e `desligar_botoes` do `testes/simulador.c` testam o Desligar; o `power_set_state` do
simulador é falso (só anota o pedido).

Criar emuNAND (Correção emuNAND, `rhpack/docs/decisoes-v0.3.md`, CE-1 a CE-7): a pasta prevista é a mesma conta do Nyx
(`f_mkdir("emuMMC")` antes; `FR_NO_FILE` e `FR_NO_PATH` são "não existe"), e o resultado vale pela pasta do
`emummc.ini` depois das conferências do CE-2. Com uma emuNAND completa e o `emummc.ini` faltando ou desligado, a janela
oferece "Usar a emuNAND que já está no microSD"; pastas sem `file_based` aparecem em "Apagar cópias incompletas".
Log de cada operação em `sdmc:/rhpack/logs/rhboot-emunand.txt` (o anterior em `rhboot-emunand-anterior.txt`): uma linha
por etapa, com o tempo, aberto e fechado a cada linha; sem o número de série (vira `<sn>`). As partes do Nyx (00, 01…)
são lidas pelo desenho da barra de progresso, sem mudar o `fe_emummc_tools.c`.

No `menu-pc.sh` a cópia é a do Nyx de verdade (`dump_emummc_file()`), numa eMMC falsa de zeros (BOOT0/BOOT1 de 4 MiB,
GPP de 4160 MiB: partes 00 e 01, esparsas) e com os erros do FatFs (`FR_NO_PATH`/`FR_NO_FILE`). Casos da emuNAND:
`criar`, `sem_espaco`, `cancelar`, `sd_novo` (sd-overlay inteiro, sem `emuMMC`), `sd01`, `usar`, `antiga_ligada`,
`apagar`, `falha_escrita` e `falha_leitura`; o script confere os arquivos e as linhas do log. Para olhar os microSD e os
logs de cada caso: `RHBOOT_TESTE_PASTA=/tmp/x testes/menu-pc.sh`. Com `RHBOOT_RES=<res.pak do hekate oficial>` as
imagens saem com as letras.
