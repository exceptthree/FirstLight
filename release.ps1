#requires -Version 7.0
# Build and package the portable Windows x64 distribution in a new workspace.
param([string]$CompilerDir='C:\msys64\mingw64\bin')
$ErrorActionPreference='Stop'
$version='1.0.1'
$name="FirstLight-$version-Windows-x64.zip"
$dist=Join-Path $PSScriptRoot 'dist'
$clip='FirstLight-Optics'

# Declare every shipped asset explicitly. No working data, diagnostic traces,
# test fixtures, project sources or earlier builds belong in the archive.
$files=[ordered]@{
    "media/$clip.mp4" = Join-Path $PSScriptRoot "media\$clip.mp4"
    "media/$clip.jpg" = Join-Path $PSScriptRoot "media\$clip.jpg"
    '使用说明.txt' = Join-Path $PSScriptRoot 'docs\使用说明.txt'
}
foreach($source in $files.Values) {
    if(!(Test-Path -LiteralPath $source -PathType Leaf) -or !(Get-Item -LiteralPath $source).Length) {
        throw "A release asset is missing or empty: $source"
    }
}

$work=& (Join-Path $PSScriptRoot 'build.ps1') -Release -CompilerDir $CompilerDir
$root=Join-Path $work 'FirstLight'
New-Item -ItemType Directory -Path $root,(Join-Path $root 'media'),(Join-Path $root 'runtime') | Out-Null
$files['FirstLight.exe']=Join-Path $work 'FirstLight.exe'
foreach($component in 'Host','Player','Guardian','Recovery') {
    $exe="FirstLight.$component.exe"
    $files["runtime/$exe"]=Join-Path $work $exe
}
foreach($file in $files.GetEnumerator()) {
    $source=Get-Item -LiteralPath $file.Value
    if($source.Extension -eq '.exe') {
        $v=$source.VersionInfo
        if($v.ProductName -ne 'FirstLight' -or $v.ProductVersion -ne $version -or
           $v.OriginalFilename -ne $source.Name) { throw "Unexpected product metadata: $source" }
    }
    Copy-Item -LiteralPath $source.FullName -Destination (Join-Path $root $file.Key)
}

# Use forward slashes and explicit UTF-8 entries for Windows Explorer and
# portable unzip tools. Publish only after reopening and checking the archive.
$staged=Join-Path $work $name
$zip=[IO.Compression.ZipFile]::Open($staged,'Create',[Text.Encoding]::UTF8)
try {
    foreach($key in $files.Keys) {
        $level=if($key -match '\.(mp4|jpg)$'){'NoCompression'}else{'Optimal'}
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $zip,(Join-Path $root $key),"FirstLight/$key",$level) | Out-Null
    }
} finally { $zip.Dispose() }

$zip=[IO.Compression.ZipFile]::OpenRead($staged)
try {
    if($zip.Entries.Count -ne $files.Count){throw 'Unexpected ZIP contents'}
    foreach($key in $files.Keys) {
        $entry=$zip.GetEntry("FirstLight/$key")
        if(!$entry){throw "Missing ZIP entry: $key"}
        $stream=$entry.Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
        finally { $stream.Dispose() }
        if($hash -ne (Get-FileHash -LiteralPath $files[$key] -Algorithm SHA256).Hash) {
            throw "ZIP entry content differs from input: $key"
        }
    }
} finally { $zip.Dispose() }

$digest=(Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash.ToLowerInvariant()
"$digest  $name" | Set-Content -LiteralPath "$staged.sha256" -Encoding ascii
[IO.Directory]::CreateDirectory($dist) | Out-Null
$output=Join-Path $dist $name
[IO.File]::Move($staged,$output,$true)
[IO.File]::Move("$staged.sha256","$output.sha256",$true)
[pscustomobject]@{ Directory=$root; Archive=$output; Checksum="$output.sha256"; SHA256=$digest }
