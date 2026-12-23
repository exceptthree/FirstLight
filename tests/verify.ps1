# Keep fault simulations isolated from actual user settings and login state.
param([string]$CompilerDir='C:\msys64\mingw64\bin',[switch]$SkipMedia,[string]$StagedPlayer)
$ErrorActionPreference='Stop'
$previous=$env:Path
$base=(Split-Path -Parent $PSScriptRoot)
Push-Location $base
$run=Join-Path $base ('build\qa-'+[Guid]::NewGuid().ToString('N').Substring(0,8))
$bin=Join-Path $run 'bin'
$media=Join-Path $run 'media'
$clip=Join-Path $media 'FirstLight.mp4'
$u=Join-Path $run ('userdata\'+[System.Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
$checks=[Collections.Generic.List[string]]::new()
function Test-FirstLightResult([bool]$ok,[string]$note){
 if(!$ok){throw "FAILED $note"}
 $checks.Add($note)
 Write-Host "PASS $note"
}
function Invoke-FirstLightProbe([string]$file,[string]$arguments,[int]$timeout=8000) {
 $p=Start-Process -FilePath (Join-Path $bin $file) -ArgumentList $arguments -WorkingDirectory $bin -PassThru -WindowStyle Hidden
 if(!$p.WaitForExit($timeout)){throw "Timeout $file $arguments"}
 return $p.ExitCode
}
function Read-FirstLightShell{
 return (Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -ErrorAction SilentlyContinue).Shell
}
try {
 $before=Read-FirstLightShell
 New-Item -Path $bin,$media -ItemType Directory | Out-Null
 Copy-Item -Path .\bin\FirstLight*.exe -Destination $bin
 if($StagedPlayer){ Copy-Item -LiteralPath $StagedPlayer -Destination (Join-Path $bin 'FirstLight.Player.exe') -Force }
 Copy-Item -LiteralPath .\media\FirstLight.mp4 -Destination $clip
 $exe='FirstLight.Host.exe'
 $player='FirstLight.Player.exe'
 $cases=[ordered]@{success=0;serial=0;exit=3;skip=2;stall=3;frozen=3;guardlost=3;hostlost=12;blocked=3;compat=0;'compat-noposter'=3;'compat-serial'=3;'compat-stall'=3}
 foreach($case in $cases.Keys){
    $code=Invoke-FirstLightProbe $exe "--simulate $case"
    if($case -eq 'hostlost'){Start-Sleep -Milliseconds 950}
    $log=Get-Content -LiteralPath (Join-Path $u latest.log) -Raw
    $log|Set-Content -LiteralPath (Join-Path $run "$case.log") -Encoding UTF8
    Test-FirstLightResult ($code -eq $cases[$case] -and $log.Contains("--simulate $case")) "$case exit=$code"
    Test-FirstLightResult ($log -notmatch '\] (EXPLORER_REQUEST|RECOVERY_EXPLORER_REQUEST|COMPAT_EXPLORER_REQUEST)') "$case no real shell request"
    $confirm=$log.IndexOf('FIRST_FRAME_PRESENTED')
    $request=$log.IndexOf('MOCK_EXPLORER_REQUEST')
    $early=$log.IndexOf('MOCK_COMPAT_EXPLORER_REQUEST')
    if($case -in 'compat','compat-stall'){
        $poster=$log.IndexOf('SIMULATED_INACTIVE_POSTER')
        Test-FirstLightResult ($poster -gt 0 -and $early -gt $poster -and $log.LastIndexOf('MOCK_COMPAT_EXPLORER_REQUEST') -eq $early -and $request -lt 0) "$case only one compatibility request after inactive poster"
    } else {
        Test-FirstLightResult ($early -lt 0) "$case no early desktop launch"
    }
    if($case -eq 'compat'){
        $frame=$log.IndexOf('SIMULATED_FRAME')
        Test-FirstLightResult ($frame -gt $early -and $confirm -gt $frame -and $log.IndexOf('MOCK_DESKTOP_READY') -gt $confirm -and $log.IndexOf('SIMULATED_END') -gt $confirm) 'compat still requires new visible frame before playback'
    } elseif($case -in 'success','serial','frozen'){
        Test-FirstLightResult ($confirm -gt 0 -and $request -gt $confirm) "$case request only after confirmation"
        if($case -eq 'serial'){Test-FirstLightResult ($request -gt $log.IndexOf('SIMULATED_END') -and $log.Contains('SIMULATED_END')) 'serial waits for animation end'}
        if($case -eq 'success'){Test-FirstLightResult ($request -lt $log.IndexOf('SIMULATED_END')) 'parallel handoff during playback'}
    } else {Test-FirstLightResult ($request -lt 0 -and $confirm -lt 0) "$case no false confirmation"}
    if($code){Test-FirstLightResult ($log.Contains('MOCK_RECOVERY')) "$case fallback"}
    if($case -in 'hostlost','stall','frozen','compat-stall'){Test-FirstLightResult ($log.Contains('GUARDIAN_RECOVERY')) "$case watchdog intervened"}
 }
 $ret=Invoke-FirstLightProbe $player ('--prepare "'+$clip+'"') 15000
 Test-FirstLightResult ($ret -eq 0) 'cache from real video'
 $cache=Get-ChildItem -LiteralPath $u -Filter '*.bgra'|Select-Object -First 1
 Test-FirstLightResult ($cache.Length -eq (1600*1000*4+72)) 'top-down 1600x1000, no padding'
 $stream=[IO.File]::Open($cache.FullName,'Open','ReadWrite')
 try{$stream.Position=156;$value=$stream.ReadByte();$stream.Position=156;$stream.WriteByte($value -bxor 255)} finally{$stream.Dispose()}
 $ret=Invoke-FirstLightProbe $exe '--test'
 $log=Get-Content -LiteralPath (Join-Path $u latest.log) -Raw
 Test-FirstLightResult ($ret -eq 3 -and $log.Contains('CACHE_INVALID_OR_MISSING') -and !$log.Contains('FIRST_FRAME_PRESENTED')) 'single corrupted pixel rejected'
 $ret=Invoke-FirstLightProbe $player ('--prepare "'+$clip+'"') 15000
 [IO.File]::SetLastWriteTimeUtc($clip,[DateTime]::UtcNow.AddDays(-10))
 $ret=Invoke-FirstLightProbe $exe '--test'
 $log=Get-Content -LiteralPath (Join-Path $u latest.log) -Raw
 Test-FirstLightResult ($ret -eq 3 -and $log.Contains('CACHE_INVALID_OR_MISSING')) 'stale cache rejected'
 $missing=Join-Path $media 'not-an-existing-video.mp4'
 $ret=Invoke-FirstLightProbe $player ('--prepare "'+$missing+'"')
 Test-FirstLightResult ($ret -eq 3) 'missing video rejected'
 [IO.File]::WriteAllText($clip,'not a video')
 $ret=Invoke-FirstLightProbe $player ('--prepare "'+$clip+'"') 15000
 Test-FirstLightResult ($ret -eq 3) 'bad video rejected'
 if(!$SkipMedia){
    $env:Path=$CompilerDir+';'+$previous
    & g++ -std=c++20 -O2 -static -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX tests\media_smoke.cpp build\media.o -lmfreadwrite -lmfplat -lmfuuid -ld3d11 -lole32 -luuid -o "$run\media_smoke.exe"
    if($LASTEXITCODE){throw 'media test compile failed'}
    & "$run\media_smoke.exe"
    Test-FirstLightResult ($LASTEXITCODE -eq 0) 'MF DXGI and software decode 156 frames'
 }
 Test-FirstLightResult ((Read-FirstLightShell) -eq $before) 'unchanged login shell'
 Start-Sleep -Milliseconds 200
 $left=Get-Process -Name 'FirstLight.*' -ErrorAction SilentlyContinue|Where-Object {$_.Path -like "$bin\*"}
 Test-FirstLightResult (!$left) 'all test processes exited'
 $checks|Set-Content -LiteralPath (Join-Path $run 'passed.txt') -Encoding UTF8
 Write-Host "Passed $($checks.Count) checks. Logs: $run"
} finally {
 $env:Path=$previous
 Pop-Location
}
