# Gera o manual do usuário em HTML (um arquivo por idioma, sem dependências externas) a partir de
# docs\manual\<idioma>.md. O HTML é instalado junto com o programa: funciona sem internet, o que
# importa num firewall que começa bloqueando tudo.
#   powershell -ExecutionPolicy Bypass -File tools\manual\build-manual.ps1 -Version 0.0.1 [-OutDir <pasta>]
# Saída: manual.en.html, manual.pt-BR.html, manual.es.html (padrão: bin\manual).
#
# Converte só o Markdown que o manual usa: títulos (#, ##, ###), parágrafos, listas (- e 1.,
# com um nível de aninhamento), tabelas, blocos de código (```), citações (> **Atenção:** vira um
# aviso), `código`, **negrito**, [links](url) e <https://...>. Âncoras como as do GitHub.
param(
    [Parameter(Mandatory)][string]$Version,
    [string]$OutDir = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $OutDir) { $OutDir = Join-Path $root 'bin\manual' }
New-Item -ItemType Directory -Force $OutDir | Out-Null
. (Join-Path $root 'tools\icons\Shield.ps1')

$languages = @(
    @{ Code = 'en';    Name = 'English';            Title = 'User guide';         Warn = 'Warning'; Tip = 'Tip';     Toc = 'Contents' },
    @{ Code = 'pt-BR'; Name = 'Português (Brasil)'; Title = 'Manual do usuário';  Warn = 'Atenção'; Tip = 'Dica';    Toc = 'Conteúdo' },
    @{ Code = 'es';    Name = 'Español';            Title = 'Manual del usuario'; Warn = 'Atención'; Tip = 'Consejo'; Toc = 'Contenido' }
)

# Logotipo: o escudo da AtfwUI, embutido como PNG.
$logoBmp = Render 'bricks' 128 '#3D8BFD' '#0B4AA8' '#08377D'
$ms = New-Object System.IO.MemoryStream
$logoBmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
$logo = 'data:image/png;base64,' + [Convert]::ToBase64String($ms.ToArray())
$logoBmp.Dispose()

function Escape([string]$s) { $s.Replace('&', '&amp;').Replace('<', '&lt;').Replace('>', '&gt;').Replace('"', '&quot;') }

# Âncora como a do GitHub: minúsculas; tira o que não é letra, dígito, espaço, - ou _; espaço vira -.
function Slug([string]$text) {
    $t = $text.ToLowerInvariant() -replace '[`*]', ''
    $t = [regex]::Replace($t, '[^\p{L}\p{Nd}\s_-]', '')
    return ($t.Trim() -replace '\s', '-')
}

function Inline([string]$s) {
    # Código primeiro (nada dentro dele é interpretado).
    $codes = New-Object System.Collections.Generic.List[string]
    $nul = [string][char]0
    $s = [regex]::Replace($s, '`([^`]+)`', { param($m) $codes.Add($m.Groups[1].Value); $nul + ($codes.Count - 1) + $nul })
    $s = Escape $s
    $s = [regex]::Replace($s, '&lt;(https?://[^&\s]+)&gt;', '<a href="$1">$1</a>')
    $s = [regex]::Replace($s, '\[([^\]]+)\]\(([^)\s]+)\)', '<a href="$2">$1</a>')
    $s = [regex]::Replace($s, '\*\*(.+?)\*\*', '<strong>$1</strong>')
    $s = [regex]::Replace($s, $nul + '(\d+)' + $nul, { param($m) '<code>' + (Escape $codes[[int]$m.Groups[1].Value]) + '</code>' })
    return $s
}

