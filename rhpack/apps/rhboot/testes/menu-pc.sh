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
	# A trava de escrita na NAND original (D3-37) é a de verdade: sdmmc.c e emmc.c do bdk. O que fala com o hardware
	# (ler a eMMC, iniciar, a GPT) é trocado pelo falso do simulador; a escrita chega ao sdmmc_execute_cmd() falso,
	# que reprova o caso se for na eMMC.
	echo "bdk/storage/sdmmc.c sdmmc -Dsdmmc_storage_read=de_verdade_5"
	echo "bdk/storage/emmc.c emmc -Demmc_initialize=de_verdade_6 -Demmc_set_partition=de_verdade_7 -Demmc_end=de_verdade_8 \
		-Demmc_gpt_parse=de_verdade_9 -Demmc_part_find=de_verdade_10 -Demmc_gpt_free=de_verdade_11 -Demmc_init_retry=de_verdade_12"
	echo "testes/pasta.c pasta"
} | xargs -P "$(nproc)" -L1 bash -c 'compilar "$@"' _
# gc-sections: o que mexe no hardware e não é usado sai antes de faltar algum símbolo.
gcc -no-pie -Wl,--gc-sections "$T"/*.o -o "$T/simulador"
# Mutante: o mesmo simulador com a trava desligada no sdmmc.c. O caso "trava" tem de falhar nele (prova que o teste pega).
mkdir -p "$T/mutante"
sed 's/if (!sdmmc_rh_trava_emmc)/if (1)/' bdk/storage/sdmmc.c > "$T/mutante/sdmmc.c"
grep -q 'if (1)' "$T/mutante/sdmmc.c"
compilar "$T/mutante/sdmmc.c" mutante/sdmmc -Dsdmmc_storage_read=de_verdade_5 -Ibdk/storage
gcc -no-pie -Wl,--gc-sections $(ls "$T"/*.o | grep -v '/sdmmc\.o$') "$T/mutante/sdmmc.o" -o "$T/simulador-sem-trava"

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
	# Pasta Nintendo/ da raiz falsa: os jogos da NAND original (só pode ser lida; o hash é conferido em todo caso).
	# A pasta a1b2c3d4.nca é um NCA grande em FAT32 (pasta com o atributo de arquivo, no simulador pelo nome).
	python3 -I - "$1/Nintendo" <<-'PY'
		import os, random, sys
		r = random.Random(7)
		for nome, tam in {"Contents/registered/000000/a1b2c3d4.nca/00": (4 << 20) + 100,
		                  "Contents/registered/000000/a1b2c3d4.nca/01": 1 << 20, "Contents/registered/000001/b2c3.nca": 300 << 10,
		                  "Contents/private": 16, "save/8000000000000001": 64 << 10, "Album/2026/01/01/foto.jpg": 10 << 10}.items():
		    c = os.path.join(sys.argv[1], nome)
		    os.makedirs(os.path.dirname(c), exist_ok=True)
		    open(c, "wb").write(r.randbytes(tam))
		os.makedirs(os.path.join(sys.argv[1], "Contents/placehld"), exist_ok=True)
	PY
	[ "$2" = 1 ] || return 0
	mkdir -p "$1/emuMMC/SD00/eMMC"
	touch "$1/emuMMC/SD00/eMMC/00" "$1/switch/rh-launcher/sysnand_fw.txt"
	printf '[emummc]\nenabled=1\nsector=0x0\npath=emuMMC/SD00\nid=0x0000\nnintendo_path=emuMMC/SD00/Nintendo\n' > "$1/emuMMC/emummc.ini"
}
padrao() { sed -i "s/^autoboot=.*/autoboot=2/" "$1/bootloader/hekate_ipl.ini"; }
falhas=0
exigir() { if ! eval "$2"; then echo "FALHA $1: $2"; falhas=$((falhas + 1)); fi; }
# Hash da pasta Nintendo/ da raiz (nomes, tamanhos, datas e conteúdo): igual antes e depois de cada caso.
hash_nintendo() { if [ -d "$1/Nintendo" ]; then tar -C "$1" --sort=name -cf - Nintendo | sha256sum | cut -d' ' -f1; else echo sem; fi; }
rodar() {  # caso, microSD (as conferências usam as variáveis locais: o eval do exigir as vê)
	local sd="$2" antes; antes="$(hash_nintendo "$2")"
	"$T/simulador" "$1" "$2" ${IMG:+"$IMG"} || falhas=$((falhas + 1))
	exigir "$1" '[ "$(hash_nintendo "$sd")" = "$antes" ] && [ "$antes" != sem ]'
	# O emummc.ini, se tem path, sempre com nintendo_path=<path>/Nintendo (D3-38).
	local ini="$sd/emuMMC/emummc.ini" p
	if [ -f "$ini" ] && p="$(sed -n 's/^path=//p' "$ini")" && [ -n "$p" ]; then
		exigir "$1" 'grep -qx "nintendo_path=$p/Nintendo" "$ini"'
	fi
	exigir "$1" '[ -z "$(find "$sd" -name "*.rhcopia")" ]'
}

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

