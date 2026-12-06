# Build WERHandler.dll proxy directly with cl (no vcvars needed).
# Requires MSVC toolchain + Windows SDK.

$ErrorActionPreference = "Stop"

$VSROOT  = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
$SDK     = "C:\Program Files (x86)\Windows Kits\10"

$msvc = Get-ChildItem "$VSROOT\VC\Tools\MSVC" -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1
if (-not $msvc) { throw "MSVC toolchain not found" }
$VCTOOLS = $msvc.FullName

$sdkdir = Get-ChildItem "$SDK\Include" -Directory -ErrorAction SilentlyContinue |
          Sort-Object Name -Descending | Select-Object -First 1
if (-not $sdkdir) { throw "Windows SDK not found" }
$SDKVER = $sdkdir.Name

Write-Host ("MSVC : " + $VCTOOLS) -ForegroundColor Cyan
Write-Host ("SDK  : " + $SDKVER)  -ForegroundColor Cyan

$env:PATH    = ($VCTOOLS + "\bin\Hostx64\x64;" + $env:PATH)
$env:INCLUDE = ($VCTOOLS + "\include;" +
                $SDK + "\Include\" + $SDKVER + "\ucrt;" +
                $SDK + "\Include\" + $SDKVER + "\um;" +
                $SDK + "\Include\" + $SDKVER + "\shared;" +
                $SDK + "\Include\" + $SDKVER + "\winrt")
$env:LIB     = ($VCTOOLS + "\lib\x64;" +
                $SDK + "\Lib\" + $SDKVER + "\ucrt\x64;" +
                $SDK + "\Lib\" + $SDKVER + "\um\x64")

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$out  = Join-Path $root "build"
New-Item -ItemType Directory -Force -Path $out | Out-Null

Push-Location $out
try {
    Write-Host ""
    Write-Host "[1/2] compiling werhandler_proxy.cpp" -ForegroundColor Yellow
    $src = Join-Path $root "src\werhandler_proxy.cpp"
    & cl.exe /nologo /LD /EHsc /std:c++20 /O2 /W3 /utf-8 /DWIN32_LEAN_AND_MEAN `
             $src /Fe:WERHandler.dll `
             /link /DLL /SUBSYSTEM:WINDOWS /MACHINE:X64 kernel32.lib user32.lib
    if ($LASTEXITCODE -ne 0) { throw ("compile failed, exit=" + $LASTEXITCODE) }

    Write-Host ""
    Write-Host "[2/2] checking exports" -ForegroundColor Yellow
    & dumpbin.exe /exports WERHandler.dll |
        Select-String -Pattern "initWERHandler|OutOfProcess" |
        ForEach-Object { "  " + $_.Line.Trim() }

    $dll = Join-Path $out "WERHandler.dll"
    if (-not (Test-Path $dll)) { throw "WERHandler.dll not produced" }
    Write-Host ""
    Write-Host ("OK -> " + $dll) -ForegroundColor Green
    Write-Host ("size: " + (Get-Item $dll).Length + " bytes")
}
finally {
    Pop-Location
}
