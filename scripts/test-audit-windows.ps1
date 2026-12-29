# Run from a Visual Studio 2022 x64 Developer PowerShell.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$src = Join-Path $root 'SimpleDrawingApp'
$out = Join-Path ([System.IO.Path]::GetTempPath()) ('atelier-audit-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $out | Out-Null
Push-Location $out
try {
    $sources = @(Get-ChildItem $src -Filter *.cpp | Where-Object Name -ne 'SimpleDrawingApp.cpp' | ForEach-Object FullName)
    $test = Join-Path $root 'tests/AuditRegression.cpp'
    & cl.exe /nologo /std:c++17 /EHsc /utf-8 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 "/I$src" $test $sources /Fe:AuditRegression.exe /link Gdiplus.lib Comctl32.lib Comdlg32.lib Dwmapi.lib Msimg32.lib User32.lib Gdi32.lib Ole32.lib
    if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
    & .\AuditRegression.exe
    if ($LASTEXITCODE -ne 0) { throw 'Audit regression failed' }
} finally {
    Pop-Location
    Remove-Item $out -Recurse -Force
}
