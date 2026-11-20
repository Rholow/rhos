# Testa install_sgo.ps1 (0.8.1) contra uma pasta que imita o cartao no estado atual (SGO 0.8.0 instalado).
$ErrorActionPreference = 'Stop'
$rel = 'C:\SGO_Work\release\SGO_0.8.1'
$inst = "$rel\install_sgo.ps1"
$mock = 'C:\SGO_Work\mockcard'
$ok = 0; $bad = 0
function Check($name, $cond) { if ($cond) { $script:ok++ } else { $script:bad++; Write-Host "FALHOU: $name" -ForegroundColor Red } }
function FHash($p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLower() }
function Run([string[]]$extra) { $ErrorActionPreference = 'Continue'; $o = & powershell -NoProfile -ExecutionPolicy Bypass -File $inst -RaizDeTeste $mock @extra 2>&1 | Out-String; return $o }
# estado do cartao real hoje: arquivos da 0.8.0 sobre a base auditada
Copy-Item 'C:\SGO_Work\release\SGO_0.8.0_EtapaB\sd\*' $mock -Recurse -Force
Copy-Item '\\wsl.localhost\Ubuntu-24.04\home\usuario\SGO_Candidato_PC_01\Image' "$mock\switchroot\sgo\Image" -Force
$before = @(Get-ChildItem $env:USERPROFILE -Directory -Filter 'SGO_Backup_081_*' | ForEach-Object FullName)
$oldImage = FHash "$mock\switchroot\sgo\Image"; $oldInit = FHash "$mock\switchroot\sgo\initramfs"

$o = Run @()
Check 'simulacao avisa que nao gravou' ($o -match 'SIMULACAO: nada foi gravado')
Check 'simulacao nao altera kernel' ((FHash "$mock\switchroot\sgo\Image") -eq $oldImage)
Check 'plano troca o kernel' ($o -match 'switchroot\\sgo\\Image\s+SUBSTITUIR')
Check 'plano mantem bl33' ($o -match 'bl33\.bin\s+ja atualizado')

Copy-Item "$mock\switchroot\sgo\oled.dtb" "$mock\dtb.bak"
Add-Content -LiteralPath "$mock\switchroot\sgo\oled.dtb" -Value 'x'
$o = Run @('-Aplicar')
Check 'DTB alterado e recusado' ($o -match 'Arquivo diferente do auditado')
Check 'recusa nao grava kernel' ((FHash "$mock\switchroot\sgo\Image") -eq $oldImage)
Move-Item "$mock\dtb.bak" "$mock\switchroot\sgo\oled.dtb" -Force

Copy-Item "$mock\switchroot\sgo\Image" "$mock\img.bak"
Add-Content -LiteralPath "$mock\switchroot\sgo\Image" -Value 'x'
$o = Run @('-Aplicar')
Check 'kernel desconhecido e recusado' ($o -match 'estado desconhecido')
Check 'recusa nao troca initramfs' ((FHash "$mock\switchroot\sgo\initramfs") -eq $oldInit)
Move-Item "$mock\img.bak" "$mock\switchroot\sgo\Image" -Force

$o = Run @('-Aplicar')
Write-Host $o
Check 'aplicar conclui' ($o -match 'SGO 0.8.1 INSTALADO E CONFERIDO')
$sum = @{}; Get-Content "$rel\SHA256SUMS.txt" | ForEach-Object { if ($_ -match '^([0-9a-f]{64})\s+\./sd/(.+)$') { $sum[$Matches[2]] = $Matches[1] } }
foreach ($k in $sum.Keys) { Check "cartao igual ao pacote: $k" ((FHash (Join-Path $mock ($k -replace '/', '\'))) -eq $sum[$k]) }
Check 'bl31 intacto' ((FHash "$mock\switchroot\sgo\bl31.bin") -eq 'a04ea4999987e8f77f6f0cb6d1086864620ed07c56bd6487d9370ff663e03e3f')
$o = Run @('-Aplicar')
Check 'segunda execucao nao faz nada' ($o -match 'Nada a fazer')

$new = @(Get-ChildItem $env:USERPROFILE -Directory -Filter 'SGO_Backup_081_*' | ForEach-Object FullName | Where-Object { $_ -notin $before })
Check 'um backup criado' ($new.Count -eq 1)
if ($new.Count -eq 1) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $new[0] 'restaurar.ps1') | Out-Null
    Check 'restaurar devolve o kernel anterior' ((FHash "$mock\switchroot\sgo\Image") -eq $oldImage)
    Check 'restaurar devolve o initramfs 0.8.0' ((FHash "$mock\switchroot\sgo\initramfs") -eq $oldInit)
    Remove-Item -LiteralPath $new[0] -Recurse -Force
}
Write-Host "TESTES INSTALADOR: $ok ok, $bad falhas"
