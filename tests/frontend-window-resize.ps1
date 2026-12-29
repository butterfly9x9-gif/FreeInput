param([string]$Runtime)
$ErrorActionPreference='Stop'
Add-Type @"
using System;using System.Runtime.InteropServices;
public static class ResizeProbe {
 [StructLayout(LayoutKind.Sequential)]public struct Rect{public int L,T,R,B;}
 [DllImport("user32.dll")]public static extern bool GetWindowRect(IntPtr w,out Rect r);
 [DllImport("user32.dll")]public static extern IntPtr SendMessage(IntPtr w,int m,IntPtr wp,IntPtr lp);
 [DllImport("user32.dll")]public static extern uint GetDpiForWindow(IntPtr w);
 [DllImport("user32.dll")]public static extern uint GetWindowThreadProcessId(IntPtr w,out uint p);
 public delegate bool EnumProc(IntPtr w,IntPtr p);
 [DllImport("user32.dll")]public static extern bool EnumWindows(EnumProc f,IntPtr p);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)]public static extern int GetWindowText(IntPtr w,System.Text.StringBuilder text,int size);
 public static IntPtr Find(uint id){IntPtr result=IntPtr.Zero;EnumWindows((w,p)=>{uint pid;GetWindowThreadProcessId(w,out pid);var title=new System.Text.StringBuilder(256);GetWindowText(w,title,256);if(pid==id&&title.ToString().StartsWith("FreeInput")){result=w;return false;}return true;},IntPtr.Zero);return result;}
}
"@
$process=Start-Process -FilePath (Join-Path $Runtime 'Mapper.Frontend.exe') -ArgumentList '--mapping-ui-test' -PassThru -WindowStyle Hidden
try {
 $window=[IntPtr]::Zero
 for($i=0;$i -lt 40;$i++){Start-Sleep -Milliseconds 250;$window=[ResizeProbe]::Find($process.Id);if($window -ne [IntPtr]::Zero){break}}
 if($window -eq [IntPtr]::Zero){throw 'No test window'}
 Start-Sleep -Seconds 2
 $rect=New-Object ResizeProbe+Rect
 [void][ResizeProbe]::GetWindowRect($window,[ref]$rect)
 $mx=[int](($rect.L+$rect.R)/2);$my=[int](($rect.T+$rect.B)/2)
 $points=@(@(($rect.L+2),$my,10),@(($rect.R-3),$my,11),@($mx,($rect.T+2),12),@($mx,($rect.B-3),15),@(($rect.L+2),($rect.T+2),13),@(($rect.R-3),($rect.T+2),14),@(($rect.L+2),($rect.B-3),16),@(($rect.R-3),($rect.B-3),17))
 foreach($point in $points){$packed=([int64]$point[1] -shl 16) -bor ([int64]$point[0] -band 65535);$hit=[ResizeProbe]::SendMessage($window,0x84,[IntPtr]::Zero,[IntPtr]$packed).ToInt32();if($hit -ne $point[2]){throw "Resize edge expected $($point[2]), got $hit"}}
 $memory=[Runtime.InteropServices.Marshal]::AllocHGlobal(40)
 try {for($i=0;$i -lt 40;$i+=4){[Runtime.InteropServices.Marshal]::WriteInt32($memory,$i,0)};[void][ResizeProbe]::SendMessage($window,0x24,[IntPtr]::Zero,$memory);$w=[Runtime.InteropServices.Marshal]::ReadInt32($memory,24);$h=[Runtime.InteropServices.Marshal]::ReadInt32($memory,28);$scale=[ResizeProbe]::GetDpiForWindow($window)/96; if($w -lt 1100*$scale-2 -or $h -lt 960*$scale-2){throw "Minimum tracking size invalid: $w x $h"};Write-Output "RESIZE_PASS: eight edges/corners, minimum $w x $h physical pixels at DPI scale $scale"}finally{[Runtime.InteropServices.Marshal]::FreeHGlobal($memory)}
}finally{if(!$process.HasExited){[void]$process.CloseMainWindow();if(!$process.WaitForExit(5000)){$process.Kill()}}}
