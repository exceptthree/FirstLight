# Exercise the actual mode files and real player in a disposable copy.
# The test host accepts only --test. Explorer requests are always simulated.
param([string]$CompilerDir='C:\msys64\mingw64\bin',[switch]$Optics)
$ErrorActionPreference='Stop'
$old=$env:Path
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $env:Path=$CompilerDir+';'+$old
    $root=Join-Path (Get-Location) ('build\policy-session-'+[Guid]::NewGuid().ToString('N').Substring(0,8))
    $bin=Join-Path $root 'bin'
    $clip=Join-Path $root 'media\FirstLight.mp4'
    $dir=Join-Path $root ('userdata\'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
    New-Item -ItemType Directory -Path $bin,(Split-Path -Parent $clip) | Out-Null
    $original=if($Optics){'.\media\FirstLight-Optics.mp4'}else{'.\media\FirstLight.mp4'}
    Copy-Item -LiteralPath $original -Destination $clip
    Copy-Item -LiteralPath .\bin\FirstLight.Guardian.exe,.\bin\FirstLight.Recovery.exe -Destination $bin
    $flags=@('-std=c++20','-O2','-static','-municode','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-DNOMINMAX','-DFIRSTLIGHT_SESSION_TEST')
    $libs=@('-ladvapi32','-lshell32','-lbcrypt','-lole32','-luuid','-lgdi32','-luser32')
    & g++ @flags -mconsole tests\policy_smoke.cpp build\common.o @libs -o "$bin\policy_smoke.exe"
    if($LASTEXITCODE){throw 'Mode helper build failed'}
    & g++ @flags -mwindows src\host.cpp build\common.o @libs -o "$bin\FirstLight.Host.exe"
    if($LASTEXITCODE){throw 'Windowed host build failed'}
    & g++ @flags -mwindows -DFIRSTLIGHT_RENDER_TESTS -DFIRSTLIGHT_AUDIO_SILENT_TEST src\player.cpp src\renderer.cpp tests\session_probe.cpp build\common.o src\audio.cpp build\media.o build\fade.o -ld3d11 -ldxgi -ldwmapi -lmfreadwrite -lmfplat -lmfuuid -lwinmm -lavrt -lwtsapi32 @libs -o "$bin\FirstLight.Player.exe"
    if($LASTEXITCODE){throw 'Windowed player build failed'}
    & "$bin\FirstLight.Player.exe" --prepare $clip | Out-Null
    if($LASTEXITCODE){throw 'Demo preparation failed'}
    function Invoke-SessionPolicy {
        & "$bin\policy_smoke.exe" @args
        if($LASTEXITCODE){throw "Policy probe failed $args"}
    }
    function Test-SessionPlayback([string]$label,[int]$expected,[string]$pattern) {
        & "$bin\FirstLight.Host.exe" --test | Out-Null
        $rc=$LASTEXITCODE
        $report=Get-Content -LiteralPath "$dir\preview.log" -Raw
        Copy-Item -LiteralPath "$dir\preview.log" -Destination "$root\$label.log"
        if($rc -ne $expected -or $report -notmatch $pattern -or
           $report -match '\] (EXPLORER_REQUEST|COMPAT_EXPLORER_REQUEST|RECOVERY_EXPLORER_REQUEST|MOCK_EXPLORER_REQUEST)' -or
           ($expected -and $report -match 'FIRST_FRAME_PRESENTED|PLAYBACK_STARTED') -or
           ($label -in 'strict','mismatch' -and $report.Contains('MOCK_COMPAT_EXPLORER_REQUEST')) -or
           (Test-Path -LiteralPath "$dir\login.log")) {throw "Unexpected result in $root\$label.log"}
        if(!$expected -and ($report -notmatch '(?s)RENDER_DEFERRED.*DESKTOP_INPUT_ACTIVE.*RENDER_READY.*DISPLAY_RECHECK stage=prefill.*WINDOW_SHOWN.*DISPLAY_RECHECK stage=show.*DXGI_CONFIRMED.*PLAYBACK_STARTED.*AUDIO_STARTED' -or
           $report -notmatch 'AUDIO_END .*result=complete silent=1 peak=[1-9]' -or
           $report -match 'AUDIO_UNAVAILABLE|AUDIO_ERROR|PLAYER_CANCEL')) {throw "Incomplete unlock playback in $root\$label.log"}
        if(!$expected){
            if($report -notmatch '(?s)DXGI_CONFIRMED.*FIRST_FRAME_PRESENTED.*AV_PRIMED.*PLAYBACK_STARTED.*FIRST_MOTION_SUBMITTED.*PLAYBACK_END.*FINAL_FRAME_CONFIRMED.*AV_COMPLETE.*DESKTOP_REVEAL.*FINISHED' -or
               $report -notmatch '(?s)AUDIO_PRIMED.*PLAYBACK_STARTED.*AUDIO_STARTED.*AUDIO_DRAINED queuedFrames=0.*AUDIO_END.*AV_COMPLETE' -or
               $report -notmatch '(?s)VIDEO_BUFFERED.*DESKTOP_INPUT_ACTIVE' -or
               $report -notmatch '(?s)DEVICE_WARM.*DESKTOP_INPUT_ACTIVE' -or
               $report -notmatch 'AUDIO_END packets=\d+ frames=(\d+) decodedFrames=\1 result=complete'){
                throw "Missing preparation, full audio or desktop ordering in $root\$label.log"
            }
            if($Optics){
                if($report -notmatch 'PLAYBACK_END displayed=(\d+) dropped=(\d+) elapsedUs=(\d+) lastPtsUs=(\d+)' -or
                   ([int]$Matches[1]+[int]$Matches[2]) -ne 288 -or [int]$Matches[3] -lt 9600000 -or
                   [int]$Matches[4] -lt 9560000) { throw "Incomplete Optics playback in $root\$label.log" }
            }
            Write-Output ($report -split "\r?\n" | Where-Object { $_ -match 'FIRST_MOTION_SUBMITTED|PLAYBACK_END|AUDIO_END|DESKTOP_REVEAL' })
        }
        Write-Output "PASS $label"
    }
    Invoke-SessionPolicy seed
    Invoke-SessionPolicy approve strict
    Test-SessionPlayback strict 3 '(?s)POLICY strict verified.*POSTER_WAITING_FOR_DESKTOP.*FRAME_UNVERIFIED.*MOCK_RECOVERY'
    Invoke-SessionPolicy save compatible
    Test-SessionPlayback mismatch 3 '(?s)POLICY_CONFIG compat.*POLICY_CHECK_FAILED.*ABORT login policy verification failed.*MOCK_RECOVERY'
    Invoke-SessionPolicy approve compatible
    $success='(?s)POLICY compat verified.*POSTER_WAITING_FOR_DESKTOP.*MOCK_COMPAT_EXPLORER_REQUEST.*SHELL_OBSERVED.*DESKTOP_INPUT_ACTIVE.*DXGI_CONFIRMED.*FIRST_FRAME_PRESENTED.*PLAYBACK_STARTED.*PLAYBACK_END.*FINISHED'
    Test-SessionPlayback compatible 0 $success
    New-Item -ItemType File -Path "$dir\slow-shell" | Out-Null
    Test-SessionPlayback slow 0 $success
    New-Item -ItemType File -Path "$dir\stall-player" | Out-Null
    Test-SessionPlayback stalled 3 '(?s)MOCK_COMPAT_EXPLORER_REQUEST.*SHELL_OBSERVED.*GUARDIAN_RECOVERY NO_PROGRESS.*MOCK_RECOVERY'
    Write-Output "Logs $root"
} finally {
    $env:Path=$old
    Pop-Location
}
