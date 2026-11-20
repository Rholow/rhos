# Repoe no cartao SGOTESTE o conteudo copiado antes da formatacao, instala o SGO e a imagem de dados; confere tudo.
$ErrorActionPreference = 'Stop'
$vols = @(Get-Volume | Where-Object { $_.FileSystemLabel -eq 'SGOTESTE' -and $_.DriveLetter })
if ($vols.Count -ne 1) { throw "Esperado 1 volume SGOTESTE, encontrados $($vols.Count)" }
$vol = $vols[0]; $disk = Get-Disk -Number (Get-Partition -DriveLetter $vol.DriveLetter).DiskNumber
if ($vol.DriveType -ne 'Removable' -or $disk.IsBoot -or $disk.IsSystem -or $disk.BusType -notin @('USB','SD','MMC')) { throw 'SGOTESTE nao e um cartao removivel' }
$root = "$($vol.DriveLetter):\"
function FHash($p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLower() }
$n = 0
foreach ($line in Get-Content 'C:\SGO_Work\card_snapshot.sha256') {
    $h, $rel = $line -split '  ', 2
    $to = Join-Path $root $rel
    $dir = Split-Path $to
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
    Copy-Item -LiteralPath (Join-Path 'C:\SGO_Work\card_snapshot' $rel) -Destination $to -Force
    if ((FHash $to) -ne $h) { throw "Reposicao divergente: $rel" }
    $n++
}
Write-Host "$n arquivos repostos e conferidos."
& powershell -NoProfile -ExecutionPolicy Bypass -File C:\SGO_Work\release\SGO_0.8.1\install_sgo.ps1 -Aplicar
if ($LASTEXITCODE -ne 0) { throw 'Instalador falhou' }
New-Item -ItemType Directory -Force (Join-Path $root 'sgo\packages') | Out-Null
$img = 'C:\SGO_Work\release\data.img'
Copy-Item -LiteralPath $img -Destination (Join-Path $root 'sgo\data.img') -Force
if ((FHash (Join-Path $root 'sgo\data.img')) -ne (FHash $img)) { throw 'Imagem de dados divergente no cartao' }
Write-Host 'Imagem de dados copiada e conferida.'
Get-ChildItem -LiteralPath $root -Recurse -File -Force | Where-Object { $_.FullName -notlike '*System Volume Information*' -and $_.FullName -notlike '*\bootloader\*' } | ForEach-Object { "{0}  {1,11}  {2}" -f (FHash $_.FullName).Substring(0, 12), $_.Length, $_.FullName }
Get-Volume -DriveLetter $vol.DriveLetter | Select-Object FileSystemLabel, FileSystem, @{n='GB';e={[math]::Round($_.Size/1GB,1)}}, @{n='LivreGB';e={[math]::Round($_.SizeRemaining/1GB,1)}} | Format-Table -AutoSize
