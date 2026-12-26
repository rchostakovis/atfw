# Gera os ícones do atfw (assets\icons\*.ico) com o GDI+ do Windows, sem dependências.
# Família: o mesmo escudo, uma cor e um símbolo por executável.
#   AtfwUI.ico       escudo azul com um muro de tijolos (a interface)
#   AtfwUI-off.ico   o mesmo em cinza (bandeja sem conexão com o serviço)
#   AtfwUI-locked.ico o mesmo em vermelho (bandeja com o bloqueio total ligado)
#   AtfwUI-open.ico   o mesmo em laranja (bandeja com tudo liberado)
#   atfw.ico         escudo grafite com ">_" (linha de comando)
#   AtfwService.ico  escudo verde-azulado com uma engrenagem (serviço)
# Uso: powershell -ExecutionPolicy Bypass -File tools\icons\make-icons.ps1 [-Preview <png>]

param([string]$Preview = '')

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$outDir = Join-Path $root 'assets\icons'
New-Item -ItemType Directory -Force $outDir | Out-Null

$sizes = 16, 20, 24, 32, 40, 48, 64, 256

. (Join-Path $PSScriptRoot 'Shield.ps1')

# ICO com as imagens em PNG (aceito pelo Windows Vista em diante e pelo rc.exe).
function Write-Ico([string]$path, $bitmaps) {
    $pngs = foreach ($b in $bitmaps) {
        $ms = New-Object System.IO.MemoryStream
        $b.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        , $ms.ToArray()
    }
    $fs = [System.IO.File]::Create($path)
    $w = New-Object System.IO.BinaryWriter $fs
    $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$bitmaps.Count)
    $offset = 6 + 16 * $bitmaps.Count
    for ($i = 0; $i -lt $bitmaps.Count; $i++) {
        $side = $bitmaps[$i].Width
        $dim = if ($side -ge 256) { 0 } else { $side }
        $w.Write([byte]$dim); $w.Write([byte]$dim); $w.Write([byte]0); $w.Write([byte]0)
        $w.Write([uint16]1); $w.Write([uint16]32)
        $w.Write([uint32]$pngs[$i].Length); $w.Write([uint32]$offset)
        $offset += $pngs[$i].Length
    }
    foreach ($png in $pngs) { $w.Write([byte[]]$png) }
    $w.Close()
}

$icons = @(
    @{ Name = 'AtfwUI';      Kind = 'bricks'; Top = '#3D8BFD'; Bottom = '#0B4AA8'; Edge = '#08377D' },
    @{ Name = 'AtfwUI-off';  Kind = 'bricks'; Top = '#A7ADB4'; Bottom = '#5F666D'; Edge = '#454B51' },
    @{ Name = 'AtfwUI-locked'; Kind = 'bricks'; Top = '#F0524F'; Bottom = '#A31515'; Edge = '#6E0D0D' },
    @{ Name = 'AtfwUI-open'; Kind = 'bricks'; Top = '#FFB03A'; Bottom = '#C75B00'; Edge = '#8A3F00' },
    @{ Name = 'atfw';        Kind = 'prompt'; Top = '#5B6B75'; Bottom = '#263238'; Edge = '#161E22' },
    @{ Name = 'AtfwService'; Kind = 'gear';   Top = '#26A69A'; Bottom = '#00695C'; Edge = '#004D40' }
)

$previewRows = @()
foreach ($icon in $icons) {
    $bitmaps = foreach ($s in $sizes) { Render $icon.Kind $s $icon.Top $icon.Bottom $icon.Edge }
    Write-Ico (Join-Path $outDir "$($icon.Name).ico") $bitmaps
    $previewRows += , $bitmaps
    Write-Output "$($icon.Name).ico"
}

if ($Preview) {
    # Folha de conferência: cada ícone numa linha, nos tamanhos reais e o de 256 reduzido a 128.
    $W = 1000; $H = 150 * $icons.Count
    $sheet = New-Object System.Drawing.Bitmap $W, $H
    $g = [System.Drawing.Graphics]::FromImage($sheet)
    $g.Clear([System.Drawing.Color]::FromArgb(240, 240, 240))
    for ($r = 0; $r -lt $previewRows.Count; $r++) {
        $x = 10
        foreach ($b in $previewRows[$r]) {
            $side = [math]::Min($b.Width, 128)
            $g.DrawImage($b, $x, 10 + 150 * $r, $side, $side)
            $x += $side + 16
        }
    }
    $g.Dispose()
    $sheet.Save($Preview, [System.Drawing.Imaging.ImageFormat]::Png)
}
