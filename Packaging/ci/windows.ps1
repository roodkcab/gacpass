param([string]$Exe, [string]$Expected)
$ErrorActionPreference = 'Stop'
$info = (Get-Item -LiteralPath $Exe).VersionInfo
Write-Output "FileVersion $($info.FileVersion), ProductVersion $($info.ProductVersion)"
if ($info.FileVersion -ne $Expected -or $info.ProductVersion -ne $Expected -or
    "$($info.FileMajorPart).$($info.FileMinorPart).$($info.FileBuildPart)" -ne $Expected -or
    "$($info.ProductMajorPart).$($info.ProductMinorPart).$($info.ProductBuildPart)" -ne $Expected) {
    throw 'Version mismatch'
}
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$tools = Get-Content "$vs\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt" -Raw
$dump = & "$vs\VC\Tools\MSVC\$($tools.Trim())\bin\Hostx64\x64\dumpbin.exe" /dependents $Exe
if ($LASTEXITCODE -ne 0) { throw 'dumpbin failed' }
$dlls = $dump | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^[\w.-]+\.dll$' }
if (!$dlls) { throw 'No imports found' }
Write-Output $dlls
foreach ($dll in $dlls) {
    if ($dll -notmatch '^(advapi32|bcrypt|comctl32|comdlg32|crypt32|d2d1|d3d11|dwmapi|dwrite|dxgi|gdi32|httpapi|imm32|iphlpapi|kernel32|msimg32|ntdll|ole32|oleaut32|rpcrt4|secur32|shell32|shcore|shlwapi|uiautomationcore|user32|usp10|uxtheme|msvfw32|version|winhttp|winmm|windowscodecs|ws2_32|wtsapi32)\.dll$') {
        throw "Unexpected dependency $dll"
    }
}
# GacUI owns its visible window through GodWindow. Process.MainWindowHandle
# only considers unowned windows, so find the visible form for this PID.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class GacPassWindow {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string className, string title);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll")]
    static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);

    public static bool Close(uint pid) {
        IntPtr window = IntPtr.Zero;
        while ((window = FindWindowEx(IntPtr.Zero, window, "VczhWindow", "GacPass")) != IntPtr.Zero) {
            GetWindowThreadProcessId(window, out uint process);
            if (process != pid || !IsWindowVisible(window)) continue;
            const uint WM_CLOSE = 0x0010;
            if (!PostMessage(window, WM_CLOSE, IntPtr.Zero, IntPtr.Zero))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            return true;
        }
        return false;
    }
}
'@
$app = Start-Process -FilePath $Exe -WorkingDirectory (Split-Path $Exe) -PassThru
try {
    for ($i = 0; $i -lt 100; $i++) {
        if ($app.HasExited) { throw "Exited before opening a window ($($app.ExitCode))" }
        if ([GacPassWindow]::Close($app.Id)) {
            if (!$app.WaitForExit(15000)) { throw 'Timeout after WM_CLOSE' }
            if ($app.ExitCode -ne 0) { throw "Abnormal exit ($($app.ExitCode))" }
            Write-Output 'Visible GacPass window opened and closed normally'
            return
        }
        Start-Sleep -Milliseconds 200
    }
    throw 'Timed out waiting for a visible GacPass window'
} finally {
    if (!$app.HasExited) { $app.Kill() }
}
