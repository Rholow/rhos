# Copia todo o conteudo do cartao SGOTESTE para o PC e confere arquivo por arquivo (somente leitura no cartao).
$ErrorActionPreference = 'Stop'
$vols = @(Get-Volume | Where-Object { $_.FileSystemLabel -eq 'SGOTESTE' -and $_.DriveLetter })
if ($vols.Count -ne 1) { throw "Esperado 1 volume SGOTESTE, encontrados $($vols.Count)" }
$vol = $vols[0]; $disk = Get-Disk -Number (Get-Partition -DriveLetter $vol.DriveLetter).DiskNumber
if ($vol.DriveType -ne 'Removable' -or $disk.IsBoot -or $disk.IsSystem -or $disk.BusType -notin @('USB','SD','MMC')) { throw 'SGOTESTE nao e um cartao removivel' }
$src = "$($vol.DriveLetter):\"
$dst = 'C:\SGO_Work\card_snapshot'
if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
New-Item -ItemType Directory $dst | Out-Null
$files = Get-ChildItem -LiteralPath $src -Recurse -File -Force | Where-Object { $_.FullName -notlike "$src`System Volume Information*" }
$list = @()
foreach ($f in $files) {
    $rel = $f.FullName.Substring($src.Length)
    $to = Join-Path $dst $rel
    New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
    Copy-Item -LiteralPath $f.FullName -Destination $to
    $h1 = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash; $h2 = (Get-FileHash -LiteralPath $to -Algorithm SHA256).Hash
    if ($h1 -ne $h2) { throw "Copia divergente: $rel" }
    $list += "$($h1.ToLower())  $rel"
}
Set-Content -LiteralPath 'C:\SGO_Work\card_snapshot.sha256' -Value $list -Encoding UTF8
"{0} arquivos copiados e conferidos ({1:N1} MB) de {2} ({3}, {4:N1} GB, disco {5} {6})" -f $files.Count, (($files | Measure-Object Length -Sum).Sum / 1MB), $src, $vol.FileSystem, ($vol.Size / 1GB), $disk.Number, $disk.BusType
Get-Partition -DiskNumber $disk.Number | Select-Object PartitionNumber, DriveLetter, Offset, @{n='GB';e={[math]::Round($_.Size/1GB,2)}}, Type, IsActive | Format-Table -AutoSize
