#requires -Version 7.0
# Exercise the actual portable build in its own per-user directory.
# -Preview plays one full-screen clip, without enrolling a login.
param([switch]$Preview)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$archive=Join-Path $root 'dist\FirstLight-1.0.1-Windows-x64.zip'
$sha=(Get-Content -LiteralPath "$archive.sha256" -First 1).Split(' ')[0]
if((Get-FileHash -LiteralPath $archive).Hash -ne $sha){throw 'Archive checksum failure'}
$qa=Join-Path $root ('build\package-'+[Guid]::NewGuid().ToString('N').Substring(0,8))
$folder=Join-Path $qa 'FirstLight'
$runtime=Join-Path $folder 'runtime'
$u=Join-Path $folder ('userdata\'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
[IO.Compression.ZipFile]::ExtractToDirectory($archive,$qa)
$files=Get-ChildItem -LiteralPath $folder -File -Recurse
if($files.Count -ne 8 -or (Test-Path -LiteralPath "$folder\userdata")){throw 'Unexpected release files'}
if(($files|Where-Object Extension -eq '.exe'|Where-Object {$_.VersionInfo.ProductVersion -eq '1.0.1'}).Count -ne 5){throw 'Executable version failure'}
"PASS archive, release files and versions. Folder $folder"

# Keep local videos and artwork out of the portable app, even if the release
# script's own file list changes. Verify each PNG in the shipped icon group.
foreach($name in 'FirstLight-Optics.jpg','FirstLight-Optics.mp4'){
    $asset=Join-Path $folder "media\$name"
    if((Get-FileHash -LiteralPath $asset).Hash -ne (Get-FileHash -LiteralPath "$root\media\$name").Hash){
        throw "Unexpected demo asset: $name"
    }
}
$icon=[IO.File]::ReadAllBytes("$root\src\firstlight.ico")
$sizes=16,20,24,32,40,48,64,96,128,256
if([BitConverter]::ToUInt16($icon,4) -ne $sizes.Count){throw 'Icon count mismatch'}
$images=for($i=0;$i -lt $sizes.Count;$i++){
    $pos=6+16*$i
    $length=[BitConverter]::ToInt32($icon,$pos+8)
    $offset=[BitConverter]::ToInt32($icon,$pos+12)
    if($icon[$pos] -ne ($sizes[$i] % 256) -or $length -le 0){throw 'Invalid icon size'}
    [Text.Encoding]::Latin1.GetString($icon,$offset,$length)
}
foreach($exe in ($files | Where-Object Extension -eq '.exe')){
    $binary=[Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($exe.FullName))
    foreach($image in $images){
        if(!$binary.Contains($image,[StringComparison]::Ordinal)){throw "Missing FirstLight icon in $exe"}
    }
}
'PASS bundled Optics media and all ten icon sizes in each executable'
$before=(Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -ErrorAction SilentlyContinue).Shell
foreach($cmd in '--test','--simulate','--stub'){
    & "$runtime\FirstLight.Host.exe" $cmd | Out-Null
    if($LASTEXITCODE -ne 3){throw "Unexpected access to developer command $cmd"}
}
if(Test-Path -LiteralPath "$folder\userdata"){throw 'Developer command had side effects'}
'PASS developer commands excluded'
& "$PSScriptRoot\desktop_ui.ps1" -AppRoot $folder
$ini=Get-Content -LiteralPath "$u\FirstLight.ini" -Raw
if($ini -notmatch 'Compatible=1' -or $ini -notmatch 'Serial=0' -or
   ($ini -split '\r?\n') -notcontains "Video=$folder\media\FirstLight-Optics.mp4"){throw 'Defaults mismatch'}
if((Get-ChildItem -LiteralPath $u -Filter '*.bgra' | Select-Object -First 1).Length -ne (72+2560*1600*4)){throw 'Invalid poster cache'}
'PASS Optics poster and defaults'
if($Preview){
    & "$runtime\FirstLight.Host.exe" --preview | Out-Null
    if($LASTEXITCODE){throw "Preview failed or skipped, see $u\preview.log"}
    $trace=Get-Content -LiteralPath "$u\preview.log" -Raw
    if($trace -notmatch '(?s)DXGI_CONFIRMED.*FIRST_FRAME_PRESENTED.*PLAYBACK_STARTED.*PLAYBACK_END.*FINAL_FRAME_CONFIRMED.*AV_COMPLETE.*DESKTOP_REVEAL.*FINISHED' -or
       $trace -notmatch '(?s)AUDIO_STARTED.*AUDIO_DRAINED.*AUDIO_END .*result=complete.*AV_COMPLETE' -or
       !(Test-Path -LiteralPath "$u\preview-ok") -or (Test-Path -LiteralPath "$u\login-approved")){throw "Preview checks failed, see $u\preview.log"}
    $trace -split '\r?\n' | Where-Object {$_ -match 'PLAYBACK_END|AUDIO_END|DESKTOP_REVEAL'}
    'PASS playback, audio drain and visual handoff'
}
if((Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -ErrorAction SilentlyContinue).Shell -ne $before){throw 'Real login changed'}
'PASS original login settings intact'
