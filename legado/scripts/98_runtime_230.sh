#!/bin/bash
# (root) RhOS 2.3.0 runtime: back to the 2.1.0 rootfs (L4T 32.3.1 = the userspace that pairs with the switchroot/
# LineageOS nvgpu; Steam worked there) and fix what kept Xorg from ever loading the NVIDIA driver:
# the dynamic loader did not know the L4T library directory (nvidia_drv.so -> libnvidia-rmapi-tegra.so "not found").
set -eu
H=/home/usuario/sgo-rootfs; R=$H/noble; A=$H/noble-2.1.0-backup
if [ ! -e $H/.rt230-restored ]; then
  for m in proc dev sys; do mountpoint -q $R/$m && umount -l $R/$m || true; done
  [ -d $H/noble-2.2.0 ] || mv $R $H/noble-2.2.0
  rm -rf $R; cp -a $A $R
  touch $H/.rt230-restored
  echo "rootfs 2.1.0 restaurado em $R (2.2.0 guardado em $H/noble-2.2.0)"
fi
echo "-- conf antes:"; grep -v '^#' $R/etc/ld.so.conf.d/nvidia-tegra.conf || true
ls -ld $R/usr/lib/tegra 2>&1 || echo "(/usr/lib/tegra não existe: o carregador nunca achou as bibliotecas L4T)"
cat > $R/etc/ld.so.conf.d/nvidia-tegra.conf <<'EOF'
# RhOS: NVIDIA L4T userspace (Xorg nvidia_drv, GLX, EGL, Vulkan ICD)
/usr/lib/aarch64-linux-gnu/tegra
/usr/lib/aarch64-linux-gnu/tegra-egl
EOF
chroot $R ldconfig
echo "-- cache:"; chroot $R ldconfig -p | grep -E 'rmapi|libGLX_nvidia|libEGL_nvidia|libnvidia-glcore|libnvrm\.so' | head
echo "-- ldd nvidia_drv / glxserver / GLX / vulkan ICD:"
for l in /usr/lib/xorg/modules/drivers/nvidia_drv.so /usr/lib/xorg/modules/extensions/libglxserver_nvidia.so \
         /usr/lib/aarch64-linux-gnu/tegra/libGLX_nvidia.so.0; do
  n=$(chroot $R ldd $l 2>&1 | grep -c 'not found' || true); echo "$l: $n ausentes"
done
cat $R/usr/share/vulkan/icd.d/*.json 2>/dev/null | head -20
ls $R/usr/share/glvnd/egl_vendor.d/ 2>/dev/null
echo RT230_OK
