# Instalador do Switch Gaming OS 0.9.0 no cartao de teste.
# Sem -Aplicar: somente leitura (mostra o plano). Com -Aplicar: troca os arquivos listados no plano, com backup e leitura de volta.
# Antes de trocar, guarda a versao 0.8.1 em switchroot\sgo081 (entrada "SGO 0.8.1 (versao anterior)" no Hekate).
# Nunca formata, particiona, toca em NAND/emuMMC, Hekate, Atmosphere ou qualquer outro arquivo do cartao.
param([switch]$Aplicar, [string]$RaizDeTeste)
$ErrorActionPreference = 'Stop'
$pkg = Split-Path -Parent $MyInvocation.MyCommand.Path
function Hash([string]$p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLower() }

$sums = @{}
Get-Content -LiteralPath (Join-Path $pkg 'SHA256SUMS.txt') | ForEach-Object { if ($_ -match '^([0-9a-f]{64})\s+\./(.+)$') { $sums[$Matches[2]] = $Matches[1] } }
$novos = [ordered]@{
    'switchroot\sgo\bl33.bin'    = 'sd/switchroot/sgo/bl33.bin'
    'switchroot\sgo\boot.scr'    = 'sd/switchroot/sgo/boot.scr'
    'switchroot\sgo\initramfs'   = 'sd/switchroot/sgo/initramfs'
    'switchroot\sgo\Image'       = 'sd/switchroot/sgo/Image'
    'bootloader\ini\SGO.ini'     = 'sd/bootloader/ini/SGO.ini'
    'sgo\runtimes\linux.sqfs'    = 'sd/sgo/runtimes/linux.sqfs'
}
Write-Host 'Conferindo o pacote (pode levar alguns minutos por causa do runtime Linux)...'
foreach ($rel in $novos.Values) {
    if (-not $sums.ContainsKey($rel)) { throw "Pacote incompleto: $rel ausente de SHA256SUMS.txt" }
    if ((Hash (Join-Path $pkg $rel)) -ne $sums[$rel]) { throw "Pacote corrompido: $rel" }
}
if ($sums['sd/switchroot/sgo/bl33.bin'] -ne 'fd8f0b274573be4cb3560605a37b91289da12d1ca3edbc30c8954c1591fc54ca') { throw 'bl33.bin do pacote nao e o U-Boot 16 auditado.' }

$fixos = @{
    'switchroot\sgo\bl31.bin' = @('a04ea4999987e8f77f6f0cb6d1086864620ed07c56bd6487d9370ff663e03e3f')   # ATF 13
    'switchroot\sgo\oled.dtb' = @('1f87dcfa81d0795676c70f34096ead5ba00f07e999fbca934b009b032aac9685')   # DTB OLED, clocks de fabrica
}
$aceitos = @{
    'switchroot\sgo\bl33.bin'  = @('8d4012cfaaaac1debb8bff57bbfde9f18fad4dc5b81460511c6e290d8cce215e', 'fd8f0b274573be4cb3560605a37b91289da12d1ca3edbc30c8954c1591fc54ca')
    'switchroot\sgo\boot.scr'  = @('812980d71114bc71091150011f36e26de6a301ce5c9acc52830a7301f397bbd6', '6e1af883be5ee49d0b989f05d1daa3a17e10bf8c386161c8f2d14a8485eaac5b')
    'switchroot\sgo\initramfs' = @('e6d768569a66c7569d721e9e68de013ffdaef35f00f4a6e55831139a4e2050c8', '938e28c53eb6c95234aacf45367086cac7a7c2579f0289d088aa6206f0b8227d', 'c9bd04d0bbea91ec555c2345754b3c8a97ce4a7ff834307df59353a64b818296')
    'switchroot\sgo\Image'     = @('294fa7418cf75adc2f267bfc825ff360226f6b23feec2ed2323ae8646cff59e7', '096d8fdedbdc0602598d48fdb95d0eaef97563c5b100addda887d7e846802b73')
}
$img081 = '096d8fdedbdc0602598d48fdb95d0eaef97563c5b100addda887d7e846802b73'

