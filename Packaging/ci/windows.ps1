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
foreach ($dll in $dlls) {
    Write-Output $dll
    if ($dll -notmatch '^(advapi32|bcrypt|comctl32|comdlg32|crypt32|d2d1|d3d11|dwmapi|dwrite|dxgi|gdi32|httpapi|imm32|iphlpapi|kernel32|msimg32|ntdll|ole32|oleaut32|rpcrt4|secur32|shell32|shcore|shlwapi|uiautomationcore|user32|usp10|uxtheme|vfw32|version|winhttp|winmm|windowscodecs|ws2_32|wtsapi32)\.dll$') {
        throw "Unexpected dependency $dll"
    }
}
$app = Start-Process -FilePath $Exe -WorkingDirectory (Split-Path $Exe) -PassThru
try {
    for ($i = 0; $i -lt 100 -and !$app.HasExited -and ($app.MainWindowHandle -eq [IntPtr]::Zero); $i++) {
        Start-Sleep -Milliseconds 200
        $app.Refresh()
    }
    if ($app.HasExited -or ($app.MainWindowHandle -eq [IntPtr]::Zero) -or !$app.CloseMainWindow()) { throw 'No window to close' }
    if (!$app.WaitForExit(15000) -or $app.ExitCode -ne 0) { throw 'Abnormal exit' }
    Write-Output 'Window opened and closed normally'
} finally {
    if (!$app.HasExited) { $app.Kill() }
}
