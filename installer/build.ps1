# Gera o instalador: compila em Release x64, roda os testes, publica a AtfwUI, gera a arte
# (installer\make-art.ps1) e o manual (tools\manual\build-manual.ps1) e roda o Inno Setup 7.
#   powershell -ExecutionPolicy Bypass -File installer\build.ps1
# Saída: bin\installer\atfw-setup-<versão>.exe
# -OnlyInstaller: usa os executáveis que já estão em bin\x64\Release (os assinados, no GitHub Actions).
param([switch]$OnlyInstaller)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root

function Invoke-Step([string]$name, [scriptblock]$block) {
    Write-Host "== $name" -ForegroundColor Cyan
    & $block
    if ($LASTEXITCODE -ne 0) { throw "$name falhou (código $LASTEXITCODE)" }
}

$iscc = @("$env:ProgramFiles\Inno Setup 7\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'ISCC.exe não encontrado (Inno Setup 7).' }

if (-not $OnlyInstaller) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' |
        Select-Object -First 1
    if (-not $msbuild) { throw 'MSBuild não encontrado (Visual Studio 2026).' }

    Invoke-Step 'Compila (Release x64)' {
        & $msbuild Firewall.slnx -restore -m -nologo -v:minimal -p:Configuration=Release -p:Platform=x64
    }
    Invoke-Step 'Testes' { & .\bin\x64\Release\AtfwTests.exe }
    Invoke-Step 'Publica a AtfwUI (autocontida)' {
        dotnet publish AtfwUI/AtfwUI.csproj -c Release -p:Platform=x64 -r win-x64 --self-contained true `
            -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true `
            -p:EnableCompressionInSingleFile=true -o bin\x64\Release\AtfwUI-publish -nologo -v:minimal
    }
}
$version = [regex]::Match((Get-Content -Raw AtfwCommon\include\fwcommon\VersionInfo.h),
                           'ATFW_VERSION_STR\s+"([^"]+)"').Groups[1].Value
Invoke-Step "Arte do instalador (v$version)" {
    powershell -NoProfile -ExecutionPolicy Bypass -File installer\make-art.ps1 -Version $version | Out-Null
}
Invoke-Step 'Manual do usuário (HTML)' {
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\manual\build-manual.ps1 -Version $version | Out-Null
}
Invoke-Step 'Instalador (Inno Setup)' { & $iscc /Qp installer\atfw.iss }

Get-ChildItem bin\installer\*.exe | ForEach-Object {
    '{0}  {1}' -f (Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower(), $_.Name
}
