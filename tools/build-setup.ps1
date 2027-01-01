#Requires -Version 7.0
<#
.SYNOPSIS
Wraps VeinExplorer.exe into an installer, build/VeinExplorer-<version>-setup.exe.

.PARAMETER Program
The program to install, made by tools/build.ps1.

.PARAMETER Compiler
ISCC.exe of Inno Setup 6. Found by itself when Inno Setup is installed.
#>
param(
    [string]$Program = 'build/VeinExplorer.exe',
    [string]$Compiler
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$program = [IO.Path]::GetFullPath($Program, $root)
if (-not (Test-Path $program)) { throw "$program was not found. Run tools/build.ps1 -Release first." }

if (-not $Compiler) {
    $places = "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:LOCALAPPDATA\Programs\Inno Setup 6"
    $Compiler = $places | ForEach-Object { "$_\ISCC.exe" } | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Compiler) { throw 'Inno Setup 6 was not found. Get it from https://jrsoftware.org/isdl.php, or give its ISCC.exe as -Compiler.' }

if ((Get-Content "$root/package.blood" -Raw) -notmatch '(?m)^\s*version: "([^"]+)"') { throw 'package.blood has no version.' }
$version = $Matches[1]
$output = Join-Path $root 'build'
& $Compiler /Qp "/DVersion=$version" "/DNumbers=$($version -replace '-.*')" "/DProgram=$program" "/DOutput=$output" "$root/packaging/windows/setup.iss"
if ($LASTEXITCODE) { throw 'The installer could not be made.' }
"Built $output\VeinExplorer-$version-setup.exe"
