#Requires -Version 7.0
<#
.SYNOPSIS
Builds VeinExplorer.exe, which contains the Open dialog.

.DESCRIPTION
`blood build` makes the program. Other programs load the Open dialog from a DLL. There is one DLL for
64-bit programs and one for 32-bit programs. This script compiles the DLLs and puts them into the exe.
A plain `blood build` also works, but then you cannot set "Use for file dialogs" to on.

.PARAMETER Out
The path of the program. The default is build/VeinExplorer.exe.

.PARAMETER Release
Sends --release to blood build.
#>
param(
    [string]$Out = 'build/VeinExplorer.exe',
    [switch]$Release
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$out = [IO.Path]::GetFullPath($Out, $root)
$work = Join-Path $root 'build/dialog'
New-Item -ItemType Directory -Force $work, (Split-Path $out) | Out-Null

$clang = $env:BLOOD_CC
if (-not $clang) { $clang = (Get-Command clang -ErrorAction Ignore)?.Source }
if (-not $clang) { $clang = "$env:ProgramFiles\LLVM\bin\clang.exe" }
if (-not (Test-Path $clang)) { throw 'Cannot find clang. Install LLVM, or set BLOOD_CC to the path of clang.exe.' }

Push-Location $root
try {
    $dlls = [ordered]@{ DIALOG64 = 'x86_64'; DIALOG32 = 'i686' }
    foreach ($name in $dlls.Keys) {
        & $clang "--target=$($dlls[$name])-pc-windows-msvc" -std=c23 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -DCOBJMACROS `
            -fms-runtime-lib=static -shared win/dialog/vein_dialog.c -o "$work/$name.dll" `
            -lole32 -lshell32 -lshlwapi -luser32 -luuid -ladvapi32 '-Wl,/DEF:win/dialog/vein_dialog.def' '-Wl,/Brepro'
        if ($LASTEXITCODE) { throw "The $name DLL did not compile." }
    }

    [string[]]$options = if ($Release) { '--release' } else { @() }
    blood build @options -o "$work/VeinExplorer.exe"
    if ($LASTEXITCODE) { throw 'blood build was not successful.' }

    Add-Type -Namespace Vein -Name Res -MemberDefinition @'
[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)]
public static extern IntPtr BeginUpdateResourceW(string file, bool clear);
[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)]
public static extern bool UpdateResourceW(IntPtr h, IntPtr type, string name, ushort language, byte[] data, int size);
[DllImport("kernel32", SetLastError = true)]
public static extern bool EndUpdateResourceW(IntPtr h, bool discard);
'@
    $h = [Vein.Res]::BeginUpdateResourceW("$work/VeinExplorer.exe", $false)
    if ($h -eq 0) { throw 'Cannot open the exe to add the DLLs.' }
    foreach ($name in $dlls.Keys) {
        $data = [IO.File]::ReadAllBytes("$work/$name.dll")
        if (-not [Vein.Res]::UpdateResourceW($h, 10, $name, 0, $data, $data.Length)) { throw "Cannot add $name." }
    }
    if (-not [Vein.Res]::EndUpdateResourceW($h, $false)) { throw 'Cannot save the exe.' }
    Move-Item "$work/VeinExplorer.exe" $out -Force
    "Built $out"
} finally { Pop-Location }
