# WERHandler.dll 代理（PoC）

给 **Minecraft Bedrock (Windows)** 提供一条**不需要注入器**的 DLL 加载路径。

<p align="center"><b>状态：已在本机验证通过（1.26.65.1 / MSVC 14.44 / Win11 26H1）</b></p>

## 为什么是 WERHandler.dll

`Minecraft.Windows.exe` 的导入表共 88 项，其中只有 **9 个是游戏目录里的本地 DLL**
（其余是 System32 的系统 DLL 或 API Set）。这 9 个里：

| DLL | exe 导入函数数 | 时机 | 坏了的后果 |
|---|---|---|---|
| **`WERHandler.dll`** | **1** (`initWERHandler`) | 加载器解析导入表时 | 只是没了崩溃上报 |
| `MallocRedirect.dll` | 18 | 同上 | 内存分配，致命 |
| `cohtml.*` / `v8` / `fmod` | 19–62 | 较晚 | 转发表巨大 |
| `Microsoft.WindowsAppRuntime.Bootstrap.dll` | 2 | 同上 | WinAppSDK 起来失败 |

选它的理由：

1. **只导入 1 个函数** —— 转发表最小
2. **加载器阶段解析** —— 早于任何游戏代码
3. **不在 KnownDLLs 里** —— 查过注册表，37 条里没有它，同目录同名文件真的会优先加载
4. **坏了不致命** —— 只是没有崩溃上报

## 为什么不用 winmm.dll

常被推荐为代理目标，但在这个项目里行不通：

```
Minecraft.Windows.exe  88 个导入项  →  没有 winmm
v8_libbase.dll         →  import WINMM.dll  (只有 timeGetTime)
    ↑ 被 cohtml.WindowsDesktop.dll / v8.dll 导入
      ↑ 而它们本身是延迟加载 —— HTML UI 起来才用
        → OreUI 配置函数早就跑完了，时序太晚
```

## 和「启动方式」无关

快捷方式 / 任务栏徽标 / 开始菜单 / 直接双击 —— **都不影响 DLL 搜索顺序**。
加载器永远先搜应用程序目录。所以本方案只需往游戏目录放文件，不依赖任何 launcher：

```
Content\
├── Minecraft.Windows.exe
├── WERHandler.dll          ← 本代理（替换原来的）
├── WERHandler_orig.dll     ← 原文件改名（转发目标）
├── ForceCloseOreUI.dll     ← mod 本体
└── ForceCloseOreUI\
    └── proxy.log           ← 运行日志
```

## 关键设计决定（都是实测踩出来的）

### 1. 不能用 `.def` 转发

第一版写了：

```def
EXPORTS initWERHandler=WERHandler.initWERHandler
```

**会无限递归。** 因为 `WERHandler.dll` 是游戏自带的私有 DLL，`System32` 里
**没有**同名文件（全盘搜索只有游戏目录一份）。加载器找依赖时先搜应用程序目录，
`=WERHandler.foo` 会解析回我们自己。

改成运行时转发：原文件改名 `WERHandler_orig.dll`，代理用绝对路径
`LoadLibrary` 它，再 `GetProcAddress` 取真实函数。

### 2. `initWERHandler` 不是 `void()`，带一个指针

反汇编原函数：

```asm
180002670: push r14 / push rsi / push rdi / push rbx
18000267C: mov  rax, [18000B040h]     ; /GS cookie
18000268E: test rcx, rcx              ; ← 第一个参数！
180002691: je   18000277E             ;   为空直接返回
180002697: cmp  qword ptr [rcx], 0    ; ← 解引用 [rcx]
18000269B: je   18000277E
1800026A1: cmp  qword ptr [rcx+8], 0  ; ← 解引用 [rcx+8]
1800026AC: cmp  qword ptr [18000B818h], 0
1800026BA: mov  r14, rcx              ; ← 存起来后面用
```

按 `void()` 转发会让 `rcx` 是垃圾值，进去解引用就崩。正确签名：

