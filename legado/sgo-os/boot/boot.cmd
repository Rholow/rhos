# SGO stage B: verified load and Linux handoff. No persistent writes, no clock or voltage raise.
# Kernel arguments follow the LineageOS NX reference script for this kernel family.
echo SGO_STAGE_A_START
if test "${sku}" != "3"; then
 echo SGO_REFUSED_NOT_OLED
 while true; do sleep 1; done
fi
if test "${t210b01}" != "1"; then
 echo SGO_REFUSED_SOC
 while true; do sleep 1; done
fi
if test "${ram_oc}" != "1600000"; then
 echo SGO_REFUSED_RAM_POLICY
 while true; do sleep 1; done
fi
# checks passed: no more bootloader text on the screen (the RhOS logo stays until the system draws its own);
# a load failure below switches the screen output back on to show it
setenv stdout serial
setenv stderr serial
setenv sgo_kernel 0x83000000
setenv sgo_fdt 0x8d000000
setenv sgo_initrd 0x92000000
if load ${devtype} ${devnum}:${distro_bootpart} ${sgo_kernel} ${prefix}Image; then
 echo SGO_KERNEL_LOADED
else
 setenv stdout vidconsole; echo SGO_KERNEL_LOAD_FAILED
 while true; do sleep 1; done
fi
if load ${devtype} ${devnum}:${distro_bootpart} ${sgo_initrd} ${prefix}initramfs; then
 setenv sgo_initrd_size ${filesize}
else
 setenv stdout vidconsole; echo SGO_INITRAMFS_LOAD_FAILED
 while true; do sleep 1; done
fi
if load ${devtype} ${devnum}:${distro_bootpart} ${sgo_fdt} ${prefix}oled.dtb; then
 echo SGO_DTB_LOADED
else
 setenv stdout vidconsole; echo SGO_DTB_LOAD_FAILED
 while true; do sleep 1; done
fi
if fdt addr ${sgo_fdt} ${filesize}; then
 fdt resize 16384
else
 echo SGO_DTB_INVALID
 while true; do sleep 1; done
fi
# Factory clock policy, enforced on every boot (approved by the user on 2026-11-17):
# CPU 1020 MHz (Nintendo standard). GPU hard cap 768 MHz = Nintendo docked limit; SGO init lowers the
# GPU cap to 460.8 MHz (Nintendo handheld limit) whenever the console is not docked. Never above Nintendo limits.
fdt set /cpufreq/cpu-scaling-data max-frequency <0xf9060>
fdt set /dvfs nvidia,gpu-max-freq-khz <0xbb800>
# USB3 stays disabled as in the reference default (Wi-Fi/BT interference).
fdt get value sgo_usb2 /xusb_padctl@7009f000/pads/usb2/lanes/usb2-0 phandle
fdt set /xusb@70090000 phys <$sgo_usb2>
fdt set /xusb@70090000 phy-names usb2-0
fdt set /xudc@700d0000 phys <$sgo_usb2>
fdt set /xudc@700d0000 phy-names usb2
fdt set /xusb_padctl@7009f000 usb3-no-mapping-war <0x1>
fdt set /xusb_padctl@7009f000/ports/usb2-0 nvidia,usb3-port-fake <0xffffffff>
fdt set /xusb_padctl@7009f000/ports/usb3-0 status disabled
if test -n ${device_serial_restricted}; then fdt set / serial-number ${device_serial_restricted}; fi
setenv bootargs "console=tty0 loglevel=3 audit=0 fbcon=map:0,rotate:3 consoleblank=0 pmc_r2p.enabled=1 pmc_r2p.action=bootloader pmc_r2p.param1=0 pmc_r2p.param2=0 latency_allowance.ptsa_rework nvdec_enabled=0 tegra_fbmem=0x800000@0xf5a00000 init=/init firmware_class.path=/vendor/firmware sgo.rotate=3 sgo.sd=/dev/mmcblk0p1"
echo SGO_STAGE_B_HANDOFF_TO_LINUX
booti ${sgo_kernel} ${sgo_initrd}:${sgo_initrd_size} ${sgo_fdt}
echo SGO_BOOTI_RETURNED_KERNEL_NOT_STARTED
echo Remain in U-Boot. No automatic reset and no persistent writes requested.
while true; do sleep 1; done
