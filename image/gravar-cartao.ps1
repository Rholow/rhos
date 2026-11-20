<#
RhOS (trilha B): grava o microSD no Windows (PowerShell como administrador).

  powershell -ExecutionPolicy Bypass -File image\gravar-cartao.ps1 -Disco 1 -Sd <pasta build\sd> -Hekate <pasta com bootloader\ e hekate_ctcaer_*.bin>

APAGA O CARTÃO INTEIRO e cria:
  p1 FAT32 "RHOS" (2 GB)  Hekate + bootloader\ini\RhOS-B.ini + switchroot\rhos-b\
  p2 Linux (0x83, resto)  raiz.ext4 (ostree do RhOS), gravada direto e conferida por SHA-256
Travas: só disco USB/SD, de 8 GB a 2 TB, que não seja o disco do sistema; o cartão precisa ter o
Hekate (hekate_ctcaer_*.bin) a menos que -SemHekateNoCartao seja passado.
Rollback: não há (o cartão é apagado). Antes, guarde o que quiser (image\sd.sh não toca no cartão).
#>
param(
    [Parameter(Mandatory)][int]$Disco,
    [Parameter(Mandatory)][string]$Sd,
    [Parameter(Mandatory)][string]$Hekate,
    [switch]$SemHekateNoCartao,
    # só relê a partição 2 e confere o SHA-256 (não apaga nem grava nada)
    [switch]$SoConferir
)
$ErrorActionPreference = 'Stop'
function Morrer($m) { Write-Host "gravar: $m" -ForegroundColor Red; exit 1 }

$adm = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $adm) { Morrer "rode como administrador" }
$raiz = Join-Path $Sd 'raiz.ext4'; $fat = Join-Path $Sd 'fat'
if (-not (Test-Path $raiz) -or -not (Test-Path (Join-Path $fat 'switchroot\rhos-b\bl33.bin'))) { Morrer "faltam raiz.ext4 ou fat\ em $Sd (image/sd.sh)" }