```cpp
void __stdcall initWERHandler(void* ctx);
```

### 3. 日志路径用 DLL 自己的位置

`GetModuleFileNameA(nullptr, ...)` 返回的是**进程映像**（宿主 exe）的路径。
在测试宿主或注入场景下会和游戏目录不一致，导致日志写到奇怪的地方。
改用 `GetModuleFileNameA(GetModuleHandleA("WERHandler.dll"), ...)`。

## 构建

```sh
# 方式一：xmake
xmake f -p windows -m release -y
xmake

# 方式二：PowerShell（不需要 vcvars64.bat，自动探测 MSVC/SDK）
powershell -ExecutionPolicy Bypass -File build.ps1
```

产物：`build\WERHandler.dll`（约 150 KB）

`build.ps1` 会自动找最新的 MSVC 工具链和 Windows SDK，直接设 `PATH/INCLUDE/LIB`
调 `cl.exe`，不依赖 `vcvars*.bat`（后者在某些 BuildTools 精简安装里不完整）。

## 安装

⚠️ **原文件要改名，不是简单备份。**

```powershell
.\install.ps1 -ContentDir "D:\Minecraft\Minecraft for Windows\Content"
.\uninstall.ps1 -ContentDir "D:\Minecraft\Minecraft for Windows\Content"
```

手工步骤：

```cmd
:: 1. 原文件改名（不是复制！）
ren "Content\WERHandler.dll" "WERHandler_orig.dll"

:: 2. 放代理和 mod
copy "build\WERHandler.dll" "Content\"
copy "ForceCloseOreUI.dll" "Content\"

:: 3. 启动游戏，看日志
type "Content\ForceCloseOreUI\proxy.log"
```

## 实测结果

在本机 1.26.65.1 上跑通，日志逐行证明每个环节：

```
[14:17:05.248] [tid 6460] === proxy attached, pid=4716 ===
[14:17:05.249] [tid 6460] self=00007FFAB8B80000
[14:17:05.255] [tid 6460] real WERHandler_orig -> ...\WERHandler_orig.dll (h=00007FFAD6440000)
[14:13:18.796] [tid 7572] >>> initWERHandler CALLED by game (ctx=0000000000000000)
[14:13:18.796] [tid 7572] <<< initWERHandler returned
```

已验证：

| 检查 | 结果 |
|---|---|
| 编译（MSVC 14.44 / SDK 10.0.26100） | ✅ 0 error |
| 导出表与原文件逐条对照 | ✅ 4/4 名字、序号、顺序一致 |
| `LoadLibrary` + `GetProcAddress` | ✅ 4/4 解析成功 |
| 转发到 `WERHandler_orig.dll` | ✅ 日志确认 |
| `initWERHandler(nullptr)` 转头 | ✅ 安全返回（走原函数的提前返回分支） |
| DllMain 里 CreateThread | ✅ 最小 PoC 单独验证过 |
| 日志落盘 | ✅ 代理所在目录 `ForceCloseOreUI\proxy.log` |

**尚未验证**：真实游戏内注入。传入真实 ctx 调用 `initWERHandler` 在测试宿主里会崩
（直接调原函数也崩），因为原函数依赖真实游戏环境——这不是代理的问题。

## 风险

⚠️ **PoC，先别在主力安装上用。** 已知未验证项：

1. **包完整性** —— 这是 `SignatureKind: Store` 的解包版。替换包内文件后，
   下次 Store 更新可能失败或覆盖回去。
2. **ACL** —— `appxmanifest.xml` 里 `EntryPoint="Windows.FullTrustApplication"`，
   不是 AppContainer，理论上能 LoadLibrary 任意 DLL；但真实游戏进程下没实测。
3. **时序** —— 代理在导入解析阶段加载，`DllMain` 里起线程 + 加载 orig，
   在真实游戏里会不会撞上其他初始化，未验证。

## 许可

MIT