# Escolha direta (D3-60) e a proteção dos boots (D3-61): duas falhas desfazem; o sinal do sysmodule confirma.
novo_sd "$T/d" 1; padrao "$T/d"
rodar uv_direto "$T/d"
exigir uv_direto 'grep -qx novo=3 "$T/d/rhpack/undervolt.ini" && grep -qx tentativas=1 "$T/d/rhpack/undervolt.ini" && grep -qx autoboot=0 "$T/d/bootloader/hekate_ipl.ini" && grep -qx mariko_cpu_uv_low=3 "$T/d/config/horizon-oc/config.ini"'
cp -r "$T/d" "$T/d2"; cp -r "$T/d" "$T/d3"
rodar uv_falha1 "$T/d"
exigir uv_falha1 'grep -qx tentativas=2 "$T/d/rhpack/undervolt.ini" && grep -qx autoboot=0 "$T/d/bootloader/hekate_ipl.ini" && grep -qx autoboot_on=1 "$T/d/rhpack/undervolt.ini"'
rodar uv_desfeito "$T/d"
exigir uv_desfeito 'cmp -s "$T/kip" "$T/d/atmosphere/kips/hoc.kip" && grep -qx novo=0 "$T/d/rhpack/undervolt.ini" && grep -qx travou=3 "$T/d/rhpack/undervolt.ini" && grep -qx autoboot=2 "$T/d/bootloader/hekate_ipl.ini"'
echo ok > "$T/d2/rhpack/uv-ok.txt"
rodar uv_sinal "$T/d2"
exigir uv_sinal 'grep -qx novo=0 "$T/d2/rhpack/undervolt.ini" && grep -qx tentativas=0 "$T/d2/rhpack/undervolt.ini" && [ ! -e "$T/d2/rhpack/uv-ok.txt" ] && grep -qx autoboot=2 "$T/d2/bootloader/hekate_ipl.ini"'
rodar uv_padrao_y "$T/d2"
cp "$T/kip" "$T/d3/atmosphere/kips/hoc.kip"; rodar uv_trocado "$T/d3"
exigir uv_trocado 'grep -qx novo=0 "$T/d3/rhpack/undervolt.ini" && cmp -s "$T/kip" "$T/d3/atmosphere/kips/hoc.kip"'
exigir uv_padrao_y 'cmp -s "$T/kip" "$T/d2/atmosphere/kips/hoc.kip" && ! grep -q mariko_cpu_uv "$T/d2/config/horizon-oc/config.ini"'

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
exigir sd_novo '[ "$(du -sk "$T/sd_novo/emuMMC/SD00/eMMC" | cut -f1)" -lt 1024 ]'   # esparsa: 4 GiB que não ocupam disco
for t in "RH Boot (RH Pack v0.3" "Bateria: 80% (carregador: não)" "livres (65536 MiB), cluster de 32 KiB, exFAT" \
	"NAND: BOOT0 4 MiB, BOOT1 4 MiB, GPP 4160 MiB" "Backup de BOOT0, BOOT1 e PRODINFO: marcado" \
	"Backup de BOOT0: copiado e conferido (backup/<sn>/BOOT0" "Backup de PRODINFO: copiado e conferido (backup/<sn>/partitions/PRODINFO" \
	"Pastas emuMMC/SDxx antes da cópia: nenhuma" "Pasta prevista: emuMMC/SD00" "Parte eMMC/BOOT0 copiada" "Parte eMMC/BOOT1 copiada" \
	"Parte eMMC/00 copiada" "Parte eMMC/01 copiada" "Cópia da GPP: 50%" "Nyx: 02: GPP... Done!" "Finished!" \
	"emummc.ini: enabled=1, sector=0x0, path=emuMMC/SD00" "Conferência: marcador file_based: passou" \
	"Conferência: partes 00, 01... do tamanho da NAND: passou" "Na tela: emuNAND criada"; do log_tem sd_novo "$t"; done
exigir sd_novo '! grep -q FALHOU "$T/sd_novo/$LOG" && [ "$(grep -c "Conferência: .*: passou" "$T/sd_novo/$LOG")" = 13 ]'
log_tem sd_novo "Conferência: nintendo_path é emuMMC/SD00/Nintendo: passou"
log_tem sd_novo "Copiar também os jogos instalados no microSD: marcado (6 arquivos"
log_tem sd_novo "Cópia dos jogos: copiados 6 arquivos"
exigir sd_novo 'diff -r "$T/sd_novo/Nintendo" "$T/sd_novo/emuMMC/SD00/Nintendo" && [ ! -e "$OVERLAY/Nintendo" ]'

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

