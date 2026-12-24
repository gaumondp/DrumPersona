# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Run the Windows installer (tools/package/windows.sh builds it) silently, for the current user, and check
# that /FORMATS= installs only the formats it names, leaves the other as it was, refuses a format it does
# not know, and that the uninstaller removes whatever is there. Windows only: the release workflow runs it
# on the installer it has just built.
#
# Usage: pwsh tools/package/test_windows_installer.ps1 <path to DrumPersona-<version>-Windows-x64.exe>
param([Parameter(Mandatory = $true)][string]$Installer)
$ErrorActionPreference = 'Stop'

$common = Join-Path $env:LOCALAPPDATA 'Programs\Common'
$vst3 = Join-Path $common 'VST3\DrumPersona.vst3'
$clap = Join-Path $common 'CLAP\DrumPersona.clap'

function Fail($message) { throw "FAIL: $message" }

function Install([string]$formats) {
    $arguments = @('/S', '/CurrentUser')
    if ($formats) { $arguments += "/FORMATS=$formats" }
    return (Start-Process -FilePath $Installer -ArgumentList $arguments -Wait -PassThru).ExitCode
}

function Uninstall {
    $dir = (Get-ItemProperty 'HKCU:\Software\DrumPersona').InstallDir
    # _?= keeps the uninstaller where it is, so that -Wait waits for it (it copies itself away otherwise).
    $code = (Start-Process -FilePath (Join-Path $dir 'Uninstall.exe') -ArgumentList @('/CurrentUser', '/S', "_?=$dir") `
        -Wait -PassThru).ExitCode
    if ($code -ne 0) { Fail "the uninstaller returned $code" }
}

function Expect([bool]$haveVst3, [bool]$haveClap, [string]$what) {
    if ((Test-Path $vst3) -ne $haveVst3) { Fail "$what : VST3 is $(if ($haveVst3) { 'missing' } else { 'there' })" }
    if ((Test-Path $clap) -ne $haveClap) { Fail "$what : CLAP is $(if ($haveClap) { 'missing' } else { 'there' })" }
}

if (Test-Path $vst3) { Fail "a DrumPersona VST3 is already installed here: remove it first" }
if (Test-Path $clap) { Fail "a DrumPersona CLAP is already installed here: remove it first" }

try {
    if ((Install 'clap') -ne 0) { Fail 'install /FORMATS=clap failed' }
    Expect $false $true '/FORMATS=clap'

    # The other format is added, and the one already there is left as it was.
    if ((Install 'vst3') -ne 0) { Fail 'install /FORMATS=vst3 failed' }
    Expect $true $true '/FORMATS=vst3 after clap'
    Uninstall
    Expect $false $false 'uninstall'

    if ((Install '') -ne 0) { Fail 'install with no /FORMATS failed' }
    Expect $true $true 'no /FORMATS: both'
    Uninstall

    if ((Install 'vst3,clap') -ne 0) { Fail 'install /FORMATS=vst3,clap failed' }
    Expect $true $true '/FORMATS=vst3,clap'
    Uninstall

    if ((Install 'vst2') -eq 0) { Fail 'an unknown format was accepted' }
    Expect $false $false '/FORMATS=vst2: nothing may be installed'
}
finally {
    if (Test-Path 'HKCU:\Software\DrumPersona') { Uninstall }
}
Write-Output 'windows-installer: ok'
