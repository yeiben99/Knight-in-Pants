param([switch]$Preview)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
# Generate each Windows icon size from the launcher crest.
Add-Type -AssemblyName System.Drawing
$null = New-Item -ItemType Directory -Force -Path build
Add-Type -Path (Join-Path $PSScriptRoot 'Crest.cs') -ReferencedAssemblies System.Drawing
$sizes = @(16, 24, 32, 48, 64, 128, 256)
$writer = [IO.BinaryWriter]::new([IO.File]::Create((Join-Path $PWD 'build\launcher.ico')))
try {
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    foreach ($side in $sizes) {
        $bitmap = [Crest]::Render($side, $false)
        $buf = [IO.MemoryStream]::new()
        $bitmap.Save($buf,[Drawing.Imaging.ImageFormat]::Png)
        $writer.Write([byte]($side % 256))
        $writer.Write([byte]($side % 256))
        $writer.Write([uint16]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([int]$buf.Length)
        $writer.Write([int]$offset)
        $pos = $writer.BaseStream.Position
        $writer.BaseStream.Position = $offset
        $writer.Write($buf.ToArray())
        $offset += $buf.Length
        $writer.BaseStream.Position = $pos
        $buf.Dispose()
        $bitmap.Dispose()
    }
} finally { $writer.Dispose() }
$output = Join-Path $PWD 'build\KnightInPants.exe'
$version = (Get-Content -LiteralPath 'src\version.txt' -Raw).Trim()
if ($version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$') { throw 'Expected major.minor.patch in src/version.txt' }
'[assembly: System.Reflection.AssemblyVersion("{0}.0")]' -f $version | Set-Content -LiteralPath 'build\Version.cs' -Encoding ASCII
& $compiler /nologo /win32icon:build\launcher.ico /target:winexe /platform:x64 /optimize+ /codepage:65001 /out:$output /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.IO.Compression.dll /resource:launcher\dependencies.lock,dependencies.lock /resource:launcher\compiler.files,compiler.files /resource:launcher\compiler.ranges,compiler.ranges build\Version.cs launcher\Crest.cs launcher\Cover.cs launcher\Tools.cs launcher\Builder.cs launcher\Japan.cs launcher\Launcher.cs launcher\Theme.cs
if ($LASTEXITCODE) {throw 'Failed to build launcher'}
if (!$Preview) { Copy-Item -LiteralPath $output -Destination .\KnightInPants.exe -Force -ErrorAction Stop }
