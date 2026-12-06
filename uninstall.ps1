# 还原 WERHandler.dll
param([Parameter(Mandatory=$true)][string]$ContentDir)

$ErrorActionPreference = "Stop"
$ContentDir = (Resolve-Path $ContentDir).Path
$target = Join-Path $ContentDir "WERHandler.dll"
$orig   = Join-Path $ContentDir "WERHandler_orig.dll"

if (-not (Test-Path $orig)) { throw "没有备份文件 $orig，无法还原" }
Copy-Item $orig $target -Force
Write-Host "已还原 WERHandler.dll" -ForegroundColor Green
Remove-Item $orig
Write-Host "备份文件已删除" -ForegroundColor Green
