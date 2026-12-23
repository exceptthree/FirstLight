# Rebuild all original FirstLight Optics media on Windows. The reference files,
# previous demo, video selection, Windows login settings and volume are untouched.
# Requires OpenGL 4.3, SAPI Zira, Python with numpy, scipy, soundfile, opencv-python,
# pycairo, fonttools, moderngl and imageio-ffmpeg. -MixOnly reuses existing renders.
param([string]$Python='python', [switch]$MixOnly)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $ff = & $Python -c "import imageio_ffmpeg;print(imageio_ffmpeg.get_ffmpeg_exe())"
    if($LASTEXITCODE){throw 'Missing imageio-ffmpeg'}
    function Invoke-OpticsMedia([string[]]$Arguments) {
        & $ff -hide_banner -loglevel error -y @Arguments
        if($LASTEXITCODE){throw 'Could not produce media file'}
    }
    $movie='media\FirstLight-Optics.mp4'
    $draft='build\opening'
    $clean='media\FirstLight-Optics-Instrumental.mp4'
    $small='media\FirstLight-Optics-1600.mp4'
    New-Item -ItemType Directory -Path 'media',$draft -Force | Out-Null
    & .\tools\opening_voice.ps1
    & $Python .\tools\opening_sound.py
    if ($LASTEXITCODE){throw 'Sound design failed'}
    & $Python .\tools\opening_mix.py
    if ($LASTEXITCODE){throw 'Voice mix failed'}
    if(-not $MixOnly){
        & $Python .\tools\opening_render.py --hero
        if ($LASTEXITCODE){throw '3D render failed'}
        & $Python .\tools\opening.py --encode
        if ($LASTEXITCODE){throw 'Video render failed'}
    } else {
        Invoke-OpticsMedia @('-i',$movie,'-i',"$draft\opening.wav",'-map','0:v','-map','1:a','-c:v','copy','-c:a','aac','-b:a','256k','-movflags','+faststart',"$draft\with-audio.mp4")
        Move-Item -LiteralPath "$draft\with-audio.mp4" -Destination $movie -Force
    }
    Invoke-OpticsMedia @('-i',$movie,'-i',"$draft\bed.wav",'-map','0:v','-map','1:a','-c:v','copy','-c:a','aac','-b:a','256k','-movflags','+faststart','-metadata','title=FIRSTLIGHT / Optical Systems - Instrumental',$clean)
    Invoke-OpticsMedia @('-i',$movie,'-vf','scale=1600:1000:flags=lanczos','-c:v','libx264','-preset','fast','-threads','8','-crf','16','-c:a','copy','-movflags','+faststart','-metadata','title=FIRSTLIGHT / Optical Systems - Compact',$small)
    Invoke-OpticsMedia @('-i',$movie,'-filter:v',"select='eq(n,30)+eq(n,77)+eq(n,154)+eq(n,243)',scale=720:450:flags=lanczos,tile=2x2:padding=3:color=0xfaf9f7",'-frames:v','1','-q:v','2','docs\FirstLight-Optics-preview.jpg')
    Invoke-OpticsMedia @('-i',$movie,'-frames:v','1','-update','1','docs\FirstLight-Optics-first.png')
    Get-Item -LiteralPath $movie,$small,$clean |Select-Object Name,Length
} finally {Pop-Location}
