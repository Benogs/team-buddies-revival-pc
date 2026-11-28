# Draws the README's pictures (docs\images\*.svg): the banner, the download buttons and the feature tiles.
# Everything is this project's own drawing (the crate of tools\make_icon.ps1), nothing comes from the game.
# Letters are turned into outlines of the launcher's Roboto (launcher\linux\fonts, SIL OFL 1.1), because an SVG shown
# as a picture cannot load fonts.
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$out = Join-Path $root "docs\images"
New-Item -ItemType Directory -Force $out | Out-Null
$inv = [Globalization.CultureInfo]::InvariantCulture
$utf8 = New-Object Text.UTF8Encoding $false

$fonts = New-Object Drawing.Text.PrivateFontCollection
"Black", "Regular", "SemiBold" | ForEach-Object { $fonts.AddFontFile((Join-Path $root "launcher\linux\fonts\Roboto-$_.ttf")) }
function Get-Family([string]$name) { $fonts.Families | Where-Object { $_.Name -eq $name } }

function Format-Num([double]$v) { [Math]::Round($v, 2).ToString("0.##", $inv) }

# Text as an SVG path: baseline at y, starting (or ending, or centred) at x. Returns @{ d; w }.
function Get-TextPath([string]$text, [string]$family, [double]$size, [double]$x, [double]$y, [string]$anchor = "start") {
    $f = Get-Family $family
    $gp = New-Object Drawing.Drawing2D.GraphicsPath
    $fmt = New-Object Drawing.StringFormat ([Drawing.StringFormat]::GenericTypographic)
    # drawn at 1000 units for precision, scaled afterwards
    $gp.AddString($text, $f, 0, 1000, (New-Object Drawing.PointF 0, 0), $fmt)
    $ascent = 1000.0 * $f.GetCellAscent(0) / $f.GetEmHeight(0)
    $b = $gp.GetBounds()
    $k = $size / 1000.0
    $w = $b.Width * $k
    $x0 = $x - $b.Left * $k
    if ($anchor -eq "end") { $x0 -= $w } elseif ($anchor -eq "middle") { $x0 -= $w / 2 }
    $sb = New-Object Text.StringBuilder
    $pts = $gp.PathPoints; $types = $gp.PathTypes
    $i = 0
    while ($i -lt $pts.Length) {
        $t = $types[$i] -band 7
        $n = if ($t -eq 3) { 3 } else { 1 }
        $cmd = switch ($t) { 0 { "M" } 1 { "L" } 3 { "C" } }
        [void]$sb.Append($cmd)
        for ($j = 0; $j -lt $n; $j++) {
            if ($j) { [void]$sb.Append(" ") }
            [void]$sb.Append((Format-Num ($x0 + $pts[$i + $j].X * $k))).Append(" ").Append((Format-Num ($y + ($pts[$i + $j].Y - $ascent) * $k)))
        }
        if ($types[$i + $n - 1] -band 0x80) { [void]$sb.Append("Z") }
        $i += $n
    }
    @{ d = $sb.ToString(); w = $w }
}

# The four players' crates: frame, its lower-right edge, panel, brace.
$crates = @(
    @{ frame = "#d6282c"; edge = "#96161e"; panel = "#f5c434"; brace = "#d69614" },
    @{ frame = "#2f6fd0"; edge = "#1d478c"; panel = "#f5c434"; brace = "#d69614" },
    @{ frame = "#2f9e44"; edge = "#1c672b"; panel = "#f5c434"; brace = "#d69614" },
    @{ frame = "#f0b72f"; edge = "#a87a0e"; panel = "#d6282c"; brace = "#96161e" })

function Test-Round([double]$px, [double]$py, [double]$x, [double]$y, [double]$w, [double]$h, [double]$r) {
    if ($px -lt $x -or $py -lt $y -or $px -gt $x + $w -or $py -gt $y + $h) { return $false }
    $cx = [Math]::Min([Math]::Max($px, $x + $r), $x + $w - $r)
    $cy = [Math]::Min([Math]::Max($py, $y + $r), $y + $h - $r)
    ($px - $cx) * ($px - $cx) + ($py - $cy) * ($py - $cy) -le $r * $r
}

# The crate's colour at a point of its 256x256 drawing (tools\make_icon.ps1).
function Get-CrateColor($c, [double]$px, [double]$py) {
    if (Test-Round $px $py 60 58 128 124 14) {
        # distance to the brace, the line (60,182)-(188,58), 22 wide
        $d = [Math]::Abs(124 * ($px - 60) + 128 * ($py - 182)) / [Math]::Sqrt(124 * 124 + 128 * 128)
        if ($d -le 11) { return $c.brace } else { return $c.panel }
    }
    if (Test-Round $px $py 16 16 216 212 34) { return $c.frame }
    if (Test-Round $px $py 16 16 224 224 36) { return $c.edge }
    ""
}

