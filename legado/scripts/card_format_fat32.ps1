# Formata o cartao SGOTESTE em FAT32 (clusters de 32K). Autorizado pelo usuario em 16/11/2026.
# So age sobre um unico volume removivel USB/SD com rotulo SGOTESTE cujo conteudo ja foi copiado e conferido.
$ErrorActionPreference = 'Stop'
$vols = @(Get-Volume | Where-Object { $_.FileSystemLabel -eq 'SGOTESTE' -and $_.DriveLetter })
if ($vols.Count -ne 1) { throw "Esperado 1 volume SGOTESTE, encontrados $($vols.Count)" }
$vol = $vols[0]; $part = Get-Partition -DriveLetter $vol.DriveLetter; $disk = Get-Disk -Number $part.DiskNumber
if ($vol.DriveType -ne 'Removable' -or $disk.IsBoot -or $disk.IsSystem -or $disk.BusType -notin @('USB','SD','MMC') -or $disk.Size -gt 600GB -or $vol.DriveLetter -eq 'C') { throw 'SGOTESTE nao e um cartao removivel seguro. Nada formatado.' }
if (@(Get-Partition -DiskNumber $disk.Number).Count -ne 1) { throw 'O cartao tem mais de uma particao. Nada formatado.' }
# o conteudo atual precisa estar integralmente copiado no PC
$snap = Get-Content 'C:\SGO_Work\card_snapshot.sha256'
foreach ($line in $snap) {
    $h, $rel = $line -split '  ', 2
    $a = Join-Path "$($vol.DriveLetter):\" $rel; $b = Join-Path 'C:\SGO_Work\card_snapshot' $rel
    if ((Get-FileHash -LiteralPath $a -Algorithm SHA256).Hash.ToLower() -ne $h -or (Get-FileHash -LiteralPath $b -Algorithm SHA256).Hash.ToLower() -ne $h) { throw "Copia do cartao desatualizada: $rel. Nada formatado." }
}
$extra = @(Get-ChildItem -LiteralPath "$($vol.DriveLetter):\" -Recurse -File -Force | Where-Object { $_.FullName -notlike '*System Volume Information*' }).Count
if ($extra -ne $snap.Count) { throw "O cartao tem $extra arquivos e a copia tem $($snap.Count). Nada formatado." }
Write-Host "Formatando $($vol.DriveLetter): (disco $($disk.Number), $($disk.FriendlyName)) em FAT32..."
$out = cmd /c "format $($vol.DriveLetter): /FS:FAT32 /A:32K /V:SGOTESTE /Q /X /Y" 2>&1 | Out-String
Write-Host $out
Start-Sleep -Seconds 2
Get-Volume -DriveLetter $vol.DriveLetter | Select-Object DriveLetter, FileSystemLabel, FileSystem, DriveType, @{n='GB';e={[math]::Round($_.Size/1GB,1)}}, AllocationUnitSize | Format-Table -AutoSize
