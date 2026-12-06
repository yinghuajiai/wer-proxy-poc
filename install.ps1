# WERHandler.dll 代理安装脚本（PoC）
# 用法：在游戏 Content 目录的上级运行
#   .\install.ps1 -ContentDir "D:\Minecraft\Minecraft for Windows\Content"

param(
    [Parameter(Mandatory=$true)][string]$ContentDir,
    [string]$ProxyDll = ".\build\windows\x64\release\WERHandler.dll",
    [string]$ModDll   = "..\ForceCloseOreUI-windows\build\windows\x64\release\ForceCloseOreUI.dll"
)

$ErrorActionPreference = "Stop"
$ContentDir = (Resolve-Path $ContentDir).Path

Write-Host "目标目录: $ContentDir" -ForegroundColor Cyan

$target = Join-Path $ContentDir "WERHandler.dll"
$orig   = Join-Path $ContentDir "WERHandler_orig.dll"

# 1. 备份并改名（只做一次）
if (-not (Test-Path $orig)) {
    if (-not (Test-Path $target)) { throw "找不到 $target，目录不对？" }
    Copy-Item $target $orig
    Write-Host "原文件已改名备份 -> WERHandler_orig.dll" -ForegroundColor Green
} else {
    Write-Host "WERHandler_orig.dll 已存在，跳过备份" -ForegroundColor Yellow
}

# 2. 放代理
if (-not (Test-Path $ProxyDll)) { throw "找不到代理 DLL: $ProxyDll（先构建）" }
Copy-Item $ProxyDll $target -Force
Write-Host "代理已安装 -> WERHandler.dll" -ForegroundColor Green

# 3. 放 mod
if (Test-Path $ModDll) {
    Copy-Item $ModDll (Join-Path $ContentDir "ForceCloseOreUI.dll") -Force
    Write-Host "mod 已安装 -> ForceCloseOreUI.dll" -ForegroundColor Green
} else {
    Write-Host "跳过 mod（没找到 $ModDll）" -ForegroundColor Yellow
}

Write-Host ""
Write-Host "安装完成。启动游戏后看日志：" -ForegroundColor Cyan
Write-Host "  $ContentDir\ForceCloseOreUI\proxy.log"
