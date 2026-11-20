"""One-off source patch for SGO 0.8.1: version bump, kernel in the card package, installer state table."""
import io
def sub(path, pairs, count=1):
    s = io.open(path, encoding="utf-8").read()
    for a, b in pairs:
        assert s.count(a) >= 1 and (count is None or s.count(a) == count), (path, a, s.count(a))
        s = s.replace(a, b)
    io.open(path, "w", encoding="utf-8", newline="\n").write(s)
R = "/mnt/c/SGO_Work/sgo-os/"
for f in ("src/init.c", "src/ui.c", "tools/mkinitramfs.py", "tests/test_boot_vm.sh", "tools/make_release.sh"):
    sub(R + f, [("0.8.0", "0.8.1")], None)
sub(R + "tools/make_release.sh", [
 ('cp $B/initramfs "$R/sd/switchroot/sgo/initramfs"',
  'cp $B/initramfs "$R/sd/switchroot/sgo/initramfs"\ncp ~/sgo-kernel-build-01/build-joycon/arch/arm64/boot/Image "$R/sd/switchroot/sgo/Image"\ncp ~/sgo-kernel-build-01/build-joycon/config.diff "$R/fontes/kernel-config.diff"'),
 ('grep -E "boot.scr|initramfs|bl33|SGO.ini"', 'grep -E "boot.scr|initramfs|bl33|SGO.ini|Image"'),
], None)
sub(R + "tools/make_release.sh", [('cat "$R/mkimage.log"; echo; cat "$R/SHA256SUMS.txt"', 'grep " ./sd/" "$R/SHA256SUMS.txt"')])
sub(R + "boot/install_sgo.ps1", [
 ("# Instalador da etapa B do Switch Gaming OS 0.8.0 no cartao de teste.", "# Instalador do Switch Gaming OS 0.8.1 no cartao de teste."),
 ("# Sem -Aplicar: somente leitura (mostra o plano). Com -Aplicar: troca 3 arquivos e adiciona 1, com backup e leitura de volta.",
  "# Sem -Aplicar: somente leitura (mostra o plano). Com -Aplicar: troca os arquivos listados no plano, com backup e leitura de volta."),
 ("    'switchroot\\sgo\\initramfs' = 'sd/switchroot/sgo/initramfs'\n", "    'switchroot\\sgo\\initramfs' = 'sd/switchroot/sgo/initramfs'\n    'switchroot\\sgo\\Image'     = 'sd/switchroot/sgo/Image'\n"),
 ("    'switchroot\\sgo\\Image'    = @('294fa7418cf75adc2f267bfc825ff360226f6b23feec2ed2323ae8646cff59e7')   # kernel candidato\n", ""),
 ("    'switchroot\\sgo\\boot.scr'  = @('812980d71114bc71091150011f36e26de6a301ce5c9acc52830a7301f397bbd6')  # etapa A",
  "    'switchroot\\sgo\\boot.scr'  = @('812980d71114bc71091150011f36e26de6a301ce5c9acc52830a7301f397bbd6', '6e1af883be5ee49d0b989f05d1daa3a17e10bf8c386161c8f2d14a8485eaac5b')  # etapa A ou SGO 0.8.0"),
 ("    'switchroot\\sgo\\initramfs' = @('e6d768569a66c7569d721e9e68de013ffdaef35f00f4a6e55831139a4e2050c8')  # initramfs de diagnostico",
  "    'switchroot\\sgo\\initramfs' = @('e6d768569a66c7569d721e9e68de013ffdaef35f00f4a6e55831139a4e2050c8', '938e28c53eb6c95234aacf45367086cac7a7c2579f0289d088aa6206f0b8227d')  # diagnostico ou SGO 0.8.0\n    'switchroot\\sgo\\Image'     = @('294fa7418cf75adc2f267bfc825ff360226f6b23feec2ed2323ae8646cff59e7')  # kernel que iniciou no OLED em 2026-11-16"),
 ("if ($vol.SizeRemaining -lt 64MB)", "if ($vol.SizeRemaining -lt 128MB)"),
 ("'SGO_Backup_EtapaB_'", "'SGO_Backup_081_'"),
 ("# Restaura o cartao ao estado anterior a etapa B.", "# Restaura o cartao ao estado anterior ao SGO 0.8.1."),
 ("Write-Host 'O cartao ja esta com a etapa B. Nada a fazer.'", "Write-Host 'O cartao ja esta com o SGO 0.8.1. Nada a fazer.'"),
 ('Write-Host "ETAPA B INSTALADA E CONFERIDA."', 'Write-Host "SGO 0.8.1 INSTALADO E CONFERIDO."'),
])
sub(R + "tools/make_release.sh", [("SGO_0.8.1_EtapaB", "SGO_0.8.1")])
sub(R + "apps/controles/main.c", [("        char b[96];", "        char b[200];")])
print("patch 0.8.1 ok")
