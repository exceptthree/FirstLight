# Run on an unlocked desktop after building FirstLight.Player.
param([string]$CompilerDir='C:\msys64\mingw64\bin')
$ErrorActionPreference='Stop'
$previous=$env:Path
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $env:Path=$CompilerDir+';'+$previous
    $player=Get-Item -LiteralPath 'bin\FirstLight.Player.exe'
    foreach ($source in 'src\renderer.cpp','src\renderer.hpp','src\player.cpp') {
        if ($player.LastWriteTimeUtc -lt (Get-Item -LiteralPath $source).LastWriteTimeUtc) {
            throw 'Rebuild FirstLight.Player before running the display test.'
        }
    }
    # Keep the fault hooks confined to this executable, outside the production build.
    & g++ -std=c++20 -O2 -static -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DFIRSTLIGHT_RENDER_TESTS tests\display_smoke.cpp src\renderer.cpp -ld3d11 -ldxgi -ldwmapi -lgdi32 -luser32 -luuid -o build\display_smoke.exe
    if ($LASTEXITCODE) { throw 'Display test compile failed' }
    & .\build\display_smoke.exe
    if ($LASTEXITCODE) { throw "Display test failed (exit $LASTEXITCODE)" }
    # Exercise the real host/player handshake on a private copy of the demo.
    # Never enroll a login, activate a window or launch a real shell.
    $root=Join-Path (Get-Location) ('build\display-'+[Guid]::NewGuid().ToString('N').Substring(0,8))
    $bin=Join-Path $root 'bin'
    $userDir=Join-Path $root ('userdata\'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
    $clip=Join-Path $root 'media\FirstLight.mp4'
    New-Item -ItemType Directory -Path $bin,(Split-Path -Parent $clip) | Out-Null
    Copy-Item -Path .\bin\FirstLight*.exe -Destination $bin
    Copy-Item -LiteralPath .\media\FirstLight.mp4 -Destination $clip
    & "$bin\FirstLight.Player.exe" --prepare $clip | Out-Null
    if ($LASTEXITCODE) { throw 'Could not prepare test video' }
    foreach($serial in 0,1) {
        $mode=if ($serial) {'serial'} else {'parallel'}
        $driver=if ($serial) {'WARP'} else {'D3D11'}
        @('[Playback]',"Video=$clip","Serial=$serial","Hardware=$(1-$serial)",'Volume=0') |
            Set-Content -LiteralPath "$userDir\FirstLight.ini" -Encoding Unicode
        & "$bin\FirstLight.Host.exe" --test | Out-Null
        $rc=$LASTEXITCODE
        $report=Get-Content -LiteralPath "$userDir\latest.log" -Raw
        Copy-Item -LiteralPath "$userDir\latest.log" -Destination "$root\$mode.log"
        $pattern='(?s)HOST_STARTED --test.*POSTER_QUEUED.*RENDER_READY.*(?<prefill>FRAME_PREFILLED hidden|PREFILL_DEFERRED DXGI_STATUS_OCCLUDED).*DXGI_CONFIRMED '+$driver+
            ' .*?baseline=(?<baseline>\d+).*?presented=(?<id>\d+).*?input=default fg=(?:other|none).*?FIRST_FRAME_PRESENTED.*?FINISHED'
        if ($rc -or $report -notmatch $pattern -or
            ($Matches.prefill -eq 'FRAME_PREFILLED hidden' -and [int]$Matches.baseline -lt 1) -or
            [int]$Matches.id -le [int]$Matches.baseline -or
            $report -match '\] (EXPLORER_REQUEST|COMPAT_EXPLORER_REQUEST|MOCK_COMPAT_EXPLORER_REQUEST|RECOVERY_EXPLORER_REQUEST|ABORT|MOCK_RECOVERY)') {
            throw "No valid non-activated presentation in $root\$mode.log"
        }
        $request=$report.IndexOf('MOCK_EXPLORER_REQUEST')
        $end=$report.IndexOf('PLAYBACK_END')
        if ($request -le $report.IndexOf('FIRST_FRAME_PRESENTED') -or $end -lt 0 -or
            ($serial -and $request -lt $end) -or (!$serial -and $request -gt $end)) {
            throw "Incorrect handoff order in $root\$mode.log"
        }
        Write-Output "PASS $mode $driver without focus, fresh presentation and simulated handoff"
    }
    # Replace only this disposable copy with a test build, never the real
    # player. Use the production host and real video decoder in --test.
    $objs=@('build\common.o','build\fade.o','build\media.o','build\audio.o','build\player.o')
    $libs=@('-ld3d11','-ldxgi','-ldwmapi','-lmfreadwrite','-lmfplat','-lmfuuid','-lwinmm','-lavrt','-lwtsapi32','-ladvapi32','-lshell32','-lbcrypt','-lole32','-luuid','-lgdi32','-luser32')
    & g++ -std=c++20 -O2 -static -municode -mwindows -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DFIRSTLIGHT_RENDER_TESTS tests\transition_probe.cpp src\renderer.cpp @objs @libs -o "$bin\FirstLight.Player.exe"
    if ($LASTEXITCODE) { throw 'Transition test compile failed' }
    @('[Playback]',"Video=$clip",'Serial=0','Hardware=1','Volume=0') |
        Set-Content -LiteralPath "$userDir\FirstLight.ini" -Encoding Unicode
    & "$bin\FirstLight.Host.exe" --test | Out-Null
    $rc=$LASTEXITCODE
    $report=Get-Content -LiteralPath "$userDir\latest.log" -Raw
    Copy-Item -LiteralPath "$userDir\latest.log" -Destination "$root\transition.log"
    if ($rc -or $report -notmatch '(?s)POSTER_QUEUED input=inactive.*INPUT_STATE input=inactive.*INPUT_STATE input=default.*PREFILL_DEFERRED DXGI_STATUS_OCCLUDED.*DXGI_CONFIRMED .*?baseline=0 .*?presented=[1-9].*FIRST_FRAME_PRESENTED.*MOCK_EXPLORER_REQUEST.*PLAYBACK_STARTED.*PLAYBACK_END.*FINISHED' -or
        $report -match '\] (EXPLORER_REQUEST|COMPAT_EXPLORER_REQUEST|MOCK_COMPAT_EXPLORER_REQUEST|RECOVERY_EXPLORER_REQUEST|ABORT|MOCK_RECOVERY)') {
        throw "Failed to recover from simulated login transition in $root\transition.log"
    }
    Write-Output 'PASS inactive desktop followed by two occluded presents, real confirmation and playback'
    Write-Output "Logs $root"
} finally {
    $env:Path=$previous
    Pop-Location
}
