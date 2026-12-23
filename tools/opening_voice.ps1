# Produce voice stems through local SAPI. The destination is a file stream, never a speaker.
$ErrorActionPreference = "Stop"
$dir = Join-Path (Split-Path $PSScriptRoot -Parent) 'build\opening'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$voice = New-Object -ComObject SAPI.SpVoice
$zira = $voice.GetVoices("Name=Microsoft Zira Desktop")
if ($zira.Count -lt 1) {throw "Microsoft Zira Desktop (en-US) is required."}
$voice.Voice = $zira.Item(0)
$voice.Rate = -1
$words = "System online.", "Access granted.", "Welcome to First Light."
for ($i=0; $i -lt $words.Length; ++$i) {
    $file = New-Object -ComObject SAPI.SpFileStream
    $file.Format.Type = 22 # 22.05 kHz 16 bit mono
    $file.Open((Join-Path $dir "speech$i.wav"),3,$false)
    try {
        $voice.AudioOutputStream = $file
        $null = $voice.Speak($words[$i],0)
    } finally { $file.Close() }
}
