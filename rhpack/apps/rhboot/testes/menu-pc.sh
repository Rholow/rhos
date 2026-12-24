#!/usr/bin/env bash
# Testa o menu do RH Boot no PC (Linux), sem o console: compila o código de verdade do menu com o LVGL do hekate e um
# hardware falso (simulador.c) e roda cada situação num microSD novo, feito com o rhpack/sd-overlay.
# Precisa: gcc e python3. Uso: testes/menu-pc.sh [pasta-das-imagens .bmp]
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
OVERLAY="$(cd "$APP/../../sd-overlay" && pwd)"
# RHBOOT_TESTE_PASTA=<pasta>: usa essa pasta (vazia) e não apaga no fim, para olhar os microSD e os logs de cada caso.
if [ -n "${RHBOOT_TESTE_PASTA:-}" ]; then
	rm -rf "$RHBOOT_TESTE_PASTA"; mkdir -p "$RHBOOT_TESTE_PASTA"; T="$(cd "$RHBOOT_TESTE_PASTA" && pwd)"
else
	T="$(mktemp -d)"
	trap 'rm -rf "$T"' EXIT
fi
IMG="${1:-}"
[ -z "$IMG" ] || { mkdir -p "$IMG"; IMG="$(cd "$IMG" && pwd)"; }
# As letras do hekate ficam no res.pak do zip oficial dele: usa o do pack montado, se houver (só para as imagens).
export RHBOOT_RES="${RHBOOT_RES:-$APP/../../build/pack/bootloader/sys/res.pak}"
cd "$APP"
FE=nyx/nyx_gui/frontend

compilar() {  # arquivo, saída, opções a mais
	local arq="$1" sai="$2"; shift 2
	gcc -std=gnu11 -w -fno-builtin -fno-strict-aliasing -ffunction-sections -fdata-sections -U_FORTIFY_SOURCE -O1 -g -fno-pie \
		-include testes/antes.h -DNYX_LOAD_ADDR=0x81000000 -DNYX_MAGIC=0 -DNYX_VER_MJ=1 -DNYX_VER_MN=0 -DNYX_VER_HF=0 -DNYX_VER_RL=0 \
		'-DGFX_INC="../nyx/nyx_gui/gfx/gfx.h"' '-DFFCFG_INC="../nyx/nyx_gui/libs/fatfs/ffconf.h"' \
		-Ibdk "-I$FE" "$@" -c "$arq" -o "$T/$sai.o"
}
export -f compilar; export T FE
{
	echo "testes/simulador.c simulador"
	for f in $FE/rhboot_uv.c $FE/rhboot_fonte_pt.c bdk/utils/ini.c bdk/utils/sprintf.c \
		$(find bdk/libs/lvgl -name '*.c'); do echo "$f $(basename "$f" .c)"; done
	# O desligar de verdade é trocado pelo falso (só anota o pedido).
	echo "bdk/utils/util.c util -Dpower_set_state=de_verdade_4"
	echo "nyx/nyx_gui/config.c config -Dstrcmp=strcmp_nulo"
	# O fe_emummc_tools.c (cópia da NAND do Nyx) é o de verdade; a cópia do firmware do rhboot_fw.c é trocada pela falsa.
	echo "$FE/fe_emummc_tools.c emummc"
	echo "$FE/rhboot_fw.c fw -Drh_fw_copiar=de_verdade_2 -Drh_fw_ler_nand=de_verdade_3"
} | xargs -P "$(nproc)" -L1 bash -c 'compilar "$@"' _
# gc-sections: o que mexe no hardware e não é usado sai antes de faltar algum símbolo.
gcc -no-pie -Wl,--gc-sections "$T"/*.o -o "$T/simulador"

novo_sd() {  # pasta, com-emunand 0/1 (overlay: o rhpack/sd-overlay inteiro, como sai do zip, sem emuMMC)
	[ "$2" = overlay ] && { mkdir -p "$1"; cp -r "$OVERLAY/." "$1/"; }
	mkdir -p "$1/bootloader" "$1/rhpack" "$1/atmosphere/kips" "$1/config/horizon-oc" "$1/switch/rh-launcher"
	cp "$OVERLAY/bootloader/hekate_ipl.ini" "$1/bootloader/"
	cp "$OVERLAY/config/horizon-oc/config.ini" "$1/config/horizon-oc/"
	echo '{ "versao": "0.3" }' > "$1/rhpack/version.json"
	# hoc.kip de mentira: só a tabela CUST, com os valores que o rhboot_uv.c confere.
	python3 -I - "$1/atmosphere/kips/hoc.kip" <<-'PY'
		import struct, sys
		b = bytearray(1024)
		b[64:68] = b"CUST"
		for o, v in {4: 7, 8: 262, 16: 1175000, 20: 1600000, 148: 825, 152: 1200, 188: 1785000, 200: 810, 204: 2, 208: 610}.items():
		    struct.pack_into("<I", b, 64 + o, v)
		open(sys.argv[1], "wb").write(b)
	PY
	[ "$2" = 1 ] || return 0
	mkdir -p "$1/emuMMC/SD00/eMMC"
	touch "$1/emuMMC/SD00/eMMC/00" "$1/switch/rh-launcher/sysnand_fw.txt"
	printf '[emummc]\nenabled=1\nsector=0x0\npath=emuMMC/SD00\nid=0x0000\nnintendo_path=Nintendo\n' > "$1/emuMMC/emummc.ini"
}
padrao() { sed -i "s/^autoboot=.*/autoboot=2/" "$1/bootloader/hekate_ipl.ini"; }
falhas=0
rodar() { "$T/simulador" "$1" "$2" ${IMG:+"$IMG"} || falhas=$((falhas + 1)); }
exigir() { if ! eval "$2"; then echo "FALHA $1: $2"; falhas=$((falhas + 1)); fi; }

