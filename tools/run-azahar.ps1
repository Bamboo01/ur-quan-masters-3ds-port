# Deploys uqm.3dsx to Azahar's virtual SD card, boots it, waits, saves a
# screenshot of the emulator window and prints UQM's log.
#
#   powershell -File tools\run-azahar.ps1 [-Seconds 40] [-Screenshot out.png] [-KeepRunning]
#
# Content must already be on the virtual SD (see README.md):
#   %APPDATA%\Azahar\sdmc\3ds\uqm\content\version
#   %APPDATA%\Azahar\sdmc\3ds\uqm\content\packages\uqm-0.8.0-content.uqm
param(
    [int]$Seconds = 40,
    [string]$Screenshot = "$PSScriptRoot\..\build\azahar.png",
    [switch]$KeepRunning
)

$ErrorActionPreference = "Stop"
$azahar = "$env:LOCALAPPDATA\Programs\Azahar\azahar.exe"
$sd = "$env:APPDATA\Azahar\sdmc\3ds\uqm"
$root = Resolve-Path "$PSScriptRoot\.."

Get-Process azahar -ErrorAction SilentlyContinue | Stop-Process -Force
New-Item -ItemType Directory -Force $sd | Out-Null
Copy-Item "$root\uqm.3dsx" "$sd\uqm.3dsx" -Force
Remove-Item "$sd\uqm.log" -ErrorAction SilentlyContinue

$p = Start-Process -FilePath $azahar -ArgumentList "`"$sd\uqm.3dsx`"" -PassThru
Start-Sleep -Seconds $Seconds

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Win32Rect {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
}
"@
[Win32Rect]::SetProcessDPIAware() | Out-Null
$p.Refresh()
if (-not $p.HasExited -and $p.MainWindowHandle -ne [IntPtr]::Zero) {
    # Temporarily make the window topmost (HWND_TOPMOST = -1,
    # SWP_NOMOVE|SWP_NOSIZE = 3) so the screen capture sees it.
    [Win32Rect]::SetWindowPos($p.MainWindowHandle, [IntPtr](-1), 0, 0, 0, 0, 3) | Out-Null
    [Win32Rect]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
    Start-Sleep -Milliseconds 800
    $r = New-Object Win32Rect+RECT
    [Win32Rect]::GetWindowRect($p.MainWindowHandle, [ref]$r) | Out-Null
    $w = $r.Right - $r.Left; $h = $r.Bottom - $r.Top
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
    [Win32Rect]::SetWindowPos($p.MainWindowHandle, [IntPtr](-2), 0, 0, 0, 0, 3) | Out-Null
    New-Item -ItemType Directory -Force (Split-Path $Screenshot) | Out-Null
    $bmp.Save($Screenshot, [System.Drawing.Imaging.ImageFormat]::Png)
    "screenshot: $Screenshot"
} else {
    "azahar exited or has no window"
}

if (-not $KeepRunning) { $p | Stop-Process -Force -ErrorAction SilentlyContinue }

"---- uqm.log ----"
if (Test-Path "$sd\uqm.log") { Get-Content "$sd\uqm.log" } else { "(no log written)" }
