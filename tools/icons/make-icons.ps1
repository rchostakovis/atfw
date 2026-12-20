# Gera os ícones do atfw (assets\icons\*.ico) com o GDI+ do Windows, sem dependências.
# Família: o mesmo escudo, uma cor e um símbolo por executável.
#   AtfwUI.ico       escudo azul com um muro de tijolos (a interface)
#   AtfwUI-off.ico   o mesmo em cinza (bandeja sem conexão com o serviço)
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

function Color([string]$hex) { [System.Drawing.ColorTranslator]::FromHtml($hex) }

# Escudo num quadrado de lado $s (coordenadas de 0 a 1).
function New-Shield([float]$s) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $pt = { param($x, $y) New-Object System.Drawing.PointF ([float]($x * $s)), ([float]($y * $s)) }
    $p.AddBezier((& $pt 0.10 0.17), (& $pt 0.30 0.15), (& $pt 0.42 0.10), (& $pt 0.50 0.04))
    $p.AddBezier((& $pt 0.50 0.04), (& $pt 0.58 0.10), (& $pt 0.70 0.15), (& $pt 0.90 0.17))
    $p.AddLine((& $pt 0.90 0.17), (& $pt 0.90 0.47))
    $p.AddBezier((& $pt 0.90 0.47), (& $pt 0.90 0.72), (& $pt 0.70 0.87), (& $pt 0.50 0.97))
    $p.AddBezier((& $pt 0.50 0.97), (& $pt 0.30 0.87), (& $pt 0.10 0.72), (& $pt 0.10 0.47))
    $p.CloseFigure()
    return $p
}

function Draw-Bricks($g, [float]$s, $brush) {
    # Muro: 2 fileiras nos tamanhos pequenos, 3 nos grandes; fileira do meio deslocada.
    $rows = if ($s -le 24) { 2 } else { 3 }
    $x0 = [math]::Round($s * 0.25); $x1 = [math]::Round($s * 0.75)
    $y0 = [math]::Round($s * 0.29); $y1 = [math]::Round($s * 0.69)
    $gap = [math]::Max(1, [math]::Round($s * 0.035))
    $h = [math]::Floor(($y1 - $y0 - $gap * ($rows - 1)) / $rows)
    $w = $x1 - $x0
    for ($r = 0; $r -lt $rows; $r++) {
        $y = $y0 + $r * ($h + $gap)
        # Tijolos como pares (início, fim), relativos a x0.
        if ($r % 2 -eq 0) {
            $half = [math]::Round(($w - $gap) / 2)
            $bricks = @(@(0, $half), @(($half + $gap), $w))                      # 2 inteiros
        } else {
            $q = [math]::Round(($w - 2 * $gap) / 4)
            $bricks = @(@(0, $q), @(($q + $gap), ($w - $q - $gap)), @(($w - $q), $w))  # meio, inteiro, meio
        }
        foreach ($brick in $bricks) {
            $a = $x0 + $brick[0]
            $g.FillRectangle($brush, [float]$a, [float]$y, [float]($brick[1] - $brick[0]), [float]$h)
        }
    }
}

function Draw-Prompt($g, [float]$s, $color) {
    $w = [float][math]::Max(1.6, $s * 0.085)
    $pen = New-Object System.Drawing.Pen $color, $w
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'; $pen.LineJoin = 'Round'
    $pts = [System.Drawing.PointF[]]@(
        (New-Object System.Drawing.PointF ($s * 0.28), ($s * 0.31)),
        (New-Object System.Drawing.PointF ($s * 0.45), ($s * 0.46)),
        (New-Object System.Drawing.PointF ($s * 0.28), ($s * 0.61)))
    $g.DrawLines($pen, $pts)
    $g.DrawLine($pen, [float]($s * 0.52), [float]($s * 0.62), [float]($s * 0.72), [float]($s * 0.62))
    $pen.Dispose()
}

function Draw-Gear($g, [float]$s, $brush, $holeBrush) {
    $cx = $s * 0.50; $cy = $s * 0.48
    $ro = $s * 0.245; $ri = $s * 0.185; $teeth = 8
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $pts = New-Object System.Collections.Generic.List[System.Drawing.PointF]
    for ($i = 0; $i -lt $teeth; $i++) {
        $base = 2 * [math]::PI * $i / $teeth
        $step = 2 * [math]::PI / $teeth
        foreach ($k in @(@(-0.30, $ri), @(-0.17, $ro), @(0.17, $ro), @(0.30, $ri))) {
            $ang = $base + $k[0] * $step
            $pts.Add((New-Object System.Drawing.PointF ([float]($cx + $k[1] * [math]::Cos($ang))), ([float]($cy + $k[1] * [math]::Sin($ang)))))
        }
    }
    $p.AddPolygon($pts.ToArray())
    $g.FillPath($brush, $p)
    $hr = $s * 0.085
    $g.FillEllipse($holeBrush, [float]($cx - $hr), [float]($cy - $hr), [float](2 * $hr), [float](2 * $hr))
    $p.Dispose()
}

function Render([string]$kind, [int]$s, [string]$top, [string]$bottom, [string]$edge) {
    $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.Color]::Transparent)

    $shield = New-Shield $s
    $rect = New-Object System.Drawing.RectangleF 0, 0, $s, $s
    $fill = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, (Color $top), (Color $bottom), 90
    $g.FillPath($fill, $shield)
    $pen = New-Object System.Drawing.Pen (Color $edge), ([float][math]::Max(1, $s * 0.035))
    $g.DrawPath($pen, $shield)

    $white = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::White)
    switch ($kind) {
        'bricks' { Draw-Bricks $g $s $white }
        'prompt' { Draw-Prompt $g $s ([System.Drawing.Color]::White) }
        'gear'   { Draw-Gear $g $s $white (New-Object System.Drawing.SolidBrush (Color $bottom)) }
    }
    $g.Dispose(); $fill.Dispose(); $pen.Dispose(); $shield.Dispose()
    return $bmp
}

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
