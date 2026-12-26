#!/bin/sh
# RH-Emu — monta a OpenBIOS (a BIOS livre do PS1) desta pasta. Uso: montar.sh <saída.bin>
# É o openbios/Makefile da origem com BOOT=rom, BOARD=psx e FASTBOOT=1 (vai direto ao disco, sem a tela de abertura, que
# precisaria de um compilador C++ e de mais bibliotecas). Precisa do gcc-mipsel-linux-gnu (ou mipsel-none-elf no MIPS=).
set -e
aqui=$(cd "$(dirname "$0")" && pwd)
saida=$1
P=${MIPS:-mipsel-linux-gnu}
F=elf32-littlemips
# Só os cabeçalhos do próprio compilador: os da biblioteca C do alvo não vêm com ele em toda máquina, e a BIOS não os usa.
I="-nostdinc -isystem $($P-gcc -print-file-name=include) -D_LIBC_LIMITS_H_"
[ "$P" = mipsel-linux-gnu ] && F=elf32-tradlittlemips
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
A="-march=mips1 -mabi=32 -EL -fno-pic -mno-shared -mno-abicalls -mfp32 -mno-llsc -fno-stack-protector -nostdlib -ffreestanding"
C="$A $I -Os -ffunction-sections -fdata-sections -mno-gpopt -fomit-frame-pointer -fno-builtin -fno-strict-aliasing -Wno-attributes
   -DNUGGET_BIOS_LONG_CALLS -DXPRINTFNOALLOC -DOPENBIOS_BOOT_MODE_NO_SHELL -I$aqui"
cd "$aqui/openbios"
k=0 objs=
for f in ../common/psxlibc/fastmemset.s boot/psx.s card/*.c cdrom/*.c charset/sjis.c fileio/*.c fileio/printf.s gpu/gpu.c \
         handlers/*.c kernel/*.c kernel/*.s main/main.c main/splash.c pio/pio.c shell/shell.c sio0/*.s sio0/*.c tty/tty.c patches/*.c; do
    k=$((k + 1)) o="$t/$k.o"
    # -ffile-prefix-map: o mesmo binário em qualquer pasta.
    case $f in *.s) $P-gcc $A -Wa,--no-warn -I"$aqui" -c -o "$o" "$f" ;; *) $P-gcc $C -ffile-prefix-map="$aqui=." -c -o "$o" "$f" ;; esac
    objs="$objs $o"
done
for n in 1 2; do
    $P-objcopy -I binary --set-section-alignment .data=4 --rename-section .data=.font$n,alloc,load,readonly,data,contents \
        -O $F -B mips charset/font$n.raw "$t/font$n.o"
done
$P-gcc $A -Os -Wl,--build-id=none -T../nooverlay.ld -Tpsx-bios.ld -static -Wl,--gc-sections -Wl,--oformat=$F \
    -Wl,--defsym=__openbios_reserve_code_cave=1 -o "$t/openbios.elf" $objs "$t/font1.o" "$t/font2.o"
$P-objcopy -O binary "$t/openbios.elf" "$t/openbios.bin"
cp "$t/openbios.bin" "$saida"
