# Compila "OwnWave Setup.exe" con el compilador de C# que trae Windows (.NET Framework 4).
# Mete adentro el mod, ScriptHook VI, el ini por defecto y la portada.
param([string]$Out = (Join-Path $PSScriptRoot "OwnWave Setup.exe"), [switch]$Test)  # -Test: version de pruebas (capturas, --test), no se publica
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$res = @{
    'ow.asi'     = "$root\scripthook-vi\build\shvi\plugins\ownwave.asi"
    'ow.core'    = "$root\dist\game\shvi\shvi_core.dll"
    'ow.loader'  = "$root\dist\proxies\xinput1_4\xinput1_4.dll"
    'ow.loaderv' = "$root\scripthook-vi\build\proxies\version\Release\version.dll"
    'ow.natives' = "$root\dist\game\shvi\natives\1794606036.json"
    'ow.ini'     = "$PSScriptRoot\ownwave.ini.default"
    'ow.cover'   = "$PSScriptRoot\ownwave_portada.jpg"
    'ow.icon'    = "$PSScriptRoot\ownwave_icon.png"
}
$args = @('/nologo', '/codepage:65001', '/target:winexe', '/optimize+', '/platform:anycpu', "/out:$Out", "/win32icon:$PSScriptRoot\ownwave.ico",
          '/r:System.dll', '/r:System.Core.dll', '/r:System.Drawing.dll', '/r:System.Windows.Forms.dll', '/r:Microsoft.VisualBasic.dll')
if ($Test) { $args += "/define:OWTEST" }
foreach ($k in $res.Keys) {
    if (-not (Test-Path $res[$k])) { throw "Falta $($res[$k])" }
    $args += "/resource:$($res[$k]),$k"
}
$args += "$PSScriptRoot\OwnWaveSetup.cs"
$args += "$PSScriptRoot\Controls.cs"
$args += "$PSScriptRoot\Updater.cs"
& $csc @args
if ($LASTEXITCODE -ne 0) { throw "csc fallo ($LASTEXITCODE)" }
Get-Item $Out | Select-Object Name, Length, LastWriteTime