# Correção sysNAND (D3-36 a D3-40).
exigir criar 'diff -r "$T/criar/Nintendo" "$T/criar/emuMMC/SD00/Nintendo"'
novo_sd "$T/trava" 1; rodar trava "$T/trava"
novo_sd "$T/trava_mut" 1
if "$T/simulador-sem-trava" trava "$T/trava_mut" > "$T/trava_mut.txt" 2>&1; then
	echo "FALHA trava: com a trava desligada o caso trava passou (o teste não pega a escrita na NAND original)"; falhas=$((falhas + 1))
else
	exigir trava 'grep -q "escrita chegou à eMMC falsa" "$T/trava_mut.txt"'
	echo "ok    trava (sem a trava, o caso falha como devia)"
fi

for c in nand_original_alterada nand_original_sem_gravar; do
	novo_sd "$T/$c" 1
	sed -i '/^\[NAND original\]/,/^\[/ s|^stock=1$|kip1=atmosphere/kips/hoc.kip|' "$T/$c/bootloader/hekate_ipl.ini"
	exigir $c 'grep -qx kip1=atmosphere/kips/hoc.kip "$T/'$c'/bootloader/hekate_ipl.ini"'
	cp "$T/$c/bootloader/hekate_ipl.ini" "$T/$c.ini"
	rodar $c "$T/$c"
done
nand() { sed -n '/^\[NAND original\]/,/^\[/p' "$1" | grep -v '^\[emuNAND' | grep -v '^$'; }
exigir nand_original_alterada 'cmp -s "$T/nand_original_alterada.ini" "$T/nand_original_alterada/bootloader/hekate_ipl-anterior.ini"'
exigir nand_original_alterada 'diff <(nand "$OVERLAY/bootloader/hekate_ipl.ini") <(nand "$T/nand_original_alterada/bootloader/hekate_ipl.ini")'
exigir nand_original_alterada 'diff <(sed "/^\[NAND original\]/,/^\[/d" "$T/nand_original_alterada.ini") <(sed "/^\[NAND original\]/,/^\[/d" "$T/nand_original_alterada/bootloader/hekate_ipl.ini")'
exigir nand_original_sem_gravar 'cmp -s "$T/nand_original_sem_gravar.ini" "$T/nand_original_sem_gravar/bootloader/hekate_ipl.ini"'

novo_sd "$T/ini_sem_nintendo_path" 1; sed -i 's|^nintendo_path=.*|nintendo_path=Nintendo|' "$T/ini_sem_nintendo_path/emuMMC/emummc.ini"
rodar ini_sem_nintendo_path "$T/ini_sem_nintendo_path"
exigir ini_sem_nintendo_path 'grep -qx nintendo_path=Nintendo "$T/ini_sem_nintendo_path/emuMMC/emummc-anterior.ini"'
novo_sd "$T/ini_sem_path" 1; sed -i '/^path=/d' "$T/ini_sem_path/emuMMC/emummc.ini"; cp "$T/ini_sem_path/emuMMC/emummc.ini" "$T/ini_sem_path.ini"
rodar ini_sem_path "$T/ini_sem_path"
exigir ini_sem_path 'cmp -s "$T/ini_sem_path.ini" "$T/ini_sem_path/emuMMC/emummc.ini"'
novo_sd "$T/pasta_nintendo" 0; rodar pasta_nintendo "$T/pasta_nintendo"

novo_sd "$T/copiar_jogos" 1
mkdir -p "$T/copiar_jogos/emuMMC/SD00/Nintendo/Contents"; cp "$T/copiar_jogos/Nintendo/Contents/private" "$T/copiar_jogos/emuMMC/SD00/Nintendo/Contents/"
rodar copiar_jogos "$T/copiar_jogos"
exigir copiar_jogos 'diff -r "$T/copiar_jogos/Nintendo" "$T/copiar_jogos/emuMMC/SD00/Nintendo"'
novo_sd "$T/copiar_sem_espaco" 0; rodar copiar_sem_espaco "$T/copiar_sem_espaco"
novo_sd "$T/copiar_cancelar" 1; rodar copiar_cancelar "$T/copiar_cancelar"
# O que ficou no destino é igual à origem (nada pela metade com o nome certo).
exigir copiar_cancelar '(cd "$T/copiar_cancelar/emuMMC/SD00/Nintendo" && find . -type f | while read -r f; do cmp -s "$f" "../../../Nintendo/$f" || exit 1; done)'

echo "$falhas falha(s)"
[ "$falhas" = 0 ]