# A crate in n x n pixels (0 = smooth), its 224-unit body drawn s wide at x,y.
function Get-Crate($c, [int]$n, [double]$x, [double]$y, [double]$s, [string]$id) {
    $k = $s / 224.0
    if (-not $n) {
        $g = "<g transform=`"translate($(Format-Num ($x - 16 * $k)) $(Format-Num ($y - 16 * $k))) scale($($k.ToString('0.####', $inv)))`">"
        $g += "<rect x=`"16`" y=`"16`" width=`"224`" height=`"224`" rx=`"36`" fill=`"$($c.edge)`"/>"
        $g += "<rect x=`"16`" y=`"16`" width=`"216`" height=`"212`" rx=`"34`" fill=`"$($c.frame)`"/>"
        $g += "<clipPath id=`"$id`"><rect x=`"60`" y=`"58`" width=`"128`" height=`"124`" rx=`"14`"/></clipPath>"
        $g += "<g clip-path=`"url(#$id)`"><path d=`"M60 58h128v124H60z`" fill=`"$($c.panel)`"/><path d=`"M60 182L188 58`" stroke=`"$($c.brace)`" stroke-width=`"22`"/></g></g>"
        return $g
    }
    $cell = $s / $n
    $runs = @{}
    for ($r = 0; $r -lt $n; $r++) {
        $start = 0; $cur = $null
        for ($q = 0; $q -le $n; $q++) {
            $col = if ($q -lt $n) { Get-CrateColor $c (16 + ($q + 0.5) * 224 / $n) (16 + ($r + 0.5) * 224 / $n) } else { $null }
            if ($col -ne $cur) {
                if ($cur) {
                    if (-not $runs.ContainsKey($cur)) { $runs[$cur] = New-Object Text.StringBuilder }
                    [void]$runs[$cur].Append("M$(Format-Num ($x + $start * $cell)) $(Format-Num ($y + $r * $cell))h$(Format-Num (($q - $start) * $cell))v$(Format-Num $cell)h$(Format-Num (-($q - $start) * $cell))z")
                }
                $start = $q; $cur = $col
            }
        }
    }
    $s2 = ""
    foreach ($key in ($runs.Keys | Sort-Object)) { $s2 += "<path fill=`"$key`" d=`"$($runs[$key])`"/>" }
    "<g shape-rendering=`"crispEdges`">$s2</g>"
}

function Save-Svg([string]$name, [string]$svg) {
    $p = Join-Path $out $name
    [IO.File]::WriteAllText("$p.partial", $svg + "`n", $utf8)
    Move-Item -Force "$p.partial" $p
    "{0}  {1} bytes" -f $name, (Get-Item $p).Length
}

# --- banner: the launcher's wordmark, and one crate drawn at 1x, 2x, 4x and 8x -----------------------------------
$W = 1200; $H = 360
$svg = "<svg xmlns=`"http://www.w3.org/2000/svg`" viewBox=`"0 0 $W $H`" width=`"$W`" height=`"$H`" role=`"img`" aria-label=`"Team Buddies, native on Windows, Linux and Mac`">`n"
$svg += "<rect width=`"$W`" height=`"$H`" rx=`"28`" fill=`"#1e1f25`"/>`n"
$svg += "<path fill=`"#e3e1e9`" d=`"$((Get-TextPath 'TEAM' 'Roboto Black' 124 60 150).d)`"/>`n"
$svg += "<path fill=`"#ebc248`" d=`"$((Get-TextPath 'BUDDIES' 'Roboto Black' 124 60 256).d)`"/>`n"
$svg += "<path fill=`"#c5c6d0`" d=`"$((Get-TextPath 'Native on Windows, Linux and Mac' 'Roboto' 34 62 314).d)`"/>`n"
$size = 112; $gap = 24; $x = $W - 60 - 4 * $size - 3 * $gap; $base = 256
$detail = 14, 28, 56, 0
for ($i = 0; $i -lt 4; $i++) {
    $cx = $x + $i * ($size + $gap)
    $svg += (Get-Crate $crates[$i] $detail[$i] $cx ($base - $size) $size "c$i") + "`n"
    $svg += "<path fill=`"#c5c6d0`" d=`"$((Get-TextPath ('1x', '2x', '4x', '8x')[$i] 'Roboto SemiBold' 34 ($cx + $size / 2) 314 'middle').d)`"/>`n"
}
$svg += "<path d=`"M$x $($base + 14)h$(4 * $size + 3 * $gap)`" stroke=`"#45464f`" stroke-width=`"2`"/>`n"
Save-Svg "banner.svg" ($svg + "</svg>")

