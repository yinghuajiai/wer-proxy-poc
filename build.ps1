# Build WERHandler.dll proxy directly with cl (no vcvars needed).
# Requires MSVC toolchain + Windows SDK.

$ErrorActionPreference = "Stop"

function Find-Sdk {
    foreach ($root in @("${env:ProgramFiles(x86)}\Windows Kits\10",
                        "C:\Program Files\Windows Kits\10",
                        "${env:ProgramFiles}\Windows Kits\10")) {
        if (Test-Path "$root\Include") { return $root }
    }
    return $null
}
$SDK = Find-Sdk
if (-not $SDK) { throw "Windows SDK not found" }

# 用 vswhere 找 MSVC 安装位置 —— 本地通常是 BuildTools，GitHub Actions 上是
# Enterprise，硬编码其中任何一个都会在另一个环境里失败。
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $VSROOT = & $vswhere -latest -products * `
                          -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
                          -property installationPath 2>$null | Select-Object -First 1
}
if (-not $VSROOT) {
    # 兜底：常见安装位置
    foreach ($c in @("${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools",
                     "${env:ProgramFiles}\Microsoft Visual Studio\2022\Enterprise",
                     "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community",
                     "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional")) {
        if (Test-Path "$c\VC\Tools\MSVC") { $VSROOT = $c; break }
    }
}
if (-not $VSROOT) { throw "Visual Studio (with C++ tools) not found" }

$msvc = Get-ChildItem "$VSROOT\VC\Tools\MSVC" -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1
if (-not $msvc) { throw "MSVC toolchain not found under $VSROOT" }
$VCTOOLS = $msvc.FullName

$sdkdir = Get-ChildItem "$SDK\Include" -Directory -ErrorAction SilentlyContinue |
          Where-Object { $_.Name -match '^\d+\.\d+\.\d+\.\d+$' } |
          Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $sdkdir) { throw "Windows SDK version directory not found under $SDK\Include" }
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
