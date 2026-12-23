# Real Media Foundation decode and shared WASAPI playback of zeroed, silent buffers.
param([string]$CompilerDir='C:\msys64\mingw64\bin',[switch]$Optics)
$ErrorActionPreference='Stop'
$previous=$env:Path
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $env:Path=$CompilerDir+';'+$previous
    $root=Join-Path (Get-Location) ('build\audio-'+[Guid]::NewGuid().ToString('N').Substring(0,8))
    $bin=Join-Path $root 'bin'
    $clip=Join-Path $root 'media\FirstLight.mp4'
    $logs=Join-Path $root ('userdata\'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
    New-Item -ItemType Directory -Path $bin,(Split-Path -Parent $clip) | Out-Null
    $inputFile=if($Optics){'.\media\FirstLight-Optics.mp4'}else{'.\media\FirstLight.mp4'}
    Copy-Item -LiteralPath $inputFile -Destination $clip
    $flags=@('-std=c++20','-O2','-static','-municode','-Wall','-Wextra','-Wno-missing-field-initializers',
        '-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-DNOMINMAX','-DFIRSTLIGHT_AUDIO_SILENT_TEST')
    & g++ @flags tests\audio_smoke.cpp src\audio.cpp src\common.cpp -lmfreadwrite -lmfplat -lmfuuid -lole32 -luuid -ladvapi32 -lshell32 -lbcrypt -luser32 -o "$bin\audio_smoke.exe"
    if ($LASTEXITCODE) {throw 'Silent audio probe build failed'}
    & "$bin\audio_smoke.exe" $clip
    if ($LASTEXITCODE) {throw "Silent audio probe exited $LASTEXITCODE"}
    $muted=Get-Content -LiteralPath "$logs\muted.log" -Raw
    if ($muted -notmatch 'AUDIO_MUTED volume=0' -or $muted -match 'AUDIO_STARTED') {throw "Mute failed, see $logs"}
    $missing=Get-Content -LiteralPath "$logs\missing.log" -Raw
    if ($missing -notmatch 'AUDIO_UNAVAILABLE stage=\S+ hr=0x[0-9A-F]{8}' -or $missing -match 'AUDIO_STARTED') {
        throw "Expected audio error diagnostics, see $logs"
    }
    $cancelled=Get-Content -LiteralPath "$logs\cancelled.log" -Raw
    if ($cancelled -notmatch '(?s)AUDIO_PRIMED.*AUDIO_END .*result=cancelled' -or $cancelled -match 'AUDIO_STARTED') {
        throw "Cancelled prefill was not silent, see $logs"
    }
    $report=Get-Content -LiteralPath "$logs\audio.log" -Raw
    Write-Output $report
    if ($report -match 'AUDIO_UNAVAILABLE|AUDIO_ERROR' -or
        $report -notmatch '(?s)AUDIO_PRIMED frames=[1-9]\d*.*VIDEO_RELEASE.*AUDIO_STARTED volume=25 sampleRate=48000 channels=[1-8] bits=16.*AUDIO_DRAINED queuedFrames=0.*AUDIO_END' -or
        $report -notmatch 'AUDIO_END packets=(\d+) frames=(\d+) decodedFrames=(\d+) result=complete silent=1 peak=(\d+)' -or
        [int]$Matches[1] -lt 2 -or [int]$Matches[2] -lt 192000 -or [int]$Matches[3] -lt 240000 -or
        [int]$Matches[2] -ne [int]$Matches[3] -or [int]$Matches[4] -le 0 -or
        ($Optics -and [int]$Matches[2] -lt 460800)) {
        throw "PCM decode or silent WASAPI delivery failed, see $logs"
    }
    Write-Output "PASS mute, missing file, cancelled prefill, delayed start, all PCM frames and silent WASAPI drain. Logs $logs"
} finally {
    $env:Path=$previous
    Pop-Location
}