# --- download buttons, in the colours of the launcher's Play button -----------------------------------------------
foreach ($b in @(@("windows", "Windows"), @("linux", "Linux"), @("macos", "Mac"))) {
    $label = Get-TextPath $b[1] "Roboto SemiBold" 22 60 36
    $w = [Math]::Ceiling(60 + $label.w + 28)
    $svg = "<svg xmlns=`"http://www.w3.org/2000/svg`" viewBox=`"0 0 $w 56`" width=`"$w`" height=`"56`" role=`"img`" aria-label=`"Download for $($b[1])`">"
    $svg += "<rect width=`"$w`" height=`"56`" rx=`"28`" fill=`"#b4c5ff`"/>"
    $svg += "<path d=`"M38 17v15m-7-6.5l7 7 7-7M29 39.5h18`" fill=`"none`" stroke=`"#00297a`" stroke-width=`"3`" stroke-linecap=`"round`" stroke-linejoin=`"round`"/>"
    $svg += "<path fill=`"#00297a`" d=`"$($label.d)`"/></svg>"
    Save-Svg "download-$($b[0]).svg" $svg
}

# --- feature tiles: a crate's frame with a sign on it. Blue: the picture and speed, red: online, green: your pads
# and saves, yellow: around the game -------------------------------------------------------------------------------
$stroke = "fill=`"none`" stroke-width=`"2.8`" stroke-linecap=`"round`" stroke-linejoin=`"round`""
$tiles = [ordered]@{
    "picture"     = @(1, "<rect x=`"11`" y=`"13`" width=`"25`" height=`"16`" rx=`"2`" $stroke/><path d=`"M23.5 29v6M18 35h11`" $stroke/>")
    "framerate"   = @(1, "<path d=`"M12.5 32a12 12 0 1 1 22 0`" $stroke/><path d=`"M23.5 26.5l6-7`" $stroke/>")
    "loading"     = @(1, "<circle cx=`"23.5`" cy=`"26`" r=`"10`" $stroke/><path d=`"M20.5 11h6M23.5 26v-5`" $stroke/>")
    "online"      = @(2, "<path d=`"M23.5 15L14 32h19z`" $stroke/><g class=`"f`"><circle cx=`"23.5`" cy=`"15`" r=`"4.5`"/><circle cx=`"14`" cy=`"32`" r=`"4.5`"/><circle cx=`"33`" cy=`"32`" r=`"4.5`"/></g>")
    "controllers" = @(3, "<path d=`"M16 15.5h15c4 0 5.5 3.5 6 8.5.5 4.5.5 8-2.5 8s-3.5-4.5-6-4.5h-10c-2.5 0-3 4.5-6 4.5s-3-3.5-2.5-8c.5-5 2-8.5 6-8.5z`" $stroke/><path d=`"M18 19v5M15.5 21.5h5`" $stroke/><g class=`"f`"><circle cx=`"30`" cy=`"19.5`" r=`"1.8`"/><circle cx=`"30`" cy=`"24`" r=`"1.8`"/></g>")
    "saves"       = @(3, "<path d=`"M14 12.5h14.5l6 6V33a2 2 0 0 1-2 2H14a2 2 0 0 1-2-2V14.5a2 2 0 0 1 2-2z`" $stroke/><path d=`"M17 12.5v6.5h9v-6.5M17.5 35v-8.5h11.5V35`" $stroke/>")
    "launcher"    = @(4, "<rect x=`"11`" y=`"12.5`" width=`"25`" height=`"22`" rx=`"2.5`" $stroke/><path d=`"M11 18.5h25`" $stroke/><path class=`"f`" d=`"M20.5 22v9l7-4.5z`"/>")
    "discord"     = @(4, "<path d=`"M14 12.5h19a2.5 2.5 0 0 1 2.5 2.5v12a2.5 2.5 0 0 1-2.5 2.5h-9.5L17.5 35v-5.5H14a2.5 2.5 0 0 1-2.5-2.5V15a2.5 2.5 0 0 1 2.5-2.5z`" $stroke/><path d=`"M17.5 21h.01M23.5 21h.01M29.5 21h.01`" $stroke/>")
}
foreach ($t in $tiles.Keys) {
    $c = $crates[@(1, 0, 2, 3)[$tiles[$t][0] - 1]]
    $ink = if ($tiles[$t][0] -eq 4) { "#3e2e00" } else { "#fff" }
    $sign = $tiles[$t][1].Replace("class=`"f`"", "fill=`"$ink`" stroke=`"none`"")
    $svg = "<svg xmlns=`"http://www.w3.org/2000/svg`" viewBox=`"0 0 48 48`" width=`"48`" height=`"48`">"
    $svg += "<rect width=`"48`" height=`"48`" rx=`"9`" fill=`"$($c.edge)`"/><rect width=`"46.5`" height=`"46`" rx=`"8.5`" fill=`"$($c.frame)`"/>"
    $svg += "<g stroke=`"$ink`">$sign</g></svg>"
    Save-Svg "tile-$t.svg" $svg
}