function Convert-Markdown([string[]]$lines, $lang) {
    $html = New-Object System.Text.StringBuilder
    $toc = New-Object System.Collections.Generic.List[object]
    $title = ''
    $i = 0
    $n = $lines.Count
    $isList = { param($l) $l -match '^\s*(-|\d+\.)\s' }
    while ($i -lt $n) {
        $line = $lines[$i]
        if ($line -match '^\s*$') { $i++; continue }

        if ($line -match '^```') {
            $code = @(); $i++
            while ($i -lt $n -and $lines[$i] -notmatch '^```') { $code += $lines[$i]; $i++ }
            $i++
            [void]$html.Append('<pre><code>' + (Escape ($code -join "`n")) + "</code></pre>`n")
            continue
        }
        if ($line -match '^(#{1,3})\s+(.*)$') {
            $level = $Matches[1].Length; $text = $Matches[2]
            if ($level -eq 1) { $title = $text; $i++; continue }
            $id = Slug $text
            if ($level -eq 2) { $toc.Add(@{ Id = $id; Text = $text }) }
            [void]$html.Append("<h$level id=""$id"">$(Inline $text)</h$level>`n")
            $i++; continue
        }
        if ($line -match '^\|') {
            $rows = @()
            while ($i -lt $n -and $lines[$i] -match '^\|') { $rows += $lines[$i]; $i++ }
            $cells = { param($r) ($r.Trim().Trim('|') -split '(?<!\\)\|') | ForEach-Object { $_.Trim() } }
            [void]$html.Append("<table>`n<thead><tr>")
            foreach ($c in (& $cells $rows[0])) { [void]$html.Append("<th>$(Inline $c)</th>") }
            [void]$html.Append("</tr></thead>`n<tbody>`n")
            foreach ($r in $rows[2..($rows.Count - 1)]) {
                [void]$html.Append('<tr>')
                foreach ($c in (& $cells $r)) { [void]$html.Append("<td>$(Inline $c)</td>") }
                [void]$html.Append("</tr>`n")
            }
            [void]$html.Append("</tbody>`n</table>`n")
            continue
        }
        if ($line -match '^>\s?') {
            $text = @()
            while ($i -lt $n -and $lines[$i] -match '^>\s?(.*)$') { $text += $Matches[1]; $i++ }
            $body = ($text -join ' ').Trim()
            $kind = 'note'
            if ($body -match "^\*\*($($lang.Warn)):\*\*") { $kind = 'warn' }
            elseif ($body -match "^\*\*($($lang.Tip)):\*\*") { $kind = 'tip' }
            [void]$html.Append("<div class=""callout $kind""><p>$(Inline $body)</p></div>`n")
            continue
        }
        if (& $isList $line) {
            $ordered = $line -match '^\d+\.'
            $tag = if ($ordered) { 'ol' } else { 'ul' }
            [void]$html.Append("<$tag>`n")
            $open = $false; $inner = $false
            while ($i -lt $n -and ($lines[$i] -match '^\s*$' -eq $false) -and
                   ((& $isList $lines[$i]) -or $lines[$i] -match '^\s{2,}\S')) {
                $l = $lines[$i]
                if ($l -match '^(\-|\d+\.)\s+(.*)$') {
                    if ($inner) { [void]$html.Append("</ul>"); $inner = $false }
                    if ($open) { [void]$html.Append("</li>`n") }
                    [void]$html.Append("<li>$(Inline $Matches[2])"); $open = $true
                } elseif ($l -match '^\s+-\s+(.*)$') {
                    if (-not $inner) { [void]$html.Append("<ul>"); $inner = $true }
                    [void]$html.Append("<li>$(Inline $Matches[1])</li>")
                } else {
                    [void]$html.Append(' ' + (Inline $l.Trim()))   # continuação do item
                }
                $i++
            }
            if ($inner) { [void]$html.Append("</ul>") }
            if ($open) { [void]$html.Append("</li>`n") }
            [void]$html.Append("</$tag>`n")
            continue
        }
        # Parágrafo: linhas seguidas até uma linha vazia ou outro bloco.
        $para = @()
        while ($i -lt $n -and $lines[$i] -notmatch '^\s*$' -and $lines[$i] -notmatch '^(#|\||>|```)' -and
               -not (& $isList $lines[$i])) { $para += $lines[$i].Trim(); $i++ }
        [void]$html.Append("<p>$(Inline ($para -join ' '))</p>`n")
    }
    return @{ Title = $title; Body = $html.ToString(); Toc = $toc }
}

