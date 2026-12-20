# Gera a arte do instalador (PNG) com o mesmo escudo dos ícones (tools\icons\Shield.ps1).
#   wizard-<l>x<a>.png   imagem lateral das telas de boas-vindas e de conclusão (proporção 164:314)
#   small-<l>.png        escudo no canto superior direito das outras telas (quadrado, fundo transparente)
#   splash.png           tela de abertura, com a versão
# Um arquivo por escala de DPI (tamanhos da ajuda do Inno Setup 7, 100% a 250%): o Setup escolhe o melhor.
# Uso: powershell -ExecutionPolicy Bypass -File installer\make-art.ps1 -Version 0.0.1 [-OutDir <pasta>]
param(
    [Parameter(Mandatory)][string]$Version,
    [string]$OutDir = ''
)
$ErrorActionPreference = 'Stop'
# (no PowerShell 5.1, $PSScriptRoot ainda está vazio nos valores padrão do param)
if (-not $OutDir) { $OutDir = Join-Path (Split-Path $PSScriptRoot -Parent) 'bin\installer\art' }
. (Join-Path (Split-Path $PSScriptRoot -Parent) 'tools\icons\Shield.ps1')
New-Item -ItemType Directory -Force $OutDir | Out-Null

# Cores da AtfwUI (escudo azul).
$blueTop = '#1E6FE0'; $blueBottom = '#082F70'; $blueDeep = '#051E4A'

function New-Canvas([int]$w, [int]$h) {
    $bmp = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'HighQuality'
    $g.InterpolationMode = 'HighQualityBicubic'
    $g.TextRenderingHint = 'AntiAliasGridFit'
    return $bmp, $g
}

# Fundo: degradê azul com um muro de tijolos bem discreto (o "firewall").
function Fill-Background($g, [int]$w, [int]$h, [float]$brickH) {
    $rect = New-Object System.Drawing.RectangleF 0, 0, $w, $h
    $grad = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, (Color $blueTop), (Color $blueDeep), 75
    $g.FillRectangle($grad, $rect)
    $grad.Dispose()
    $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(22, 255, 255, 255)), ([float][math]::Max(1, $brickH * 0.08))
    $brickW = $brickH * 2.2
    $row = 0
    for ($y = 0.0; $y -lt $h; $y += $brickH) {
        $g.DrawLine($pen, 0, [float]$y, [float]$w, [float]$y)
        $offset = if ($row % 2) { $brickW / 2 } else { 0 }
        for ($x = -$offset; $x -lt $w; $x += $brickW) {
            $g.DrawLine($pen, [float]$x, [float]$y, [float]$x, [float]($y + $brickH))
        }
        $row++
    }
    $pen.Dispose()
}

# Escudo "invertido" para o fundo azul: branco com o muro azul, e uma sombra suave.
function Draw-HeroShield($g, [float]$x, [float]$y, [float]$s) {
    $state = $g.Save()
    $g.TranslateTransform($x + $s * 0.03, $y + $s * 0.05)
    $shadowPath = New-Shield $s
    $shadow = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(70, 0, 0, 0))
    $g.FillPath($shadow, $shadowPath)
    $g.Restore($state)

    $state = $g.Save()
    $g.TranslateTransform($x, $y)
    $shield = New-Shield $s
    $rect = New-Object System.Drawing.RectangleF 0, 0, $s, $s
    $fill = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, ([System.Drawing.Color]::White), (Color '#D6E4FA'), 90
    $g.FillPath($fill, $shield)
    $blue = New-Object System.Drawing.SolidBrush (Color '#0B4AA8')
    Draw-Bricks $g $s $blue
    $g.Restore($state)
    $shadow.Dispose(); $fill.Dispose(); $blue.Dispose(); $shield.Dispose(); $shadowPath.Dispose()
}

function Draw-Text($g, [string]$text, [string]$family, [float]$px, [System.Drawing.FontStyle]$style,
                   [System.Drawing.Color]$color, [System.Drawing.RectangleF]$box, [string]$align = 'Center') {
    $font = New-Object System.Drawing.Font $family, $px, $style, ([System.Drawing.GraphicsUnit]::Pixel)
    $brush = New-Object System.Drawing.SolidBrush $color
    $fmt = New-Object System.Drawing.StringFormat
    $fmt.Alignment = $align
    $fmt.LineAlignment = 'Near'
    $g.DrawString($text, $font, $brush, $box, $fmt)
    $font.Dispose(); $brush.Dispose(); $fmt.Dispose()
}

$white = [System.Drawing.Color]::White
$soft = [System.Drawing.Color]::FromArgb(205, 255, 255, 255)
$faint = [System.Drawing.Color]::FromArgb(150, 255, 255, 255)

# --- Imagem lateral (boas-vindas e conclusão) ---------------------------------------------------
$wizardSizes = @(@(202, 386), @(269, 515), @(336, 643), @(403, 772), @(430, 824), @(498, 953), @(534, 1022))
foreach ($size in $wizardSizes) {
    $w = $size[0]; $h = $size[1]
    $bmp, $g = New-Canvas $w $h
    Fill-Background $g $w $h ($h * 0.032)
    $s = $w * 0.58
    Draw-HeroShield $g (($w - $s) / 2) ($h * 0.20) $s
    Draw-Text $g 'atfw' 'Segoe UI Semibold' ($w * 0.20) 'Regular' $white `
        (New-Object System.Drawing.RectangleF 0, ($h * 0.20 + $s * 1.06), $w, ($w * 0.3))
    Draw-Text $g 'Another Tiny Firewall' 'Segoe UI' ($w * 0.075) 'Regular' $soft `
        (New-Object System.Drawing.RectangleF 0, ($h * 0.20 + $s * 1.06 + $w * 0.27), $w, ($w * 0.15))
    $g.Dispose()
    $bmp.Save((Join-Path $OutDir "wizard-$($w)x$($h).png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

# --- Imagem pequena (canto superior direito): o ícone da AtfwUI ---------------------------------
foreach ($s in 58, 77, 97, 116, 124, 143, 159) {
    $bmp = Render 'bricks' $s '#3D8BFD' '#0B4AA8' '#08377D'
    $bmp.Save((Join-Path $OutDir "small-$s.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

# --- Splash (o dobro de 480x270, reduzido pelo Setup conforme o DPI) --------------------------
$w = 960; $h = 540
$bmp, $g = New-Canvas $w $h
Fill-Background $g $w $h 34
$s = 300
Draw-HeroShield $g 90 105 $s
$left = 90 + $s + 60
Draw-Text $g 'atfw' 'Segoe UI Semibold' 112 'Regular' $white (New-Object System.Drawing.RectangleF $left, 120, ($w - $left - 40), 150) 'Near'
Draw-Text $g 'Another Tiny Firewall' 'Segoe UI' 40 'Regular' $soft (New-Object System.Drawing.RectangleF ($left + 6), 262, ($w - $left - 40), 60) 'Near'
Draw-Text $g "v$Version" 'Segoe UI' 30 'Regular' $faint (New-Object System.Drawing.RectangleF ($left + 6), 322, ($w - $left - 40), 50) 'Near'
Draw-Text $g 'Copyright (C) 2026 Roberto Chostakovis  ·  GNU GPL v3' 'Segoe UI' 22 'Regular' $faint `
    (New-Object System.Drawing.RectangleF 0, ($h - 56), $w, 40)
$g.Dispose()
$bmp.Save((Join-Path $OutDir 'splash.png'), [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()

Get-ChildItem $OutDir -Filter *.png | Select-Object -ExpandProperty Name
