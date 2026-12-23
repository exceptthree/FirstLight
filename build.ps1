param(
 [string]$CompilerDir='C:\msys64\mingw64\bin',
 [switch]$Clean,
 [ValidateSet('Host','Guardian','Recovery','Player','Settings')]
 [string[]]$Only=@('Host','Guardian','Recovery','Player','Settings'),
 [switch]$StagePlayer,
 [switch]$Release
)
$ErrorActionPreference='Stop'
$old=$env:Path
Push-Location $PSScriptRoot
try {
 $env:Path=$CompilerDir+';'+$env:Path
 if ((& g++ -dumpmachine) -notlike 'x86_64-w64-mingw32*') {throw 'An x64 mingw-w64 toolchain is required'}
 if ($StagePlayer -and $Release) {throw 'Use either -StagePlayer or -Release.'}
 $work='build'
 if (!(Test-Path -LiteralPath $work -PathType Container)) { New-Item -ItemType Directory -Path $work | Out-Null }
 if ($Release) {
   # Never reuse development objects or overwrite a registered login host.
   $work=Join-Path $PSScriptRoot ('build\release-'+[Guid]::NewGuid().ToString('N').Substring(0,12))
   New-Item -ItemType Directory -Path $work | Out-Null
 } elseif ($StagePlayer) {
   # Build the player in isolation. Never relink installed binaries here.
   $Only=@('Player')
   $Clean=$true
   $candidate=Join-Path $PSScriptRoot ('build\player-'+[Guid]::NewGuid().ToString('N').Substring(0,8))
   New-Item -ItemType Directory -Path $candidate | Out-Null
 } else {
   $current = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -ErrorAction SilentlyContinue).Shell
   if ($current -like '*FirstLight.Host.exe*'){throw 'Restore the normal Windows shell before rebuilding.'}
   if (!(Test-Path -LiteralPath 'bin' -PathType Container)) { New-Item -ItemType Directory -Path 'bin' | Out-Null }
 }
 $flags=@('-std=c++20','-O2','-DNOMINMAX','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-static','-municode','-mwindows','-Wall','-Wextra','-Wno-missing-field-initializers','-Wno-unknown-pragmas','-finput-charset=UTF-8','-fexec-charset=UTF-8')
 $common=@('-ladvapi32','-lshell32','-lbcrypt','-lole32','-luuid','-lgdi32','-luser32')
 if ($Release) {
   $flags+=@('-DFIRSTLIGHT_RELEASE','-DNDEBUG','-ffunction-sections','-fdata-sections')
   $common+='-Wl,--gc-sections,--no-insert-timestamp,--dynamicbase,--nxcompat,--high-entropy-va'
 }
 $headers=Get-ChildItem -Path src\*.hpp
 $newest=($headers|Sort-Object LastWriteTimeUtc -Descending|Select-Object -First 1).LastWriteTimeUtc
 $compiled=@{}
 function Build-FirstLightApp([string]$target,[string[]]$sources,[string[]]$libs){
   if($target -notin $Only){return}
   $objs=@()
   foreach($source in @('common')+$sources){
     $obj=Join-Path $work "$source.o"
     $file="src\$source.cpp"
     if(!$compiled[$source] -and ($Clean -or !(Test-Path $obj) -or ((Get-Item $obj).LastWriteTimeUtc -lt (Get-Item $file).LastWriteTimeUtc) -or ((Get-Item $obj).LastWriteTimeUtc -lt $newest))){
        Write-Host "Compiling $file"
        & g++ @flags -c $file -o $obj
        if($LASTEXITCODE){throw "Compile error $file"}
        $compiled[$source]=$true
     }
     $objs+=$obj
   }
   $app = if($target -eq 'Settings'){'FirstLight.exe'}else{"FirstLight.$target.exe"}
   $resource=Join-Path $work "$target.resources.o"
   & windres -I . ("-DFL_"+$target.ToUpperInvariant()) src\version.rc -O coff -o $resource
   if($LASTEXITCODE){throw "Resource error $app"}
   $output=Join-Path $work $app
   Write-Host "Linking $app"
   & g++ @flags -s @objs $resource @libs @common -o $output
   if($LASTEXITCODE){throw "Link error $app"}
   if($Release){ return }
   if($StagePlayer){
     Copy-Item -LiteralPath $output -Destination $candidate
     Write-Output (Join-Path $candidate $app)
   } else {
     Copy-Item -LiteralPath $output -Destination "bin\$app" -Force
   }
 }
 Build-FirstLightApp Host @('host') @()
 Build-FirstLightApp Guardian @('guardian') @()
 Build-FirstLightApp Recovery @('recovery') @()
 Build-FirstLightApp Player @('renderer','fade','media','audio','player') @('-ld3d11','-ldxgi','-ldwmapi','-lmfreadwrite','-lmfplat','-lmfuuid','-lwinmm','-lavrt','-lwtsapi32')
 Build-FirstLightApp Settings @('settings') @('-lgdiplus','-lcomdlg32','-ldwmapi','-lmfplat','-lmfreadwrite','-lmfuuid','-lshlwapi','-lcomctl32')
 if($Release){ Write-Output $work }
} finally {
 $env:Path=$old
 Pop-Location
}
