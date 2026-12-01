# Frostpeak review: turns the frame sequence of rd.FrostFilm (Saved/FrostReview/film/f0000.png ...) into an animated GIF.
#   powershell -File Tools\Winter\make_gif.ps1 [-Step 2] [-Width 640] [-Delay 40]
# Step = use every n-th frame, Delay = hundredths of a second per frame. Uses only what Windows ships (WPF's encoder);
# the loop flag and the frame delays are patched into the file afterwards because that encoder does not write them.
param([int]$Step = 2, [int]$Width = 640, [int]$Delay = 40, [string]$In = "Saved\FrostReview\film", [string]$Out = "Saved\FrostReview\frostpeak-whiteout.gif")
Add-Type -AssemblyName PresentationCore, WindowsBase
$frames = Get-ChildItem $In -Filter "f*.png" | Sort-Object Name
$enc = New-Object System.Windows.Media.Imaging.GifBitmapEncoder
$i = 0
foreach ($f in $frames) {
    if (($i++ % $Step) -ne 0) { continue }
    $src = New-Object System.Windows.Media.Imaging.BitmapImage
    $src.BeginInit(); $src.CacheOption = 'OnLoad'; $src.UriSource = New-Object Uri($f.FullName); $src.EndInit()
    $k = $Width / $src.PixelWidth
    $tb = New-Object System.Windows.Media.Imaging.TransformedBitmap($src, (New-Object System.Windows.Media.ScaleTransform($k, $k)))
    $enc.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($tb))
}
$ms = New-Object System.IO.MemoryStream
$enc.Save($ms)
$b = $ms.ToArray()
# header (6) + logical screen descriptor (7) [+ global colour table], then the looping extension
$gct = if ($b[10] -band 0x80) { 3 * [Math]::Pow(2, ($b[10] -band 7) + 1) } else { 0 }
$at = 13 + $gct
$loop = [byte[]](0x21, 0xFF, 0x0B, 0x4E, 0x45, 0x54, 0x53, 0x43, 0x41, 0x50, 0x45, 0x32, 0x2E, 0x30, 0x03, 0x01, 0x00, 0x00, 0x00)
$o = New-Object System.Collections.Generic.List[byte]
$o.AddRange([byte[]]$b[0..($at - 1)]); $o.AddRange($loop); $o.AddRange([byte[]]$b[$at..($b.Length - 1)])
$b = $o.ToArray()
# every graphic control extension: 21 F9 04 <flags> <delay lo> <delay hi> <transparent> 00
for ($p = 0; $p -lt $b.Length - 8; $p++) {
    if ($b[$p] -eq 0x21 -and $b[$p + 1] -eq 0xF9 -and $b[$p + 2] -eq 0x04 -and $b[$p + 7] -eq 0x00) { $b[$p + 4] = [byte]($Delay -band 0xFF); $b[$p + 5] = [byte](($Delay -shr 8) -band 0xFF) }
}
[System.IO.File]::WriteAllBytes((Join-Path (Get-Location) $Out), $b)
"{0} frames -> {1} ({2:N1} MB)" -f $enc.Frames.Count, $Out, ($b.Length / 1MB)
