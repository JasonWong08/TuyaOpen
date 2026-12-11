#Requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Port = $env:PORT,
    [string]$FirmwareShare = $env:PETOI_TUYA_FW_DIR
)

$ErrorActionPreference = 'Stop'

if ($env:OS -ne 'Windows_NT') {
    throw 'Run this script in PowerShell on Windows.'
}
if (-not $FirmwareShare) {
    $FirmwareShare = '\\DS224plus\PetoiSpace\Quaddle\Upload_Firmwares\Firmwares\Tuya'
}

function Find-QioFirmware {
    param([string]$AppDir)

    $config = Join-Path $AppDir '.build\cache\using.config'
    if (-not (Test-Path -LiteralPath $config -PathType Leaf)) {
        return
    }

    $name = $null
    $version = $null
    switch -Regex -File $config {
        '^CONFIG_PROJECT_NAME="([^"]+)"$' { $name = $Matches[1] }
        '^CONFIG_PROJECT_VERSION="([^"]+)"$' { $version = $Matches[1] }
    }
    if (-not $name -or -not $version) {
        return
    }

    $binName = "${name}_QIO_${version}.bin"
    $buildBin = Join-Path $AppDir ".build\bin\$binName"
    if (Test-Path -LiteralPath $buildBin -PathType Leaf) {
        return $buildBin
    }

    $distBin = Join-Path $AppDir "dist\${name}_${version}\$binName"
    if (Test-Path -LiteralPath $distBin -PathType Leaf) {
        return $distBin
    }
}

function Publish-QioFirmware {
    param([string]$Source, [string]$DatedName, [string]$Digest, [string]$Share)

    if ([IO.Path]::GetFileName($Source) -notlike 'your_chat_bot_QIO_*.bin') {
        return
    }
    if (-not (Test-Path -LiteralPath $Share -PathType Container -ErrorAction SilentlyContinue)) {
        Write-Warning "PetoiSpace firmware directory unavailable, skip publish: $Share"
        return
    }

    $previous = Get-ChildItem -LiteralPath $Share -File -Filter 'your_chat_bot_QIO_*.bin'
    foreach ($file in $previous) {
        if ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -eq $Digest) {
            Write-Host "PetoiSpace firmware already up to date: $($file.FullName)"
            return
        }
    }

    $history = Join-Path $Share 'Histories'
    [void][IO.Directory]::CreateDirectory($history)
    $destination = Join-Path $Share $DatedName
    $stagedFile = Join-Path $Share ('.' + [IO.Path]::GetRandomFileName() + '.tmp')
    try {
        Copy-Item -LiteralPath $Source -Destination $stagedFile
        foreach ($file in $previous) {
            $archived = Join-Path $history $file.Name
            Move-Item -LiteralPath $file.FullName -Destination $archived -Force
            Write-Host "Moved previous firmware to $archived"
        }
        Move-Item -LiteralPath $stagedFile -Destination $destination
        Write-Host "Published firmware: $destination"
    }
    finally {
        if (Test-Path -LiteralPath $stagedFile -PathType Leaf) {
            Remove-Item -LiteralPath $stagedFile -ErrorAction SilentlyContinue
        }
    }
}

function Get-FlashPort {
    param([string]$RequestedPort)

    if ($RequestedPort) {
        if ($RequestedPort -notmatch '^COM[0-9]+$') {
            throw "Invalid serial port '$RequestedPort'. Specify a port such as -Port COM105. Firmware saved."
        }
        return $RequestedPort.ToUpperInvariant()
    }

    $ports = @([System.IO.Ports.SerialPort]::GetPortNames() | Where-Object { $_ -match '^COM[0-9]+$' })
    if ($ports -contains 'COM105') {
        return 'COM105'
    }
    if ($ports.Count -eq 1) {
        return $ports[0].ToUpperInvariant()
    }
    if ($ports.Count -gt 1) {
        throw "Multiple serial ports found ($($ports -join ', ')). Specify -Port explicitly. Firmware saved."
    }
    throw 'No serial port found. Connect the board and specify -Port if needed. Firmware saved.'
}