if ($RaizDeTeste) {
    $raiz = (Resolve-Path -LiteralPath $RaizDeTeste).Path
    Write-Host "MODO DE TESTE: usando a pasta $raiz no lugar de um cartao." -ForegroundColor Yellow
    $livre = [long]::MaxValue
} else {
    $vols = @(Get-Volume | Where-Object { $_.FileSystemLabel -eq 'SGOTESTE' -and $_.DriveLetter })
    if ($vols.Count -ne 1) { throw "Esperado exatamente 1 volume com rotulo SGOTESTE; encontrados: $($vols.Count). Nada foi gravado." }
    $vol = $vols[0]
    $part = Get-Partition -DriveLetter $vol.DriveLetter
    $disk = Get-Disk -Number $part.DiskNumber
    if ($vol.DriveType -ne 'Removable' -or $disk.IsBoot -or $disk.IsSystem -or $disk.BusType -notin @('USB', 'SD', 'MMC') -or $disk.Size -gt 600GB) {
        throw "O volume SGOTESTE ($($vol.DriveLetter):) nao e um cartao removivel seguro (tipo $($vol.DriveType), barramento $($disk.BusType)). Nada foi gravado."
    }
    if ($vol.FileSystem -ne 'FAT32') { throw "O cartao precisa estar em FAT32 (esta em $($vol.FileSystem)). Nada foi gravado." }
    $raiz = "$($vol.DriveLetter):\"
    $livre = $vol.SizeRemaining
    Write-Host ("Cartao: {0}: rotulo {1}, {2}, {3:N1} GB, disco {4} ({5}, {6})" -f $vol.DriveLetter, $vol.FileSystemLabel, $vol.FileSystem, ($vol.Size / 1GB), $disk.Number, $disk.FriendlyName, $disk.BusType)
}
foreach ($d in 'bootloader\ini', 'bootloader\sys\l4t', 'switchroot\sgo') { if (-not (Test-Path -LiteralPath (Join-Path $raiz $d) -PathType Container)) { throw "Pasta esperada ausente no cartao: $d. Nada foi gravado." } }
$precisa = 0; foreach ($rel in $novos.Values) { $precisa += (Get-Item -LiteralPath (Join-Path $pkg $rel)).Length }
if ($livre -lt $precisa + 512MB) { throw ("Espaco insuficiente: precisa de {0:N1} GB livres. Nada foi gravado." -f (($precisa + 512MB) / 1GB)) }

foreach ($f in $fixos.Keys) {
    $p = Join-Path $raiz $f
    if (-not (Test-Path -LiteralPath $p)) { throw "Arquivo esperado ausente: $f. Nada foi gravado." }
    if ((Hash $p) -notin $fixos[$f]) { throw "Arquivo diferente do auditado: $f. Nada foi gravado." }
    Write-Host "  conferido  $f"
}
# versao anterior preservada como entrada de boot separada
$ant = Join-Path $raiz 'switchroot\sgo081'
$guardar = (-not (Test-Path -LiteralPath $ant)) -and ((Hash (Join-Path $raiz 'switchroot\sgo\Image')) -eq $img081)
if ($guardar) { Write-Host '  plano: copiar a versao 0.8.1 atual para switchroot\sgo081 (entrada de reserva no Hekate)' }
$plano = @()
foreach ($f in $novos.Keys) {
    $p = Join-Path $raiz $f
    $novo = $sums[$novos[$f]]
    if (-not (Test-Path -LiteralPath $p)) {
        if ($aceitos.ContainsKey($f)) { throw "Arquivo esperado ausente: $f. Nada foi gravado." }
        $plano += [pscustomobject]@{ Arquivo = $f; Acao = 'ADICIONAR'; Atual = '-'; Novo = $novo.Substring(0, 12) }
        continue
    }
    $h = Hash $p
    if ($h -eq $novo) { $plano += [pscustomobject]@{ Arquivo = $f; Acao = 'ja atualizado'; Atual = $h.Substring(0, 12); Novo = $novo.Substring(0, 12) }; continue }
    if ($aceitos.ContainsKey($f) -and $h -notin $aceitos[$f]) { throw "Arquivo em estado desconhecido: $f ($($h.Substring(0,12))). Nada foi gravado." }
    $plano += [pscustomobject]@{ Arquivo = $f; Acao = 'SUBSTITUIR'; Atual = $h.Substring(0, 12); Novo = $novo.Substring(0, 12) }
}
$plano | Format-Table -AutoSize | Out-String | Write-Host
$fazer = @($plano | Where-Object { $_.Acao -in 'ADICIONAR', 'SUBSTITUIR' })
if ($fazer.Count -eq 0 -and -not $guardar) { Write-Host 'O cartao ja esta com o SGO 0.9.0. Nada a fazer.' -ForegroundColor Green; return }
if (-not $Aplicar) { Write-Host 'SIMULACAO: nada foi gravado. Para gravar, rode de novo com -Aplicar.' -ForegroundColor Cyan; return }