for c in primeira criar sem_espaco cancelar; do novo_sd "$T/$c" 0; rodar $c "$T/$c"; done
# Desligar: desliga e não grava nada no microSD (nem o hekate_ipl.ini).
for c in desligar desligar_botoes; do
	novo_sd "$T/$c" 1; cp -r "$T/$c" "$T/$c.antes"; rodar $c "$T/$c"
	exigir $c 'diff -r "$T/$c.antes" "$T/$c" > /dev/null'
done
exigir primeira 'cmp -s "$OVERLAY/bootloader/hekate_ipl.ini" "$T/primeira/bootloader/hekate_ipl.ini"'

novo_sd "$T/p" 1; rodar padrao "$T/p"
exigir padrao 'grep -qx autoboot=2 "$T/p/bootloader/hekate_ipl.ini" && grep -qx bootwait=3 "$T/p/bootloader/hekate_ipl.ini"'
# Gravar o padrão não pode mexer nas entradas do menu.
entradas() { sed -n '/^\[NAND original\]/,$p' "$1" | grep -v '^$'; }
exigir padrao 'diff <(entradas "$OVERLAY/bootloader/hekate_ipl.ini") <(entradas "$T/p/bootloader/hekate_ipl.ini")'
rodar padrao_volta "$T/p"
exigir padrao_volta 'grep -qx autoboot=0 "$T/p/bootloader/hekate_ipl.ini"'

novo_sd "$T/k" 1; rm "$T/k/atmosphere/kips/hoc.kip"; rodar sem_kip "$T/k"
novo_sd "$T/i" 1; rm "$T/i/bootloader/hekate_ipl.ini"; rodar sem_ini "$T/i"
for c in gravacao botoes uv_erista; do novo_sd "$T/$c" 1; rodar $c "$T/$c"; done

novo_sd "$T/u" 1; padrao "$T/u"; cp "$T/u/atmosphere/kips/hoc.kip" "$T/kip"
rodar uv_testar "$T/u"
exigir uv_testar 'grep -qx mariko_cpu_uv_low=1 "$T/u/config/horizon-oc/config.ini" && cmp -s "$T/kip" "$T/u/rhpack/undervolt/hoc.kip.bak"'
cp -r "$T/u" "$T/u2"
rodar uv_nao "$T/u"
exigir uv_nao 'cmp -s "$T/kip" "$T/u/atmosphere/kips/hoc.kip" && ! grep -q mariko_cpu_uv "$T/u/config/horizon-oc/config.ini"'
rodar uv_sim "$T/u2"
exigir uv_sim 'grep -qx estavel=1 "$T/u2/rhpack/undervolt.ini" && grep -qx autoboot=2 "$T/u2/bootloader/hekate_ipl.ini"'

for c in fw_pedido fw_recusado; do
	novo_sd "$T/$c" 1; printf '[pedido]\nacao=copiar-firmware\n' > "$T/$c/switch/rh-launcher/pedido-firmware.ini"; rodar $c "$T/$c"
done
for c in nand_lida nand_lida_vol; do novo_sd "$T/$c" 1; padrao "$T/$c"; touch "$T/$c/switch/rh-launcher/ler-sysnand.flag"; rodar $c "$T/$c"; done

