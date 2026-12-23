param([string]$CompilerDir='C:\msys64\mingw64\bin')
$ErrorActionPreference='Stop'
$previous=$env:Path
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $env:Path=$CompilerDir+';'+$previous
    $common=Get-Item -LiteralPath 'build\common.o'
    foreach ($source in 'src\common.cpp','src\common.hpp') {
        if ($common.LastWriteTimeUtc -lt (Get-Item -LiteralPath $source).LastWriteTimeUtc) {
            throw 'Rebuild FirstLight before running the policy test.'
        }
    }
    $root=Join-Path $common.DirectoryName ('policy-'+[Guid]::NewGuid().ToString('N'))
    $bin=Join-Path $root 'bin'
    $probe=Join-Path $bin 'policy_smoke.exe'
    $media=Join-Path $root 'media'
    New-Item -ItemType Directory -Path $bin,$media | Out-Null
    Copy-Item -Path 'bin\FirstLight*.exe' -Destination $bin
    Copy-Item -LiteralPath 'media\FirstLight.mp4' -Destination $media
    & g++ -std=c++20 -O2 -static -municode -mconsole -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX tests\policy_smoke.cpp build\common.o -ladvapi32 -lshell32 -lbcrypt -lole32 -luuid -lgdi32 -luser32 -o $probe
    if ($LASTEXITCODE) { throw 'Policy test compile failed' }

    # Every call starts a fresh process to avoid reusing the writer's INI cache.
    function Invoke-PolicyProbe {
        & $probe @args
        if ($LASTEXITCODE) { throw "Policy test '$args' failed (exit $LASTEXITCODE) in $root" }
    }
    Invoke-PolicyProbe seed
    Invoke-PolicyProbe check strict denied
    Invoke-PolicyProbe approve strict
    Invoke-PolicyProbe check strict approved
    Invoke-PolicyProbe save compatible
    Invoke-PolicyProbe check compatible denied
    Invoke-PolicyProbe approve compatible
    Invoke-PolicyProbe check compatible approved
    Invoke-PolicyProbe save strict
    Invoke-PolicyProbe check strict denied
    Invoke-PolicyProbe approve strict
    Invoke-PolicyProbe check strict approved

    $approval=Join-Path $root ('userdata\'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value+'\login-approved')
    $bytes=[IO.File]::ReadAllBytes($approval)
    $bytes[0]=$bytes[0] -bxor 1
    [IO.File]::WriteAllBytes($approval,$bytes)
    Invoke-PolicyProbe check strict denied
    Remove-Item -LiteralPath $approval
    Invoke-PolicyProbe check strict denied
    Write-Output 'PASS isolated mode persistence, bidirectional approval invalidation, damaged and missing approval'

    $resolved=(Resolve-Path -LiteralPath $root).ProviderPath
    if ($resolved -eq $root -and (Split-Path -Parent $resolved) -eq $common.DirectoryName) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
} finally {
    $env:Path=$previous
    Pop-Location
}
