#!/usr/bin/env bash
# Instala o devkitPro (switch-dev + gba-dev) no container da nuvem.
# 1º tenta o jeito oficial (devkitpro.org/wiki/devkitPro_pacman).
# O Cloudflare do devkitPro costuma recusar (403) IPs de nuvem; aí usa as
# imagens Docker oficiais devkitpro/devkita64 (switch-dev) e devkitpro/devkitarm (gba-dev).
set -euo pipefail
"$(dirname "$0")/preparar-testes.sh" || echo "aviso: não instalei o que os testes no PC usam (tools/preparar-testes.sh)"
if [ -x /opt/devkitpro/devkitA64/bin/aarch64-none-elf-gcc ] && [ -d /opt/devkitpro/libgba ]; then
  echo "devkitPro já instalado."; exit 0
fi
if curl -fsSL https://apt.devkitpro.org/install-devkitpro-pacman -o /tmp/install-devkitpro-pacman; then
  chmod +x /tmp/install-devkitpro-pacman && yes | /tmp/install-devkitpro-pacman
  dkp-pacman -S --noconfirm --needed switch-dev gba-dev
else
  echo "devkitpro.org recusou; usando imagens Docker oficiais."
  docker info >/dev/null 2>&1 || { (dockerd >/tmp/dockerd.log 2>&1 &); sleep 5; }
  for img in devkita64 devkitarm; do
    # A mesma imagem dos workflows, pelo digest do rhpack/terceiros.lock.
    fixa="$(python3 -I -c 'import json,sys; print(next(i["nome"]+"@"+i["digest"] for i in json.load(open(sys.argv[1]))["imagens"] if i["nome"]==sys.argv[2]))' \
      "$(dirname "$0")/../rhpack/terceiros.lock" "devkitpro/$img")"
    docker pull -q "$fixa"
    c=$(docker create "$fixa")
    docker cp "$c":/opt/devkitpro - | tar -x -C /opt --skip-old-files
    docker rm "$c" >/dev/null
  done
fi
cat > /etc/profile.d/devkit-env.sh <<'ENV'
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM DEVKITPPC=/opt/devkitpro/devkitPPC
export PATH=/opt/devkitpro/tools/bin:$PATH
ENV
/opt/devkitpro/devkitA64/bin/aarch64-none-elf-gcc --version | head -1
/opt/devkitpro/devkitARM/bin/arm-none-eabi-gcc --version | head -1
