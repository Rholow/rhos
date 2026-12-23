#!/usr/bin/env bash
# Testa o menu do RH Boot no PC (Linux), sem o console: compila o código de verdade do menu com o LVGL do hekate e um
# hardware falso (simulador.c) e roda cada situação num microSD novo, feito com o rhpack/sd-overlay.
# Precisa: gcc e python3. Uso: testes/menu-pc.sh [pasta-das-imagens .bmp]
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
OVERLAY="$(cd "$APP/../../sd-overlay" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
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
	# As cópias da NAND e do firmware destes dois são trocadas pelas falsas; o resto deles é o de verdade.
	echo "$FE/fe_emummc_tools.c emummc -Ddump_emummc_file=de_verdade_1"
	echo "$FE/rhboot_fw.c fw -Drh_fw_copiar=de_verdade_2 -Drh_fw_ler_nand=de_verdade_3"
} | xargs -P "$(nproc)" -L1 bash -c 'compilar "$@"' _
# gc-sections: o que mexe no hardware e não é usado sai antes de faltar algum símbolo.
gcc -no-pie -Wl,--gc-sections "$T"/*.o -o "$T/simulador"

novo_sd() {  # pasta, com-emunand 0/1
	mkdir -p "$1/bootloader" "$1/rhpack" "$1/atmosphere/kips" "$1/config/horizon-oc" "$1/switch/rh-launcher"
	cp "$OVERLAY/bootloader/hekate_ipl.ini" "$1/bootloader/"
	cp "$OVERLAY/config/horizon-oc/config.ini" "$1/config/horizon-oc/"
	echo '{ "versao": "0.2" }' > "$1/rhpack/version.json"
	# hoc.kip de mentira: só a tabela CUST, com os valores que o rhboot_uv.c confere.
	python3 -I - "$1/atmosphere/kips/hoc.kip" <<-'PY'
		import struct, sys
		b = bytearray(1024)
		b[64:68] = b"CUST"
		for o, v in {4: 7, 8: 262, 16: 1175000, 20: 1600000, 148: 825, 152: 1200, 188: 1785000, 200: 810, 204: 2, 208: 610}.items():
		    struct.pack_into("<I", b, 64 + o, v)
		open(sys.argv[1], "wb").write(b)
	PY
	[ "$2" = 0 ] && return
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

echo "$falhas falha(s)"
[ "$falhas" = 0 ]
