#!/bin/bash
V=/home/usuario/sgo-lineage/img-gapps/vendor.img
ls -la $V
/sbin/debugfs -R 'ls -l /firmware' $V 2>&1 | grep -i -E 'xusb|error' | head
for f in tegra210b01_xusb_firmware tegra21x_xusb_firmware; do /sbin/debugfs -R "stat /firmware/$f" $V 2>&1 | head -4; done