# Correção emuNAND: a cópia é a do Nyx de verdade (fe_emummc_tools.c), numa eMMC falsa de zeros (arquivos esparsos).
LOG=rhpack/logs/rhboot-emunand.txt
log_tem() {  # caso, texto (grep -F) que tem de estar no log
	exigir "$1" "grep -qF -- \"$2\" \"\$T/$1/$LOG\""
}
novo_sd "$T/sd_novo" overlay; rodar sd_novo "$T/sd_novo"
exigir sd_novo '[ ! -e "$OVERLAY/emuMMC" ] && [ ! -e "$T/sd_novo/emuMMC/SD99" ] && [ -f "$T/sd_novo/emuMMC/SD00/file_based" ]'
exigir sd_novo 'grep -qx path=emuMMC/SD00 "$T/sd_novo/emuMMC/emummc.ini" && grep -qx enabled=1 "$T/sd_novo/emuMMC/emummc.ini"'
exigir sd_novo '[ "$(du -sk "$T/sd_novo/emuMMC" | cut -f1)" -lt 1024 ]'   # esparsa: 4 GiB que não ocupam disco
for t in "RH Boot (RH Pack v0.3" "Bateria: 80% (carregador: não)" "livres (65536 MiB), cluster de 32 KiB, exFAT" \
	"NAND: BOOT0 4 MiB, BOOT1 4 MiB, GPP 4160 MiB" "Backup de BOOT0, BOOT1 e PRODINFO: marcado" \
	"Backup de BOOT0: copiado e conferido (backup/<sn>/BOOT0" "Backup de PRODINFO: copiado e conferido (backup/<sn>/partitions/PRODINFO" \
	"Pastas emuMMC/SDxx antes da cópia: nenhuma" "Pasta prevista: emuMMC/SD00" "Parte eMMC/BOOT0 copiada" "Parte eMMC/BOOT1 copiada" \
	"Parte eMMC/00 copiada" "Parte eMMC/01 copiada" "Cópia da GPP: 50%" "Nyx: 02: GPP... Done!" "Finished!" \
	"emummc.ini: enabled=1, sector=0x0, path=emuMMC/SD00" "Conferência: marcador file_based: passou" \
	"Conferência: partes 00, 01... do tamanho da NAND: passou" "Na tela: emuNAND criada"; do log_tem sd_novo "$t"; done
exigir sd_novo '! grep -q FALHOU "$T/sd_novo/$LOG" && [ "$(grep -c "Conferência: .*: passou" "$T/sd_novo/$LOG")" = 10 ]'

novo_sd "$T/sd01" 0; rodar sd01 "$T/sd01"
exigir sd01 'grep -qx path=emuMMC/SD01 "$T/sd01/emuMMC/emummc.ini" && [ -f "$T/sd01/emuMMC/SD00/file_based" ]'
log_tem sd01 "Pastas emuMMC/SDxx antes da cópia: SD00 (completa, 4168 MiB)"; log_tem sd01 "Pasta prevista: emuMMC/SD01"

novo_sd "$T/usar" 0; rodar usar "$T/usar"
exigir usar 'grep -qx path=emuMMC/SD00 "$T/usar/emuMMC/emummc.ini" && [ ! -e "$T/usar/emuMMC/SD01" ]'
log_tem usar "Usar a emuNAND que já está no microSD"; log_tem usar "Na tela: emuNAND ligada"
log_tem usar "emummc.ini: enabled=1, sector=0x0, path=emuMMC/SD00"

novo_sd "$T/antiga_ligada" 0; rodar antiga_ligada "$T/antiga_ligada"

novo_sd "$T/apagar" 0; rodar apagar "$T/apagar"
log_tem apagar "Limpeza de emuMMC/SD00 (1032 MiB): apagada"
exigir apagar '[ -f "$T/apagar/emuMMC/SD01/file_based" ] && [ -f "$T/apagar/emuMMC/SD02/file_based" ]'

novo_sd "$T/falha_escrita" 0; mkdir -p "$T/falha_escrita/rhpack/logs"; echo "log antigo" > "$T/falha_escrita/$LOG"
rodar falha_escrita "$T/falha_escrita"
exigir falha_escrita 'grep -qx "log antigo" "$T/falha_escrita/rhpack/logs/rhboot-emunand-anterior.txt"'
for t in "Etapa: cópia da NAND (eMMC/01)" "Nyx: Fatal error (1) when writing to SD Card" "Limpeza de emuMMC/SD00: apagada" \
	"Na tela: Não deu certo" "Log: rhpack/logs/rhboot-emunand.txt"; do log_tem falha_escrita "$t"; done

novo_sd "$T/falha_leitura" 0; rodar falha_leitura "$T/falha_leitura"
for t in "Backup de BOOT0, BOOT1 e PRODINFO: desmarcado" "Nyx: Error reading 8192 blocks @ LBA 003E4000," "Nyx: from eMMC (try 3). Aborting..." "Na tela: Não deu certo"; do
	log_tem falha_leitura "$t"; done

# Nunca o número de série da eMMC (o falso é 0a1b2c3d) no log.
for c in criar cancelar sd_novo sd01 usar apagar falha_escrita falha_leitura; do
	exigir "$c" '[ -f "$T/'$c'/$LOG" ] && ! grep -qi 0a1b2c3d "$T/'$c'/$LOG"'
done

echo "$falhas falha(s)"
[ "$falhas" = 0 ]
