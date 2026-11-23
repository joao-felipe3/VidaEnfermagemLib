<#
.SYNOPSIS
    Gera o APK do VIDA Enfermagem para o Meta Quest 3 e copia para o Google Drive.

.DESCRIPTION
    1. Roda o BuildCookRun da Unreal (Android ASTC) na configuracao escolhida.
    2. Copia o APK gerado para a pasta do Google Drive para Desktop, com data,
       configuracao e commit no nome (ex.: MedicalGestureLib-Shipping-2026-11-23_1430-b6bc769.apk).
    O Drive para Desktop faz o upload sozinho.

    Pre-requisitos (uma vez por maquina):
      - UE 5.4 com a plataforma Android instalada (Epic Launcher > Opcoes > Android)
      - JDK 17 e Android SDK/NDK 25.1.8937393 (ANDROID_HOME, JAVA_HOME, NDKROOT)
      - Google Drive para Desktop logado (para a copia)

.PARAMETER Config
    Shipping (padrao, mede o FPS real) ou Development (mais lento, com logs e console).
    A engine do Launcher nao suporta Test para projetos C++.

.PARAMETER DriveDir
    Pasta de destino no Drive. Padrao: $env:VIDA_APK_DRIVE_DIR ou
    "G:\Meu Drive\VIDA-Enfermagem\APKs".

.PARAMETER SkipBuild
    Nao compila; so copia o APK mais recente de Binaries\Android.

.PARAMETER SkipUpload
    Compila, mas nao copia para o Drive.

.PARAMETER ApkPath
    Envia este APK em vez de procurar em Binaries\Android (implica -SkipBuild).

.EXAMPLE
    .\Tools\Build\build_quest_apk.ps1
    .\Tools\Build\build_quest_apk.ps1 -Config Development
    .\Tools\Build\build_quest_apk.ps1 -SkipBuild
#>
[CmdletBinding()]
param(
    [ValidateSet('Shipping', 'Development')]
    [string]$Config = 'Shipping',
    [string]$DriveDir = $(if ($env:VIDA_APK_DRIVE_DIR) { $env:VIDA_APK_DRIVE_DIR } else { 'G:\Meu Drive\VIDA-Enfermagem\APKs' }),
    [string]$EngineDir = 'C:\Program Files\Epic Games\UE_5.4',
    [switch]$SkipBuild,
    [switch]$SkipUpload,
    [string]$ApkPath
)
if ($ApkPath) { $SkipBuild = $true }

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$UProject = Join-Path $ProjectRoot 'MedicalGestureLib.uproject'

function Set-DefaultEnv([string]$Name, [string]$Value) {
    if (-not [Environment]::GetEnvironmentVariable($Name, 'Process')) {
        $userValue = [Environment]::GetEnvironmentVariable($Name, 'User')
        Set-Item "env:$Name" $(if ($userValue) { $userValue } else { $Value })
    }
}

# Toolchain Android: usa as variaveis do usuario e cai nos caminhos padrao.
Set-DefaultEnv 'ANDROID_HOME' (Join-Path $env:LOCALAPPDATA 'Android\Sdk')
Set-DefaultEnv 'NDKROOT' (Join-Path $env:ANDROID_HOME 'ndk\25.1.8937393')
Set-DefaultEnv 'NDK_ROOT' $env:NDKROOT
if (-not $env:JAVA_HOME -and -not [Environment]::GetEnvironmentVariable('JAVA_HOME', 'User')) {
    $jdk = Get-ChildItem 'C:\Program Files\Microsoft' -Directory -Filter 'jdk-17*' -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1
    if ($jdk) { $env:JAVA_HOME = $jdk.FullName }
}
Set-DefaultEnv 'JAVA_HOME' ''
$env:PATH = "$env:JAVA_HOME\bin;$env:ANDROID_HOME\platform-tools;$env:PATH"

if (-not $SkipBuild) {
    foreach ($required in @($env:ANDROID_HOME, $env:NDKROOT, $env:JAVA_HOME)) {
        if (-not $required -or -not (Test-Path $required)) {
            throw "Toolchain Android incompleto. Verifique ANDROID_HOME, NDKROOT e JAVA_HOME (valor ausente: '$required')."
        }
    }
    $runUat = Join-Path $EngineDir 'Engine\Build\BatchFiles\RunUAT.bat'
    if (-not (Test-Path $runUat)) { throw "RunUAT nao encontrado em $runUat. Ajuste -EngineDir." }

    Write-Host "==> Gerando APK ($Config) para Android ASTC..." -ForegroundColor Cyan
    $start = Get-Date
    & $runUat BuildCookRun "-project=$UProject" -noP4 -platform=Android -cookflavor=ASTC `
        "-clientconfig=$Config" -build -cook -stage -pak -iostore -package -utf8output -unattended
    if ($LASTEXITCODE -ne 0) { throw "BuildCookRun falhou (exit $LASTEXITCODE). Veja o log acima." }
    Write-Host ("==> Build concluido em {0:hh\:mm\:ss}" -f ((Get-Date) - $start)) -ForegroundColor Green
}

$apk = if ($ApkPath) { Get-Item -LiteralPath $ApkPath } else {
    Get-ChildItem (Join-Path $ProjectRoot 'Binaries\Android') -Filter "*-$Config-*.apk" -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
}
if (-not $apk -and $Config -eq 'Development') {
    # Em Development a Unreal nao poe a configuracao no nome do APK.
    $apk = Get-ChildItem (Join-Path $ProjectRoot 'Binaries\Android') -Filter '*.apk' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -notmatch '-(Shipping|DebugGame|Test)-' } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
}
if (-not $apk) { throw "Nenhum APK $Config encontrado em Binaries\Android." }
Write-Host ("==> APK: {0} ({1:N0} MB, {2})" -f $apk.FullName, ($apk.Length / 1MB), $apk.LastWriteTime)

if ($SkipUpload) { return }

if (-not (Test-Path (Split-Path $DriveDir -Qualifier))) {
    throw "Unidade do Drive nao encontrada ($DriveDir). O Google Drive para Desktop esta aberto e logado?"
}
New-Item -ItemType Directory -Force $DriveDir | Out-Null

$sha = (git -C $ProjectRoot rev-parse --short HEAD 2>$null)
if (-not $sha) { $sha = 'nogit' }
$dirty = if (git -C $ProjectRoot status --porcelain 2>$null) { '-dirty' } else { '' }
$stamp = $apk.LastWriteTime.ToString('yyyy-MM-dd_HHmm')
$destName = "MedicalGestureLib-$Config-$stamp-$sha$dirty.apk"
$dest = Join-Path $DriveDir $destName

Write-Host "==> Copiando para $dest ..." -ForegroundColor Cyan
Copy-Item -LiteralPath $apk.FullName -Destination $dest -Force
Write-Host "==> Copiado. O Google Drive para Desktop vai enviar o arquivo em segundo plano." -ForegroundColor Green
Write-Host ""
Write-Host "Para instalar no Quest 3 (modo desenvolvedor + cabo USB):"
Write-Host "  adb install -r `"$dest`""
