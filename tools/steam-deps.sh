#!/bin/sh
# Dentro da imagem (aarch64): lista as bibliotecas que os binários ARM64 do cliente Steam pedem e que o
# sistema não tem. Uso no PC (o cliente extraído em <Steam>):
#   podman run --rm -v <Steam>:/steam:ro --entrypoint /bin/sh localhost/rhos:b /caminho/steam-deps.sh
# Mesma ordem de bibliotecas do rhos-steam-abrir (steamrtarm64 primeiro).
S="${1:-/steam}"
export LD_LIBRARY_PATH="$S/steamrtarm64"
find "$S/steamrtarm64" "$S/linuxarm64" -type f \( -name '*.so*' -o -perm -u+x \) 2>/dev/null |
while IFS= read -r f; do
  head -c 20 "$f" 2>/dev/null | od -An -tx1 | tr -d ' \n' | grep -q '^7f454c46020101.*b700' || continue
  ldd "$f" 2>/dev/null | grep 'not found' | sed "s|^|$(basename "$f"): |"
done | sort | uniq
