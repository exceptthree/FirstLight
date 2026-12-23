# Run against a disposable, freshly extracted portable copy.
param([Parameter(Mandatory)][string]$AppRoot,[switch]$ViewOnly)
$ErrorActionPreference='Stop'
$AppRoot=(Resolve-Path -LiteralPath $AppRoot).Path
$test=(Resolve-Path -LiteralPath "$PSScriptRoot\..\build").Path+'\'
if (!$AppRoot.StartsWith($test,[StringComparison]::OrdinalIgnoreCase)) {throw 'Use a private build copy for UI checks'}
$dir=Join-Path $AppRoot ('userdata\'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
$exe=Join-Path $AppRoot 'FirstLight.exe'
$before=(Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -ErrorAction SilentlyContinue).Shell
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public class FLWindow {
    public delegate bool Find(IntPtr w,IntPtr p);
    [DllImport("user32")] public static extern bool EnumWindows(Find callback, IntPtr p);
    [DllImport("user32")] public static extern UInt32 GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr w,StringBuilder name,int count);
    [DllImport("user32")] public static extern IntPtr SendMessageW(IntPtr w,int id,IntPtr wp,IntPtr lp);
    [DllImport("user32")] public static extern bool GetClientRect(IntPtr w,out Rect rect);

    [DllImport("user32")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr dpi);
    public struct Rect {public int l,t,w,h;}
    public static IntPtr Own(int id) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((w,p)=>{int pid;
            GetWindowThreadProcessId(w,out pid);
            if(id!=pid) return true;
            var name=new StringBuilder(250);GetClassName(w,name,250);
            if(name.ToString().StartsWith("FirstLight.Settings.")){found=w;return false;}
            return true;
        },IntPtr.Zero);
        return found;
    }
}
'@

function Invoke-FirstLightClick([int]$x,[int]$y) {
    $pt=([int]($x*$rect.w/1056)) + (([int]($y*$rect.h/646)) -shl 16)
    [FLWindow]::SendMessageW($h,0x201,1,$pt)|Out-Null
    [FLWindow]::SendMessageW($h,0x202,0,$pt)|Out-Null
}
$old=[FLWindow]::SetThreadDpiAwarenessContext(-4)
$app=Start-Process -WindowStyle Hidden -FilePath $exe -WorkingDirectory $AppRoot -PassThru
try {
    for($i=0;$i -lt 120;$i++){
        $h=[FLWindow]::Own($app.Id)
        if($h -ne [IntPtr]::Zero -and (Test-Path -Path "$dir\frame*.bgra")){break}
        Start-Sleep -Milliseconds 100
    }
    if($h -eq [IntPtr]::Zero){throw 'No FirstLight window'}
    Start-Sleep -Milliseconds 900
    $rect=[FLWindow+Rect]::new();[FLWindow]::GetClientRect($h,[ref]$rect)|Out-Null
    "Client $($rect.w) x $($rect.h)"
    if($rect.w -lt 1 -or $rect.h -lt 1){throw 'Missing client area'}
    if(!$ViewOnly){
        $ini=Join-Path $dir 'FirstLight.ini'
        if(!(Test-Path -LiteralPath $ini)){throw 'No playback config'}
        Invoke-FirstLightClick 860 204
        Invoke-FirstLightClick 860 266
        Invoke-FirstLightClick 956 346
        $cfg=Get-Content -LiteralPath $ini -Raw
        if($cfg -notmatch 'Volume=50' -or $cfg -notmatch 'Fade=750' -or $cfg -notmatch 'Fill=0'){throw "Saving settings failed $cfg"}
        Invoke-FirstLightClick 985 117
        $cfg=Get-Content -LiteralPath $ini -Raw
        if($cfg -notmatch 'Volume=25' -or $cfg -notmatch 'Fade=500' -or $cfg -notmatch 'Fill=1'){throw "Reset failed $cfg"}
        Invoke-FirstLightClick 864 35
        # Esc dismisses the help sheet instead of closing the main window.
        [FLWindow]::SendMessageW($h,0x100,27,0)|Out-Null
        if(!$app.HasExited){'PASS volume, fade, fit, reset and help commands'}
    }
}finally {
    if($h){[FLWindow]::SendMessageW($h,0x10,0,0)|Out-Null}
    [FLWindow]::SetThreadDpiAwarenessContext($old)|Out-Null
}
if(!$app.WaitForExit(3000) -or $app.ExitCode){throw "Window exit failed $($app.ExitCode)"}
if((Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -ErrorAction SilentlyContinue).Shell -ne $before){throw 'Shell changed'}
'PASS UI startup, close, unchanged login settings'
