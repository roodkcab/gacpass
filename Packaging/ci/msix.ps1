#Requires -PSEdition Desktop
# Build the unsigned Store package. Runs in Windows PowerShell, where the Appx and PKI modules load natively.
# -SelfTest installs a temporarily signed copy and needs an elevated session without GacPass data or registrations.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$SelfTest
)
$ErrorActionPreference = 'Stop'

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$(Split-Path $Tool -Leaf) failed ($LASTEXITCODE)" }
}

function Wait-Until([string]$What, [scriptblock]$Ready) {
    for ($i = 0; $i -lt 150; $i++) {
        if (& $Ready) { return }
        Start-Sleep -Milliseconds 200
    }
    throw "Timed out waiting for $What"
}

function Start-Alias([string]$Alias, [string]$Arguments) {
    $info = New-Object Diagnostics.ProcessStartInfo $Alias, $Arguments
    $info.UseShellExecute = $false
    $info.RedirectStandardError = $true
    [Diagnostics.Process]::Start($info)
}

function Test-Package([string]$Package, [xml]$Manifest, [string]$Work, [string]$SignTool) {
    $identity = $Manifest.Package.Identity
    $key = 'HKCU:\Software\Microsoft\Edge\NativeMessagingHosts\com.unifs.gacpass'
    $data = "$env:LOCALAPPDATA\GacPass"
    $hostJson = "$data\com.unifs.gacpass.json"
    # The cleanup below deletes all of these, so never start with a real installation in place.
    if ((Test-Path $data) -or (Test-Path $key) -or (Get-AppxPackage -Name $identity.Name)) {
        throw 'The self-test needs an account without GacPass data, browser registration or package'
    }
    # Exercise the default data directory.
    $env:GACPASS_HOME = $null
    try {
        $signed = "$Work\signed.msix"
        Copy-Item -LiteralPath $Package $signed
        $cert = New-SelfSignedCertificate -Type Custom -Subject $identity.Publisher -KeyUsage DigitalSignature `
            -CertStoreLocation Cert:\CurrentUser\My `
            -TextExtension '2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}'
        Export-Certificate -Cert $cert -FilePath "$Work\test.cer" | Out-Null
        Import-Certificate -FilePath "$Work\test.cer" -CertStoreLocation Cert:\LocalMachine\TrustedPeople | Out-Null
        Invoke-Tool $SignTool @('sign', '/fd', 'SHA256', '/sha1', $cert.Thumbprint, $signed)
        Add-AppxPackage -Path $signed
        $installed = Get-AppxPackage -Name $identity.Name
        if (!(Test-Path "$($installed.InstallLocation)\licenses\quirc.txt")) { throw 'Missing quirc license' }
        $family = $installed.PackageFamilyName
        $aliases = "$env:LOCALAPPDATA\Microsoft\WindowsApps"

        # The alias passes arguments, standard error and the exit code through.
        $cli = Start-Alias "$aliases\gacpass.exe" '--help'
        $message = $cli.StandardError.ReadToEndAsync()
        if (!$cli.WaitForExit(30000)) { $cli.Kill(); throw 'The command line did not exit' }
        if ($cli.ExitCode -ne 2 -or $message.Result -notlike 'Usage:*--verify-import*') {
            throw "Unexpected command line result ($($cli.ExitCode)): $($message.Result)"
        }
        Write-Output 'Execution alias: arguments, output and exit code OK'

        # This session is outside the package, so it only sees the value if the write is not virtualized.
        Invoke-CommandInDesktopPackage -PackageFamilyName $family -AppId $Manifest.Package.Applications.Application.Id `
            -Command "$env:SystemRoot\System32\reg.exe" `
            -Args "add `"$($key.Replace(':', ''))`" /ve /t REG_SZ /d `"$hostJson`" /f"
        Wait-Until 'the registry value written inside the package' {
            (Test-Path $key) -and (Get-Item $key).GetValue('') -eq $hostJson
        }
        Write-Output 'Registry: written to the real HKCU'

        # GacPass finds that registration at startup and refreshes its files in the data directory.
        $app = Start-Alias "$aliases\gacpass.exe" ''
        Wait-Until 'GacPass to write its data directory' {
            if ($app.HasExited) { throw "GacPass exited early ($($app.ExitCode))" }
            Test-Path $hostJson
        }
        if (Test-Path "$env:LOCALAPPDATA\Packages\$family\LocalCache\Local\GacPass") {
            throw 'The data directory was virtualized'
        }
        $path = (Get-Content $hostJson -Raw -Encoding UTF8 | ConvertFrom-Json).path
        if ($path -ne "$aliases\$family\gacpass.exe") { throw "Unexpected native messaging host: $path" }
        $app.Kill()
        $app.WaitForExit()
        Write-Output 'Data: written to the real LOCALAPPDATA, browsers use the alias'

        $before = (Get-ChildItem $data -Recurse -File).FullName
        Remove-AppxPackage -Package $installed.PackageFullName
        if (Get-AppxPackage -Name $identity.Name) { throw 'The package is still installed' }
        $after = (Get-ChildItem $data -Recurse -File).FullName
        if (Compare-Object $before $after) { throw 'Uninstalling changed the data directory' }
        Write-Output "Uninstall: all $($before.Count) data files kept"
    } catch {
        # An error during cleanup would replace this one.
        Write-Host "Self-test failed: $_"
        throw
    } finally {
        if ($app -and !$app.HasExited) { $app.Kill(); $app.WaitForExit() }
        Get-AppxPackage -Name $identity.Name | Remove-AppxPackage
        if ($cert) {
            Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)" -DeleteKey
            $trusted = "Cert:\LocalMachine\TrustedPeople\$($cert.Thumbprint)"
            if (Test-Path $trusted) { Remove-Item $trusted }
        }
        foreach ($item in $key, $data) {
            if (Test-Path $item) { Remove-Item $item -Recurse -Force }
        }
    }
}

