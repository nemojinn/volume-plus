# Installs Volume Plus into VISE's plugins folder, or takes it out again.
# Started by Install.cmd and Uninstall.cmd. Works with Windows PowerShell 5.1.
param([switch]$Uninstall, [string]$Folder)
$ErrorActionPreference = 'Stop'

$Name = 'Volume Plus'
$Settings = 'VolumePlus.ini'   # made by the mod itself, in the plugins folder
$Logs = @()
$Clashes = @('VolumeTiers.asi', 'Earful.asi')    # mods that do the same job, and older versions
$Package = Join-Path (Split-Path -Parent $PSScriptRoot) 'plugins'

function Stop-Here([string]$Text) { Write-Host ''; Write-Host $Text -ForegroundColor Yellow; exit 1 }

function Confirm-Yes([string]$Question) { (Read-Host "$Question [Y/n]") -notmatch '^\s*n' }

# VISE sits next to the program that runs the game, or in the mods folder there.
function Find-Vise([string]$Path) {
    if (-not $Path) { return }
    $Path = $Path.Trim().Trim('"')
    if (Test-Path -LiteralPath $Path -PathType Leaf) { $Path = Split-Path -Parent $Path }
    foreach ($dir in @($Path, (Join-Path $Path 'mods'))) {
        if (Test-Path -LiteralPath (Join-Path $dir 'vise_core.dll') -PathType Leaf) { (Resolve-Path -LiteralPath $dir).ProviderPath }
    }
}

function Find-All {
    # Where the Vodka and Tequila launchers say the game's program is.
    foreach ($launcher in 'app.skuza.vodka', 'app.tequila.launcher') {
        if (-not $env:APPDATA) { continue }
        $file = Join-Path (Join-Path $env:APPDATA $launcher) 'launcher-config.json'
        if (-not (Test-Path -LiteralPath $file)) { continue }
        try { Find-Vise ([string](Get-Content -LiteralPath $file -Raw -Encoding UTF8 | ConvertFrom-Json).paths.larpExe) } catch { }
    }
    # And the folders around this one, in case it was unpacked in there.
    $dir = Split-Path -Parent $PSScriptRoot
    for ($i = 0; $i -lt 3 -and $dir; $i++) { $dir = Split-Path -Parent $dir; if ($dir) { Find-Vise $dir } }
}

function Select-Vise {
    if ($Folder) {
        $found = @(Find-Vise $Folder)
        if (-not $found) { Stop-Here "There is no VISE in $Folder. Get it from https://github.com/letilav0/VISE/releases and install it first." }
        return $found[0]
    }
    $found = @(Find-All | Select-Object -Unique)
    if ($found.Count -eq 1 -and (Confirm-Yes "Use $($found[0])?")) { return $found[0] }
    if ($found.Count -gt 1) {
        Write-Host 'VISE is in more than one place:'
        for ($i = 0; $i -lt $found.Count; $i++) { Write-Host "  $($i + 1)  $($found[$i])" }
        $n = 0
        if ([int]::TryParse((Read-Host 'Which one? Type its number, or press Enter for another folder'), [ref]$n) -and $n -ge 1 -and $n -le $found.Count) {
            return $found[$n - 1]
        }
    }
    Write-Host 'Drag the folder of your launcher (the one with vodka.exe or tequila.exe) into this window and press Enter.'
    $typed = Read-Host 'Folder'
    if (-not $typed) { Stop-Here 'Nothing was changed.' }
    $found = @(Find-Vise $typed)
    if (-not $found) { Stop-Here "There is no VISE in $typed. Get it from https://github.com/letilav0/VISE/releases and install it first." }
    $found[0]
}

# Moves a mod into the .disabled folder next to it, where nothing loads it.
function Disable-Mod([string]$Path) {
    $off = Join-Path (Split-Path -Parent $Path) '.disabled'
    New-Item -ItemType Directory -Force -Path $off | Out-Null
    $to = Join-Path $off (Split-Path -Leaf $Path)
    for ($n = 2; Test-Path -LiteralPath $to; $n++) { $to = Join-Path $off "$(Split-Path -Leaf $Path).$n" }
    Move-Item -LiteralPath $Path -Destination $to
    Write-Host "Moved to $to"
}

try {
    if (-not (Test-Path -LiteralPath $Package)) { Stop-Here 'The plugins folder is missing. Unpack the whole zip first, then start this again.' }
    $files = @(Get-ChildItem -LiteralPath $Package -Recurse -File | ForEach-Object { $_.FullName.Substring($Package.Length + 1) })
    $vise = Select-Vise
    $runner = if ((Split-Path -Leaf $vise) -eq 'mods') { Split-Path -Parent $vise } else { $vise }

    $running = @(Get-Process | Where-Object { $_.Path -and $_.Path.StartsWith($runner + [IO.Path]::DirectorySeparatorChar, 'OrdinalIgnoreCase') -and $_.Name -notlike '*launcher*' })
    if ($running) { Stop-Here "The game is running ($($running[0].Name)). Close it, then start this again." }

    $plugins = Join-Path $vise 'plugins'
    $ini = Join-Path $vise 'vise.ini'
    if ((Test-Path -LiteralPath $ini) -and (Get-Content -LiteralPath $ini -Raw) -match '(?m)^\s*plugins_dir\s*=\s*([^;#\r\n]+)') {
        $plugins = [IO.Path]::Combine($vise, $Matches[1].Trim().Trim('"'))
    }

    if ($Uninstall) {
        $theirs = @($Settings) + $Logs | Where-Object { Test-Path -LiteralPath (Join-Path $plugins $_) }
        $gone = 0
        foreach ($file in $files) {
            $at = Join-Path $plugins $file
            if (Test-Path -LiteralPath $at) { Remove-Item -LiteralPath $at; $gone++ }
        }
        if ($theirs -and -not (Confirm-Yes 'Keep your settings?')) { $theirs | ForEach-Object { Remove-Item -LiteralPath (Join-Path $plugins $_) } }
        $files | ForEach-Object { Split-Path -Parent (Join-Path $plugins $_) } | Select-Object -Unique |
            Where-Object { $_ -ne $plugins -and (Test-Path -LiteralPath $_) -and -not (Get-ChildItem -LiteralPath $_ -Force) } |
            ForEach-Object { Remove-Item -LiteralPath $_ }
        Write-Host ''
        if ($gone) { Write-Host "$Name is uninstalled." -ForegroundColor Green } else { Write-Host "$Name wasn't installed in $plugins." }
        exit 0
    }

    foreach ($dir in @($plugins, (Join-Path $runner 'mods')) | Select-Object -Unique) {
        foreach ($clash in $Clashes) {
            $at = Join-Path $dir $clash
            if (-not (Test-Path -LiteralPath $at -PathType Leaf)) { continue }
            Write-Host "$at does the same job as $Name, so the two can't run together."
            if (Confirm-Yes 'Switch it off?') { Disable-Mod $at } else { Stop-Here 'Nothing was installed.' }
        }
    }

    foreach ($file in $files) {
        $to = Join-Path $plugins $file
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
        Copy-Item -LiteralPath (Join-Path $Package $file) -Destination $to -Force
        if ($env:OS -eq 'Windows_NT') { Unblock-File -LiteralPath $to }
    }
    Write-Host ''
    Write-Host "$Name is installed in $plugins" -ForegroundColor Green
    Write-Host 'Start the game as usual.'
} catch {
    Stop-Here "It didn't work: $($_.Exception.Message)"
}