if ($guardar) {
    New-Item -ItemType Directory -Path $ant | Out-Null
    foreach ($n in 'bl31.bin', 'bl33.bin', 'boot.scr', 'Image', 'initramfs', 'oled.dtb') {
        $a = Join-Path $raiz "switchroot\sgo\$n"; $b = Join-Path $ant $n
        Copy-Item -LiteralPath $a -Destination $b
        if ((Hash $a) -ne (Hash $b)) { throw "Copia da versao anterior divergente: $n" }
    }
    Write-Host '  versao 0.8.1 guardada em switchroot\sgo081'
}
$bk = Join-Path $env:USERPROFILE ('SGO_Backup_090_' + (Get-Date -Format 'yyyyMMdd_HHmmss'))
New-Item -ItemType Directory -Path $bk | Out-Null
$feitos = @()
try {
    foreach ($item in $fazer) {
        $dst = Join-Path $raiz $item.Arquivo
        $src = Join-Path $pkg $novos[$item.Arquivo]
        $salvo = $null
        $dir = Split-Path $dst
        if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
        if ($item.Acao -eq 'SUBSTITUIR' -and (Get-Item -LiteralPath $dst).Length -lt 200MB) {
            $salvo = Join-Path $bk ($item.Arquivo -replace '\\', '__')
            Copy-Item -LiteralPath $dst -Destination $salvo
            if ((Hash $salvo) -ne (Hash $dst)) { throw "Backup de $($item.Arquivo) nao confere." }
        }
        $feitos += [pscustomobject]@{ Dst = $dst; Salvo = $salvo }
        Write-Host "  gravando $($item.Arquivo)..."
        Copy-Item -LiteralPath $src -Destination $dst -Force
        if ((Hash $dst) -ne $sums[$novos[$item.Arquivo]]) { throw "Leitura de volta divergente: $($item.Arquivo)" }
        Write-Host "  gravado e conferido  $($item.Arquivo)"
    }
} catch {
    $erro = $_
    foreach ($f in $feitos) { if ($f.Salvo) { Copy-Item -LiteralPath $f.Salvo -Destination $f.Dst -Force } elseif (Test-Path -LiteralPath $f.Dst) { Remove-Item -LiteralPath $f.Dst -Force } }
    throw "Falha; os arquivos anteriores foram restaurados. Detalhe: $erro"
}
$desfazer = @("# Restaura o cartao ao estado anterior ao SGO 0.9.0.", "`$r = '$raiz'")
foreach ($f in $feitos) { if ($f.Salvo) { $desfazer += "Copy-Item -LiteralPath '$($f.Salvo)' -Destination '$($f.Dst)' -Force" } else { $desfazer += "Remove-Item -LiteralPath '$($f.Dst)' -Force" } }
Set-Content -LiteralPath (Join-Path $bk 'restaurar.ps1') -Value $desfazer -Encoding UTF8
Write-Host "SGO 0.9.0 INSTALADO E CONFERIDO." -ForegroundColor Green
Write-Host "Backup e script de restauracao: $bk"
Write-Host 'Ejete o cartao com seguranca antes de remover.'
