# WERHandler.dll 代理 —— 安装脚本
#
# 用法：
#   .\install.ps1 -GameDir "D:\Minecraft\Minecraft for Windows\Content"
#   .\install.ps1 -GameDir "..." -ModDll "路径\ForceCloseOreUI.dll"
#
# 它做四件事：
#   1. 检查目标目录确实是游戏目录（有 Minecraft.Windows.exe）
#   2. 把原来的 WERHandler.dll 改名成 WERHandler_orig.dll（只做一次）
#   3. 放入我们的代理 WERHandler.dll
#   4. 放入 mod（如果提供了）

param(
    [Parameter(Mandatory = $true)]
    [string]$GameDir,

    [string]$ProxyDll = "",

    [string]$ModDll = ""
)

$ErrorActionPreference = "Stop"

function Fail($msg) {
    Write-Host ""
    Write-Host "错误: $msg" -ForegroundColor Red
    exit 1
}

# ---------------------------------------------------------------------------
# 0. 解析路径
# ---------------------------------------------------------------------------
if (-not (Test-Path $GameDir)) { Fail "目录不存在: $GameDir" }
$GameDir = (Resolve-Path $GameDir).Path

if (-not $ProxyDll) {
    foreach ($c in @(".\build\WERHandler.dll",
                     ".\build\windows\x64\release\WERHandler.dll")) {
        if (Test-Path $c) { $ProxyDll = $c; break }
    }
}
if (-not $ProxyDll)                    { Fail "找不到代理 DLL，请用 -ProxyDll 指定，或先运行 build.ps1" }
if (-not (Test-Path $ProxyDll))        { Fail "代理 DLL 不存在: $ProxyDll" }

Write-Host ""
Write-Host "游戏目录 : $GameDir" -ForegroundColor Cyan
Write-Host "代理 DLL : $((Resolve-Path $ProxyDll).Path)" -ForegroundColor Cyan
if ($ModDll) { Write-Host "mod DLL  : $((Resolve-Path $ModDll -ErrorAction SilentlyContinue).Path)" -ForegroundColor Cyan }
Write-Host ""

# ---------------------------------------------------------------------------
# 1. 确认这是游戏目录
# ---------------------------------------------------------------------------
$exe = Join-Path $GameDir "Minecraft.Windows.exe"
if (-not (Test-Path $exe)) {
    Fail "这个目录里没有 Minecraft.Windows.exe，不是游戏目录:`n  $GameDir`n请确认你选的是 exe 所在的文件夹。"
}
Write-Host "[1/4] 目录检查通过" -ForegroundColor Green

# ---------------------------------------------------------------------------
# 2. 游戏是否在运行
# ---------------------------------------------------------------------------
$running = Get-Process -Name "Minecraft.Windows" -ErrorAction SilentlyContinue
if ($running) {
    Fail "游戏正在运行。请先完全退出游戏再安装。"
}

# ---------------------------------------------------------------------------
# 3. 备份并改名原文件
# ---------------------------------------------------------------------------
$target = Join-Path $GameDir "WERHandler.dll"
$orig   = Join-Path $GameDir "WERHandler_orig.dll"

if (Test-Path $orig) {
    $origSize = (Get-Item $orig).Length
    if ($origSize -lt 100000) {
        Write-Host "[2/4] WERHandler_orig.dll 已存在，跳过改名" -ForegroundColor Yellow
    } else {
        # 大小和我们的代理差不多，说明上次没卸载干净
        Fail "WERHandler_orig.dll 看起来是我们的代理而不是原文件。`n请先运行 uninstall.ps1 还原。"
    }
}
elseif (Test-Path $target) {
    try {
        Rename-Item -Path $target -NewName "WERHandler_orig.dll" -ErrorAction Stop
        Write-Host "[2/4] 原文件已改名 -> WERHandler_orig.dll" -ForegroundColor Green
    } catch {
        Fail "改名失败（可能需要管理员权限，或文件被占用）: $($_.Exception.Message)"
    }
}
else {
    Fail "游戏目录里没有 WERHandler.dll。`n这个游戏版本可能不附带该文件，本方案不适用。"
}

# ---------------------------------------------------------------------------
# 4. 放代理
# ---------------------------------------------------------------------------
try {
    Copy-Item $ProxyDll $target -Force -ErrorAction Stop
    Write-Host "[3/4] 代理已安装 -> WERHandler.dll" -ForegroundColor Green
} catch {
    Fail "复制代理失败: $($_.Exception.Message)"
}

# ---------------------------------------------------------------------------
# 5. 放 mod（可选）
# ---------------------------------------------------------------------------
if ($ModDll) {
    if (-not (Test-Path $ModDll)) { Fail "mod DLL 不存在: $ModDll" }
    try {
        Copy-Item $ModDll (Join-Path $GameDir "ForceCloseOreUI.dll") -Force -ErrorAction Stop
        Write-Host "[4/4] mod 已安装 -> ForceCloseOreUI.dll" -ForegroundColor Green
    } catch {
        Fail "复制 mod 失败: $($_.Exception.Message)"
    }
} else {
    Write-Host "[4/4] 跳过 mod（没提供 -ModDll）" -ForegroundColor Yellow
    Write-Host "      没有 mod 时代理也会加载，只是什么都不做。"
}

# ---------------------------------------------------------------------------
# 完成
# ---------------------------------------------------------------------------
Write-Host ""
Write-Host "安装完成。" -ForegroundColor Cyan
Write-Host ""
Write-Host "现在启动游戏。启动后看这两个日志：" -ForegroundColor White
Write-Host "  代理日志: $GameDir\ForceCloseOreUI\proxy.log"
Write-Host "  mod 日志: $env:APPDATA\Minecraft Bedrock\mods\ForceCloseOreUI\debug.log"
Write-Host ""
Write-Host "  （mod 配置也在上面那个 %APPDATA% 目录里）" -ForegroundColor DarkGray
Write-Host ""
Write-Host "卸载：.\uninstall.ps1 -GameDir `"$GameDir`"" -ForegroundColor DarkGray
