# WERHandler.dll 代理 —— 卸载 / 还原脚本
#
# 用法：
#   .\uninstall.ps1 -GameDir "D:\Minecraft\Minecraft for Windows\Content"
#   .\uninstall.ps1 -GameDir "..." -KeepMod        # 保留 ForCloseOreUI.dll
#   .\uninstall.ps1 -GameDir "..." -KeepConfig     # 保留配置和日志

param(
    [Parameter(Mandatory = $true)]
    [string]$GameDir,

    [switch]$KeepMod,
    [switch]$KeepConfig
)

$ErrorActionPreference = "Stop"

function Fail($msg) {
    Write-Host ""
    Write-Host "错误: $msg" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path $GameDir)) { Fail "目录不存在: $GameDir" }
$GameDir = (Resolve-Path $GameDir).Path

Write-Host ""
Write-Host "游戏目录 : $GameDir" -ForegroundColor Cyan
Write-Host ""

$exe = Join-Path $GameDir "Minecraft.Windows.exe"
if (-not (Test-Path $exe)) {
    Fail "这个目录里没有 Minecraft.Windows.exe，不是游戏目录。"
}

$running = Get-Process -Name "Minecraft.Windows" -ErrorAction SilentlyContinue
if ($running) {
    Fail "游戏正在运行。请先完全退出游戏再卸载。"
}

$target = Join-Path $GameDir "WERHandler.dll"
$orig   = Join-Path $GameDir "WERHandler_orig.dll"

# ---------------------------------------------------------------------------
# 1. 还原 WERHandler.dll
# ---------------------------------------------------------------------------
if (-not (Test-Path $orig)) {
    Write-Host "[1/3] 找不到 WERHandler_orig.dll —— 可能从未安装过，或原文件丢了" -ForegroundColor Yellow
    Write-Host "      如果是原文件丢了，请用游戏平台「修复 / 验证文件」功能恢复。"
} else {
    try {
        if (Test-Path $target) {
            $sz = (Get-Item $target).Length
            if ($sz -lt 100000) {
                Fail "$target 看起来是原始文件（$sz 字节），不像我们的代理。`n为安全起见不覆盖。请手动确认。"
            }
            Remove-Item $target -Force -ErrorAction Stop
        }
        Rename-Item -Path $orig -NewName "WERHandler.dll" -ErrorAction Stop
        Write-Host "[1/3] 已还原 -> WERHandler.dll" -ForegroundColor Green
    } catch {
        Fail "还原失败: $($_.Exception.Message)"
    }
}

# ---------------------------------------------------------------------------
# 2. 移除 mod
# ---------------------------------------------------------------------------
$mod = Join-Path $GameDir "ForceCloseOreUI.dll"
if (Test-Path $mod) {
    if ($KeepMod) {
        Write-Host "[2/3] 保留 mod（-KeepMod）" -ForegroundColor Yellow
    } else {
        Remove-Item $mod -Force
        Write-Host "[2/3] 已移除 ForceCloseOreUI.dll" -ForegroundColor Green
    }
} else {
    Write-Host "[2/3] 没有 mod 需要移除" -ForegroundColor Green
}

# ---------------------------------------------------------------------------
# 3. 清理日志和配置
#    注意有两处：代理日志在游戏目录，mod 配置在 %APPDATA%
# ---------------------------------------------------------------------------
$proxyDir = Join-Path $GameDir "ForceCloseOreUI"
$modCfg   = Join-Path $env:APPDATA "Minecraft Bedrock\mods\ForceCloseOreUI"

if ($KeepConfig) {
    Write-Host "[3/3] 保留配置和日志（-KeepConfig）" -ForegroundColor Yellow
    Write-Host "      $proxyDir"
    Write-Host "      $modCfg"
} else {
    if (Test-Path $proxyDir) {
        Remove-Item $proxyDir -Recurse -Force
        Write-Host "[3/3] 已删除 $proxyDir" -ForegroundColor Green
    }
    if (Test-Path $modCfg) {
        Remove-Item $modCfg -Recurse -Force
        Write-Host "      已删除 $modCfg" -ForegroundColor Green
    }
    # 顺手清掉早前的相对路径残留（旧版本 mod 可能写在这里）
    $legacyMods = Join-Path $GameDir "mods\ForceCloseOreUI"
    if (Test-Path $legacyMods) {
        Remove-Item $legacyMods -Recurse -Force
        Write-Host "      已删除 $legacyMods（旧版本残留）" -ForegroundColor Green
    }
    # early.log 诊断文件
    $early = Join-Path $GameDir "early.log"
    if (Test-Path $early) {
        Remove-Item $early -Force
        Write-Host "      已删除 early.log" -ForegroundColor Green
    }
    # 空目录一并清掉
    foreach ($d in @((Join-Path $GameDir "mods"), (Join-Path $env:APPDATA "Minecraft Bedrock\mods"), (Join-Path $env:APPDATA "Minecraft Bedrock"))) {
        if ((Test-Path $d) -and -not (Get-ChildItem $d)) {
            Remove-Item $d -Force
            Write-Host "      已删除空目录 $d" -ForegroundColor DarkGray
        }
    }
    Write-Host "[3/3] 配置和日志已清理" -ForegroundColor Green
}

Write-Host ""
Write-Host "卸载完成，游戏已恢复原状。" -ForegroundColor Cyan
