#!/usr/bin/env bash
# Instala o devkitPro (jeito oficial: devkitpro.org/wiki/devkitPro_pacman) no container Ubuntu/Debian.
set -euo pipefail
if [ -x /opt/devkitpro/pacman/bin/pacman ] || command -v dkp-pacman >/dev/null; then
  echo "devkitPro já instalado."; exit 0
fi
apt-get update && apt-get install -y wget ca-certificates
wget -O /tmp/install-devkitpro-pacman https://apt.devkitpro.org/install-devkitpro-pacman
chmod +x /tmp/install-devkitpro-pacman
yes | /tmp/install-devkitpro-pacman
dkp-pacman -S --noconfirm --needed switch-dev gba-dev
echo 'export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM DEVKITPPC=/opt/devkitpro/devkitPPC' > /etc/profile.d/devkit-env.sh
dkp-pacman -Q | grep -E 'devkitA64|devkitARM|libnx' || true
