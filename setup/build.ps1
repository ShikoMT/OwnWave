# Compila "OwnWave Setup.exe" con el compilador de C# que trae Windows (.NET Framework 4).
# Los binarios del mod y ScriptHook VI van al lado en la carpeta "archivos\" (sin embeber PEs en el .exe).
param([string]$Out = (Join-Path $PSScriptRoot "OwnWave Setup.exe"), [switch]$Test)  # -Test: version de pruebas (capturas, --test), no se publica
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$shviBase = if (Test-Path "$root\scripthook-vi") { $root } else { Join-Path (Split-Path (Split-Path $root -Parent) -Parent) 'Radio GTA VI' }
$asiPath = if (Test-Path "$shviBase\scripthook-vi\build\shvi\plugins\ownwave2.asi") { "$shviBase\scripthook-vi\build\shvi\plugins\ownwave2.asi" } else { "$shviBase\scripthook-vi\build\shvi\plugins\ownwave.asi" }
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"

# Recursos livianos embebidos (solo ini, portada e icono; cero binarios PE embebidos).
$res = @{
    'ow.ini'   = "$PSScriptRoot\ownwave.ini.default"
    'ow.cover' = "$PSScriptRoot\ownwave_portada.jpg"
    'ow.icon'  = "$PSScriptRoot\ownwave_icon.png"
}

# Binarios externos que van en "archivos\" junto al Setup.
$payload = @{
    'ownwave.asi'        = $asiPath
    'ownwave_salida.exe' = "$shviBase\scripthook-vi\build\Release\ownwave_salida.exe"
    'shvi_core.dll'      = "$shviBase\dist\game\shvi\shvi_core.dll"
    'hid.dll'            = "$shviBase\scripthook-vi\build\proxies\hid\Release\hid.dll"
    'xinput1_4.dll'      = "$shviBase\dist\proxies\xinput1_4\xinput1_4.dll"
    '1794606036.json'    = "$shviBase\dist\game\shvi\natives\1794606036.json"
}

$args = @('/nologo', '/codepage:65001', '/target:winexe', '/optimize+', '/platform:x64',
          "/win32manifest:$PSScriptRoot\app.manifest", "/out:$Out", "/win32icon:$PSScriptRoot\ownwave.ico",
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

# Copiar carpeta archivos\ junto al ejecutable generado.
$outDir = Split-Path $Out -Parent
$archivosDir = Join-Path $outDir 'archivos'
New-Item -ItemType Directory -Force -Path $archivosDir | Out-Null
foreach ($k in $payload.Keys) {
    if (-not (Test-Path $payload[$k])) { throw "Falta $($payload[$k])" }
    Copy-Item $payload[$k] (Join-Path $archivosDir $k) -Force
}

Get-Item $Out | Select-Object Name, Length, LastWriteTime
