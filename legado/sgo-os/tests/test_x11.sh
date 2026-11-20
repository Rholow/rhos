#!/bin/bash
# (root) Video of Linux apps (RhOS 2.3.0). Uses the runtime rootfs (aarch64, emulated) and checks:
#  1) the loader finds the NVIDIA L4T libraries (RhOS <= 2.2.0: nvidia_drv.so -> "libnvidia-rmapi-tegra.so: cannot
#     open shared object file", so Xorg said "no screens found" on the console) and the Xorg NVIDIA module loads;
#  2) x11-app on a machine where no driver can open a screen: tries NVIDIA, then fbdev, writes the Xorg errors to its
#     output (=> rhos/logs/linux-session.log), returns 70 in bounded time and leaves no Xorg running;
#  3) the software fallback really renders: glxgears (OpenGL, llvmpipe) and vkcube (Vulkan, lavapipe) run on a
#     virtual X screen with the exact environment x11-app sets for fbdev mode.
set -u
R=${R:-/home/usuario/sgo-rootfs/noble}; S=$(cd "$(dirname "$0")/.." && pwd); B=/home/usuario/sgo-os-build
pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
# 1)
n=$(chroot $R ldd /usr/lib/xorg/modules/drivers/nvidia_drv.so 2>&1 | grep -c 'not found')
[ "$n" = 0 ] && ok "nvidia_drv.so: todas as bibliotecas encontradas" || no "nvidia_drv.so: $n bibliotecas ausentes"
n=$(chroot $R ldd /usr/lib/aarch64-linux-gnu/tegra/libGLX_nvidia.so.0 2>&1 | grep -c 'not found')
[ "$n" = 0 ] && ok "libGLX_nvidia: bibliotecas encontradas" || no "libGLX_nvidia: $n ausentes"
chroot $R ldconfig -p | grep -q 'libnvidia-rmapi-tegra' && ok "ld.so.cache conhece as bibliotecas L4T" || no "ld.so.cache sem L4T"
[ -f $R/usr/lib/xorg/modules/drivers/fbdev_drv.so ] && [ -f $R/usr/share/vulkan/icd.d/lvp_icd.json ] && ok "reserva fbdev + lavapipe instalada" || no "reserva fbdev/lavapipe ausente"
# 2) x11-app with no usable GPU/fb (PC): bounded, logs the reason, cleans up
cp $S/runtime/linux/usr/lib/sgo/x11-app $R/tmp/x11-app-test; cp $B/bin/vtshim.so $R/tmp/vtshim.so 2>/dev/null
out=$(unshare -m -p -f bash -c "mount --make-rprivate /; mount -t proc proc $R/proc
  mount -t tmpfs tmpfs $R/dev; mknod -m 666 $R/dev/null c 1 3; mknod -m 666 $R/dev/zero c 1 5; mknod -m 666 $R/dev/ptmx c 5 2
  mkdir -p $R/dev/pts; mount -t devpts -o newinstance,ptmxmode=0666 devpts $R/dev/pts; mkdir -p $R/run/user $R/tmp/.X11-unix
  sed -i 's#/usr/lib/sgo/vtshim.so#/tmp/vtshim.so#g' $R/tmp/x11-app-test
  t0=\$(date +%s); chroot $R /usr/bin/env SGO_ROTATE=3 HOME=/root /bin/sh /tmp/x11-app-test /bin/true; rc=\$?
  echo \"RC=\$rc T=\$(( \$(date +%s) - t0 ))\"; sleep 1; echo \"XORG=\$(pgrep -c -x Xorg || true)\"" 2>&1)
rm -f $R/tmp/x11-app-test
echo "$out" | sed 's/^/    /' | head -30
rc=$(echo "$out" | sed -n 's/^RC=\([0-9]*\).*/\1/p'); t=$(echo "$out" | sed -n 's/.*T=\([0-9]*\).*/\1/p'); xo=$(echo "$out" | sed -n 's/^XORG=//p')
[ "$rc" = 70 ] && ok "x11-app sem tela devolve 70" || no "x11-app rc=$rc"
[ -n "$t" ] && [ "$t" -le 60 ] && ok "x11-app desiste em ${t}s (sem travar)" || no "x11-app demorou ${t}s"
[ "$xo" = 0 ] && ok "nenhum Xorg sobra" || no "Xorg ficou rodando ($xo)"
echo "$out" | grep -q 'Xorg (nvidia) não iniciou' && echo "$out" | grep -q 'Xorg (fbdev) não iniciou' && ok "tenta NVIDIA e depois fbdev" || no "cadeia NVIDIA -> fbdev"
echo "$out" | grep -q '(EE)' && ok "erros do Xorg vão para o log da sessão" || no "erros do Xorg não aparecem"
# 3) software rendering for real on a virtual screen (host Xvfb, socket shared with the chroot)
FB=$(grep -o '__GLX_VENDOR_LIBRARY_NAME=[^ ]* VK_ICD_FILENAMES=[^ ]* LIBGL_ALWAYS_SOFTWARE=[^ ]*' $S/runtime/linux/usr/lib/sgo/x11-app)
[ -n "$FB" ] || no "x11-app sem ambiente do modo fbdev"
grep -q 'LD_PRELOAD=/usr/lib/sgo/xthreads.so' $S/runtime/linux/usr/lib/sgo/x11-app || no "x11-app não usa xthreads.so no modo fbdev"
mkdir -p $R/usr/lib/sgo; cp $B/bin/xthreads.so $R/usr/lib/sgo/xthreads.so; FB="$FB LD_PRELOAD=/usr/lib/sgo/xthreads.so"
out=$(unshare -m bash -c "mount --make-rprivate /; mount -t proc proc $R/proc; mount --rbind /dev $R/dev
  mount -t tmpfs tmpfs $R/tmp; mkdir -p $R/tmp/.X11-unix
  Xvfb :42 -screen 0 1280x720x24 -nolisten tcp > /dev/null 2>&1 & XV=\$!; sleep 2
  mount --bind /tmp/.X11-unix $R/tmp/.X11-unix
  chroot $R /usr/bin/env DISPLAY=:42 HOME=/root $FB timeout 40 glxgears -info > /tmp/gl.txt 2>&1
  grep -E 'GL_RENDERER|FPS|frames' /tmp/gl.txt | head -3
  chroot $R /usr/bin/env DISPLAY=:42 HOME=/root $FB timeout 90 vkcube --c 30 > /tmp/vk.txt 2>&1; echo VKRC=\$?
  grep -iE 'Selected|GPU|error' /tmp/vk.txt | head -3
  chroot $R /usr/bin/env HOME=/root $FB vulkaninfo --summary 2>/dev/null | grep -E 'deviceName|apiVersion' | head -2
  kill \$XV" 2>&1)
echo "$out" | sed 's/^/    /'
echo "$out" | grep -q 'GL_RENDERER.*llvmpipe' && ok "OpenGL por software (glxgears em llvmpipe)" || no "glxgears não renderizou"
echo "$out" | grep -qE 'frames in' && ok "glxgears desenhou quadros" || no "glxgears sem quadros"
echo "$out" | grep -q 'VKRC=0' && ok "Vulkan por software (vkcube 30 quadros, lavapipe)" || no "vkcube falhou"
echo "test_x11: $pass ok, $fail falhas"; [ $fail -eq 0 ]
