#!/bin/bash
cd ~
T=sgo-toolchain-gcc9
echo "== toolchain =="; ls $T; $T/bin/aarch64-buildroot-linux-gnu-gcc --version | head -1
SR=$($T/bin/aarch64-buildroot-linux-gnu-gcc -print-sysroot); echo "sysroot=$SR"
ls $SR/usr/lib/libc.a $SR/usr/lib/libc.so $SR/usr/include/stdio.h $SR/usr/include/linux/fb.h $SR/usr/include/linux/input.h 2>&1
printf '#include <stdio.h>\nint main(){puts("ok");return 0;}\n' > /tmp/t.c
$T/bin/aarch64-buildroot-linux-gnu-gcc -static -O2 /tmp/t.c -o /tmp/t.elf && file /tmp/t.elf && ls -l /tmp/t.elf
echo "== qemu-user =="; command -v qemu-aarch64 qemu-aarch64-static; ls /proc/sys/fs/binfmt_misc 2>/dev/null
echo "== sudo sem senha? =="; sudo -n true 2>&1 && echo SIM || echo NAO
echo "== sgo-vm =="; find sgo-vm -maxdepth 3 -printf '%s %p\n' | head -30
echo "== host tools json =="; cat sgo-ubuntu24-host-tools.json; echo; ls sgo-build-tools sgo-target-sources
echo "== bash_history (qemu) =="; grep -n "qemu" .bash_history | tail -8
echo "== kernel: tegra fb/rotacao/touch/joycon =="
grep -E "^CONFIG_(FRAMEBUFFER_CONSOLE_ROTATION|TOUCHSCREEN_[A-Z0-9_]+|JOYSTICK_[A-Z0-9_]+|NINTENDO_FF|HID_GENERIC|USB_HID|UHID|BT|BT_HIDP|RFKILL|CFG80211|SND|SND_SOC|SND_HDA_TEGRA|TEGRA_NVMAP|GK20A|CHARGER_BQ2419X|BATTERY_MAX17042|EXFAT_FS|FAT_FS|NLS_UTF8|NLS_CODEPAGE_437|NLS_ISO8859_1|RTC_DRV_MAX77686|RTC_CLASS|THERMAL|PWM_FAN|CPU_FREQ|ARM_TEGRA_CPUFREQ|TEGRA_CPUFREQ|SWAP|ZSMALLOC|CRYPTO_LZ4|ZRAM_LZ4_COMPRESS|BINFMT_SCRIPT|BINFMT_MISC|SECCOMP|USER_NS|PID_NS|NET_NS|TUN|WIRELESS|WLAN|PSTORE|PSTORE_RAM|PSTORE_CONSOLE|MAGIC_SYSRQ|PRINTK_TIME|EARLY_PRINTK|SERIAL_TEGRA|FB_TEGRA_NVDISP|TEGRA_DC_FAKE_PANEL)=" sgo-kernel-build-01/build/.config