# Relê a partição 2 do disco e compara com o SHA-256 do raiz.ext4 (só leitura).
function Conferir {
    $p2 = Get-Partition -DiskNumber $Disco -PartitionNumber 2
    $tam = [int64](Get-Item $raiz).Length
    $bloco = 4MB; $buf = New-Object byte[] $bloco
    Write-Host "gravar: conferindo a partição 2 (SHA-256)..."
    $esperado = (Get-Content (Join-Path $Sd 'raiz.ext4.sha256')).Split(' ')[0].ToLower()
    $leit = New-Object IO.FileStream("\\.\PhysicalDrive$Disco", [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite, $bloco)
    $leit.Seek($p2.Offset, [IO.SeekOrigin]::Begin) | Out-Null
    $sha = [Security.Cryptography.SHA256]::Create(); $resto = $tam
    while ($resto -gt 0) {
        # Int64 dos dois lados: 16 GB não cabem em Int32 (o [math]::Min misturado quebrava aqui)
        $pedir = [int]([math]::Min([int64]$bloco, [int64]$resto))
        $n = $leit.Read($buf, 0, $pedir)
        if ($n -le 0) { break }
        $sha.TransformBlock($buf, 0, $n, $null, 0) | Out-Null; $resto -= $n
    }
    $sha.TransformFinalBlock((New-Object byte[] 0), 0, 0) | Out-Null; $leit.Close()
    if ($resto -ne 0) { Morrer "a partição 2 terminou antes do esperado (faltaram $resto bytes)" }
    $obtido = ([BitConverter]::ToString($sha.Hash) -replace '-', '').ToLower()
    if ($obtido -ne $esperado) { Morrer "SHA-256 da partição 2 não confere (esperado $esperado, obtido $obtido)" }
    return $obtido
}
if ($SoConferir) {
    $d = Get-Disk -Number $Disco
    if ($d.IsBoot -or $d.IsSystem -or $d.BusType -notin @('USB', 'SD', 'MMC')) { Morrer "disco $Disco não é o microSD" }
    $h = Conferir
    Write-Host "gravar: partição 2 conferida ($h)." -ForegroundColor Green
    exit 0
}
if (-not (Test-Path (Join-Path $Hekate 'bootloader\sys\l4t'))) { Morrer "pasta do Hekate sem bootloader\sys\l4t: $Hekate" }
$hekBin = Get-ChildItem $Hekate -Filter 'hekate_ctcaer_*.bin' | Select-Object -First 1
if (-not $hekBin) { Morrer "falta hekate_ctcaer_*.bin em $Hekate" }

# --- travas do disco ---------------------------------------------------------------------------
$d = Get-Disk -Number $Disco
if ($d.IsBoot -or $d.IsSystem) { Morrer "disco $Disco é o do sistema" }
if ($d.BusType -notin @('USB', 'SD', 'MMC')) { Morrer "disco $Disco não é USB/SD ($($d.BusType))" }
if ($d.Size -lt 8GB -or $d.Size -gt 2TB) { Morrer "tamanho estranho para um microSD: $([math]::Round($d.Size/1GB)) GB" }
if (-not $SemHekateNoCartao) {
    $temHekate = $false
    foreach ($p in (Get-Partition -DiskNumber $Disco -ErrorAction SilentlyContinue)) {
        if ($p.DriveLetter -and (Get-ChildItem "$($p.DriveLetter):\" -Filter 'hekate_ctcaer_*.bin' -ErrorAction SilentlyContinue)) { $temHekate = $true }
    }
    if (-not $temHekate) { Morrer "o disco $Disco não tem o Hekate; confira o número (ou use -SemHekateNoCartao)" }
}
Write-Host "gravar: disco $Disco = $($d.FriendlyName), $([math]::Round($d.Size/1GB)) GB, $($d.BusType)"

# --- partições (diskpart: o PowerShell não cria tipo 0x83) ------------------------------------
$letra = 'R'
while (Test-Path "${letra}:\") { $letra = [char]([int][char]$letra + 1) }
$script = @"
select disk $Disco
clean
create partition primary size=2048
format fs=fat32 quick label=RHOS
active
assign letter=$letra
create partition primary
set id=83 override
"@
$tmp = New-TemporaryFile
Set-Content -Path $tmp -Value $script -Encoding ascii
diskpart /s $tmp | Out-Host
Remove-Item $tmp
Start-Sleep -Seconds 3
if (-not (Test-Path "${letra}:\")) { Morrer "a FAT32 não montou em ${letra}:" }

# --- FAT32: Hekate (do backup) + boot do RhOS --------------------------------------------------
Copy-Item -Recurse -Force (Join-Path $Hekate 'bootloader') "${letra}:\"
Remove-Item -Force -ErrorAction SilentlyContinue "${letra}:\bootloader\ini\RhOS.ini"   # entrada da 2.x (apagada junto)
Copy-Item -Force $hekBin.FullName "${letra}:\"
if (Test-Path (Join-Path $Hekate 'payload.bin')) { Copy-Item -Force (Join-Path $Hekate 'payload.bin') "${letra}:\" }
# cópias explícitas: com a pasta bootloader\ já criada, um Copy-Item -Recurse de fat\* podia aninhar
# (R:\bootloader\bootloader) em vez de mesclar
New-Item -ItemType Directory -Force "${letra}:\bootloader\ini" | Out-Null
Copy-Item -Force (Join-Path $fat 'bootloader\ini\RhOS-B.ini') "${letra}:\bootloader\ini\RhOS-B.ini"
Copy-Item -Recurse -Force (Join-Path $fat 'switchroot') "${letra}:\"
New-Item -ItemType Directory -Force "${letra}:\rhos\logs" | Out-Null
# APKs: o dono copia os .apk aqui pelo PC; no boot o RhOS instala sozinho (rhos apks-cartao + interface)
New-Item -ItemType Directory -Force "${letra}:\rhos\apks" | Out-Null
Set-Content -Encoding UTF8 "${letra}:\rhos\apks\LEIA-ME.txt" @(
    'Copie aqui os arquivos .apk dos apps Android que quer instalar.',
    'No proximo boot o RhOS instala sozinho, em segundo plano, e o app aparece na aba Android.',
    'Os arquivos ja trazidos vao para a pasta copiados (pode apagar depois).'
)
foreach ($f in @('bootloader\ini\RhOS-B.ini', 'bootloader\sys\l4t', 'switchroot\rhos-b\bl31.bin', 'switchroot\rhos-b\bl33.bin', 'switchroot\rhos-b\boot.scr', 'switchroot\rhos-b\oled.dtb', $hekBin.Name)) {
    if (-not (Test-Path "${letra}:\$f")) { Morrer "faltou na FAT32: $f" }
}
Write-Host "gravar: FAT32 pronta em ${letra}:"

# --- p2: ext4 cru, direto no disco físico, e conferência -----------------------------------------
$p2 = Get-Partition -DiskNumber $Disco -PartitionNumber 2
$tam = (Get-Item $raiz).Length
if ($tam -gt $p2.Size) { Morrer "raiz.ext4 ($tam) maior que a partição 2 ($($p2.Size))" }
$bloco = 4MB
$ent = [IO.File]::OpenRead($raiz)
$sai = New-Object IO.FileStream("\\.\PhysicalDrive$Disco", [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::ReadWrite, $bloco, [IO.FileOptions]::WriteThrough)
$sai.Seek($p2.Offset, [IO.SeekOrigin]::Begin) | Out-Null
$buf = New-Object byte[] $bloco; $feito = 0; $t0 = Get-Date
while (($n = $ent.Read($buf, 0, $bloco)) -gt 0) {
    if ($n % 512) { $n += 512 - ($n % 512) }   # setor inteiro (o arquivo já é múltiplo de 4 KiB)
    $sai.Write($buf, 0, $n); $feito += $n
    if (($feito % 512MB) -eq 0) { Write-Host ("gravar: {0:N1} de {1:N1} GB ({2:N0} MB/s)" -f ($feito/1GB), ($tam/1GB), ($feito/1MB/((Get-Date)-$t0).TotalSeconds)) }
}
$sai.Flush(); $sai.Close(); $ent.Close()

$obtido = Conferir
Write-Host "gravar: pronto. FAT32 em ${letra}: e ext4 conferido ($obtido)." -ForegroundColor Green