$root = (Resolve-Path "$PSScriptRoot\..\..").Path
if ((Get-Content "$root\CMakeLists.txt" -Raw -Encoding UTF8) -notmatch 'project\(GacPass VERSION (\d+\.\d+)\.(\d+) ') {
    throw 'Cannot read the version from CMakeLists.txt'
}
$short = $Matches[1]
$version = "$short.$($Matches[2]).0"
$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" |
    Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1 -ExpandProperty DirectoryName
if (!$sdk) { throw 'Windows SDK not found' }

$work = "$root\out\msix-$PID"
$stage = "$work\stage"
New-Item -ItemType Directory "$stage\licenses" | Out-Null
try {
    $manifest = (Get-Content "$root\Packaging\msix\AppxManifest.xml.in" -Raw -Encoding UTF8).Replace('@MSIX_VERSION@', $version)
    [IO.File]::WriteAllText("$stage\AppxManifest.xml", $manifest)
    Copy-Item "$root\Packaging\msix\Assets" $stage -Recurse

    # Windows only picks the scale and target size variants of the icons through resources.pri.
    # Without the packaging element, all variants stay in this one file instead of separate resource packages.
    Invoke-Tool "$sdk\makepri.exe" @('createconfig', '/cf', "$work\priconfig.xml", '/dq', 'en-US')
    [xml]$config = Get-Content "$work\priconfig.xml" -Raw
    $config.resources.RemoveChild($config.resources.SelectSingleNode('packaging')) | Out-Null
    $config.Save("$work\priconfig.xml")
    Invoke-Tool "$sdk\makepri.exe" @('new', '/pr', $stage, '/cf', "$work\priconfig.xml", '/of', "$stage\resources.pri")

    Copy-Item -LiteralPath $Exe "$stage\GacPass.exe"
    Copy-Item "$root\LICENSE.md", "$root\ThirdParty\licenses\*" "$stage\licenses"
    New-Item -ItemType Directory $OutDir -Force | Out-Null
    $package = "$((Resolve-Path $OutDir).Path)\GacPass-$short-windows-x64.msix"
    Invoke-Tool "$sdk\makeappx.exe" @('pack', '/o', '/d', $stage, '/p', $package)
    if ($SelfTest) { Test-Package $package $manifest $work "$sdk\signtool.exe" }
    Write-Output "Unsigned Store package: $package"
} finally {
    Remove-Item $work -Recurse -Force
}