$appDir = Join-Path $PSScriptRoot 'apps\tuya.ai\your_chat_bot'
$tos = Join-Path $PSScriptRoot 'tos.py'
$venv = Join-Path $PSScriptRoot '.venv'
$venvScripts = Join-Path $venv 'Scripts'
$python = Join-Path $venvScripts 'python.exe'
$requirements = Join-Path $PSScriptRoot 'requirements.txt'

$savedEnvironment = @{}
foreach ($name in @('PATH', 'MSYSTEM', 'OPEN_SDK_ROOT', 'OPEN_SDK_PYTHON', 'OPEN_SDK_PIP', 'PYTHONUNBUFFERED')) {
    $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name)
}

Push-Location -LiteralPath $appDir
try {
    # ESP-IDF's Windows batch scripts require MSYSTEM to be absent.
    Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
    if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
        if (Get-Command py.exe -CommandType Application -ErrorAction SilentlyContinue) {
            & py.exe -3 -m venv $venv
        }
        else {
            & python.exe -m venv $venv
        }
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to create the project virtual environment (exit code $LASTEXITCODE)."
        }
    }

    $env:PATH = "$venvScripts;$env:PATH"
    $env:OPEN_SDK_ROOT = $PSScriptRoot
    $env:OPEN_SDK_PYTHON = $python
    $env:OPEN_SDK_PIP = Join-Path $venvScripts 'pip.exe'
    $env:PYTHONUNBUFFERED = '1'

    & $python -m pip install -r $requirements
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to install TuyaOpen dependencies (exit code $LASTEXITCODE)."
    }

    $before = Find-QioFirmware -AppDir $appDir
    $digestBefore = if ($before) { (Get-FileHash -LiteralPath $before -Algorithm SHA256).Hash }

    Write-Host "Build in $appDir"
    & $python $tos build
    if ($LASTEXITCODE -ne 0) {
        throw "TuyaOpen build failed (exit code $LASTEXITCODE)."
    }

    $firmware = Find-QioFirmware -AppDir $appDir
    if (-not $firmware) {
        throw "No QIO firmware for the active project configuration found in $appDir."
    }
    $digest = (Get-FileHash -LiteralPath $firmware -Algorithm SHA256).Hash
    if ($digest -eq $digestBefore) {
        Write-Host 'Firmware unchanged, skip copying and flashing.'
        return
    }

    $stamp = Get-Date -Format 'yyyyMMdd_HHmm'
    $baseName = [IO.Path]::GetFileNameWithoutExtension($firmware)
    $baseName = $baseName -replace '_[0-9]+(\.[0-9]+)+$', ''
    $datedName = "${baseName}_${stamp}.bin"
    $localCopy = Join-Path $PSScriptRoot $datedName
    Copy-Item -LiteralPath $firmware -Destination $localCopy -Force
    Write-Host "Firmware copy: $localCopy"
    Publish-QioFirmware -Source $firmware -DatedName $datedName -Digest $digest -Share $FirmwareShare

    $flashPort = Get-FlashPort -RequestedPort $Port
    Write-Host "Flash $flashPort"
    & $python $tos flash -p $flashPort
    if ($LASTEXITCODE -ne 0) {
        throw "TuyaOpen flash failed (exit code $LASTEXITCODE)."
    }
    Write-Host 'Flash done. Press Reset (do not hold Boot) to run the app.'
}
finally {
    Pop-Location
    foreach ($name in $savedEnvironment.Keys) {
        if ($null -eq $savedEnvironment[$name]) {
            Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue
        }
        else {
            Set-Item -LiteralPath "Env:$name" -Value $savedEnvironment[$name]
        }
    }
}
