#Requires -Version 7.0
<#
.SYNOPSIS
Makes an installer from VeinExplorer.exe: build/VeinExplorer-<version>-setup.exe.

.PARAMETER Program
The program to install. tools/build.ps1 makes it.

.PARAMETER Compiler
The path of ISCC.exe of Inno Setup 6. If Inno Setup is installed, the script finds it automatically.
#>
param(
    [string]$Program = 'build/VeinExplorer.exe',
    [string]$Compiler
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$program = [IO.Path]::GetFullPath($Program, $root)
if (-not (Test-Path $program)) { throw "Cannot find $program. Run tools/build.ps1 -Release first." }

if (-not $Compiler) {
    $places = "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:LOCALAPPDATA\Programs\Inno Setup 6"
    $Compiler = $places | ForEach-Object { "$_\ISCC.exe" } | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Compiler) { throw 'Cannot find Inno Setup 6. Download it from https://jrsoftware.org/isdl.php, or use -Compiler with the path of ISCC.exe.' }

if ((Get-Content "$root/package.blood" -Raw) -notmatch '(?m)^\s*version: "([^"]+)"') { throw 'package.blood does not contain a version.' }
$version = $Matches[1]
$output = Join-Path $root 'build'
& $Compiler /Qp "/DVersion=$version" "/DNumbers=$($version -replace '-.*')" "/DProgram=$program" "/DOutput=$output" "$root/packaging/windows/setup.iss"
if ($LASTEXITCODE) { throw 'Cannot make the installer.' }
"Built $output\VeinExplorer-$version-setup.exe"
