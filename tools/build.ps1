#Requires -Version 7.0
<#
.SYNOPSIS
Builds VeinExplorer.exe with the Open dialog inside it.

.DESCRIPTION
`blood build` makes the program. The Open dialog that other programs load is a separate DLL, one
for 64-bit and one for 32-bit programs, so this compiles those and puts them inside the exe.
A plain `blood build` works too, but then "Use for Open dialogs" can't be switched on.

.PARAMETER Out
Where the program goes. Defaults to build/VeinExplorer.exe.

.PARAMETER Release
Passes --release to blood build.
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
if (-not (Test-Path $clang)) { throw 'clang was not found. Install LLVM, or set BLOOD_CC to clang.exe.' }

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
    if ($LASTEXITCODE) { throw 'blood build failed.' }

    Add-Type -Namespace Vein -Name Res -MemberDefinition @'
[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)]
public static extern IntPtr BeginUpdateResourceW(string file, bool clear);
[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)]
public static extern bool UpdateResourceW(IntPtr h, IntPtr type, string name, ushort language, byte[] data, int size);
[DllImport("kernel32", SetLastError = true)]
public static extern bool EndUpdateResourceW(IntPtr h, bool discard);
'@
    $h = [Vein.Res]::BeginUpdateResourceW("$work/VeinExplorer.exe", $false)
    if ($h -eq 0) { throw 'The exe could not be opened to add the DLLs.' }
    foreach ($name in $dlls.Keys) {
        $data = [IO.File]::ReadAllBytes("$work/$name.dll")
        if (-not [Vein.Res]::UpdateResourceW($h, 10, $name, 0, $data, $data.Length)) { throw "$name could not be added." }
    }
    if (-not [Vein.Res]::EndUpdateResourceW($h, $false)) { throw 'The exe could not be saved.' }
    Move-Item "$work/VeinExplorer.exe" $out -Force
    "Built $out"
} finally { Pop-Location }