$css = @'
:root { color-scheme: light dark; --fg: #1f2328; --muted: #59636e; --bg: #ffffff; --panel: #f6f8fa;
  --border: #d1d9e0; --accent: #0b4aa8; --accent-soft: #e8f0fd; --warn: #9a6700; --warn-bg: #fff8c5;
  --code-bg: #eff2f5; }
@media (prefers-color-scheme: dark) { :root { --fg: #e6edf3; --muted: #9198a1; --bg: #0d1117; --panel: #151b23;
  --border: #3d444d; --accent: #6ea8ff; --accent-soft: #10223f; --warn: #e3b341; --warn-bg: #2b2111;
  --code-bg: #1f2630; } }
* { box-sizing: border-box; }
body { margin: 0; font: 16px/1.6 "Segoe UI", system-ui, sans-serif; color: var(--fg); background: var(--bg); }
header { display: flex; align-items: center; gap: 16px; padding: 20px 32px; color: #fff;
  background: linear-gradient(100deg, #1e6fe0, #051e4a); }
header img { width: 56px; height: 56px; }
header .name { font-size: 26px; font-weight: 600; line-height: 1.1; }
header .sub { opacity: .85; font-size: 15px; }
header nav { margin-left: auto; font-size: 14px; }
header nav a { color: #fff; opacity: .8; margin-left: 14px; text-decoration: none; }
header nav a.current { opacity: 1; font-weight: 600; border-bottom: 2px solid #fff; }
.layout { display: flex; max-width: 1180px; margin: 0 auto; }
aside { flex: 0 0 260px; padding: 24px 16px 24px 32px; position: sticky; top: 0; align-self: flex-start;
  max-height: 100vh; overflow-y: auto; font-size: 14px; }
aside .toc-title { font-weight: 600; text-transform: uppercase; font-size: 12px; letter-spacing: .06em;
  color: var(--muted); margin-bottom: 8px; }
aside a { display: block; padding: 4px 10px; border-radius: 6px; color: var(--fg); text-decoration: none; }
aside a:hover { background: var(--accent-soft); color: var(--accent); }
main { flex: 1; min-width: 0; padding: 8px 32px 64px; }
h2 { margin-top: 2.2em; padding-bottom: .3em; border-bottom: 1px solid var(--border); font-weight: 600; }
h3 { margin-top: 1.6em; font-weight: 600; }
a { color: var(--accent); }
code { font-family: "Cascadia Mono", Consolas, monospace; font-size: .88em; background: var(--code-bg);
  padding: .15em .4em; border-radius: 4px; }
pre { background: var(--code-bg); padding: 14px 16px; border-radius: 8px; overflow-x: auto; }
pre code { background: none; padding: 0; font-size: .9em; }
table { border-collapse: collapse; width: 100%; margin: 1em 0; font-size: 15px; }
th, td { border: 1px solid var(--border); padding: 8px 12px; text-align: left; vertical-align: top; }
th { background: var(--panel); font-weight: 600; }
.callout { border-left: 4px solid var(--accent); background: var(--accent-soft); padding: 4px 16px;
  border-radius: 0 8px 8px 0; margin: 1.2em 0; }
.callout.warn { border-color: var(--warn); background: var(--warn-bg); }
footer { border-top: 1px solid var(--border); color: var(--muted); font-size: 13px; padding: 16px 32px;
  text-align: center; }
@media (max-width: 860px) { .layout { display: block; } aside { position: static; max-height: none;
  padding: 16px 24px 0; } main { padding: 8px 24px 48px; } header nav { display: none; } }
@media print { aside, header nav { display: none; } header { color: #000; background: none; }
  .layout { display: block; } }
'@

foreach ($lang in $languages) {
    $src = Join-Path $root "docs\manual\$($lang.Code).md"
    $doc = Convert-Markdown ([IO.File]::ReadAllLines($src, [Text.Encoding]::UTF8)) $lang
    $nav = ($languages | ForEach-Object {
        $cls = if ($_.Code -eq $lang.Code) { ' class="current"' } else { '' }
        "<a href=""manual.$($_.Code).html""$cls>$($_.Name)</a>"
    }) -join ''
    $tocHtml = ($doc.Toc | ForEach-Object { "<a href=""#$($_.Id)"">$(Inline $_.Text)</a>" }) -join "`n"
    $page = @"
<!DOCTYPE html>
<html lang="$($lang.Code)">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>$(Escape $doc.Title) - Another Tiny Firewall</title>
<style>
$css
</style>
</head>
<body>
<header>
<img src="$logo" alt="">
<div><div class="name">Another Tiny Firewall</div><div class="sub">$(Escape $doc.Title) &middot; v$Version</div></div>
<nav>$nav</nav>
</header>
<div class="layout">
<aside><div class="toc-title">$($lang.Toc)</div>
$tocHtml
</aside>
<main>
$($doc.Body)
</main>
</div>
<footer>Another Tiny Firewall v$Version &middot; Copyright &copy; 2026 Roberto Chostakovis &middot; GNU GPL v3</footer>
</body>
</html>
"@
    # Links internos quebrados (por exemplo, numa tradução) param a geração.
    $ids = [regex]::Matches($page, ' id="([^"]+)"') | ForEach-Object { $_.Groups[1].Value }
    $broken = [regex]::Matches($page, 'href="#([^"]+)"') | ForEach-Object { $_.Groups[1].Value } |
        Where-Object { $ids -notcontains $_ } | Sort-Object -Unique
    if ($broken) { throw "docs\manual\$($lang.Code).md: links para títulos que não existem: $($broken -join ', ')" }
    $out = Join-Path $OutDir "manual.$($lang.Code).html"
    [IO.File]::WriteAllText($out, $page, (New-Object System.Text.UTF8Encoding($false)))
    Write-Output (Split-Path $out -Leaf)
}
