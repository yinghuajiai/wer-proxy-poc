# WERHandler.dll 代理（PoC）

给 **Minecraft Bedrock (Windows)** 提供一条**不需要注入器**的 DLL 加载路径。

<p align="center"><b>状态：本机端到端验证通过（1.26.65.1 / MSVC 14.44 / Windows 11）</b></p>

## 它解决什么

`ForceCloseOreUI` 这类 mod 是一个 DLL，但把 DLL 放进游戏目录**不会自动加载** ——
UWP 沙箱里的游戏不会因为文件在那儿就去读它。传统做法要靠注入器，而注入器：

- 要被安全软件放行
- 要在正确的时机注入（太早会撞上游戏初始化）
- 对普通用户是门槛

本方案换掉游戏**本来就要加载的一个 DLL**，用同名文件先截住它，再在自己的
初始化里把 mod 载进来。整个过程不需要注入器，也不需要用户理解什么是注入。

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

1. **只导入 1 个函数** —— 要转发的面最小
2. **加载器阶段解析** —— 早于任何游戏代码，不用抢时机
3. **不在 KnownDLLs 里** —— 查过注册表，37 条里没有它，同目录同名文件真的会优先加载
4. **坏了不致命** —— 只是没有崩溃上报

## 为什么不用 winmm.dll

常被推荐为代理目标（它确实是经典劫持点），但在这个项目里行不通：

```
Minecraft.Windows.exe  88 个导入项  →  没有 winmm
v8_libbase.dll         →  import WINMM.dll  (只有 timeGetTime)
    ↑ 被 cohtml.WindowsDesktop.dll / v8.dll 导入
      ↑ 而它们本身是延迟加载 —— HTML UI 起来才用
        → OreUI 配置函数早就跑完了，时序太晚
```

## 和「启动方式」无关

快捷方式 / 任务栏徽标 / 开始菜单 / 直接双击 —— **都不影响 DLL 搜索顺序**。
加载器永远先搜应用程序目录。所以本方案只需往游戏目录放文件，不依赖任何 launcher，
也不需要知道用户是怎么启动游戏的：

```
Content\
├── Minecraft.Windows.exe
├── WERHandler.dll          ← 本代理（替换原来的）
├── WERHandler_orig.dll     ← 原文件改名（转发目标）
├── ForceCloseOreUI.dll     ← mod 本体
└── ForceCloseOreUI\
    └── proxy.log           ← 运行日志
```

## 三个关键设计决定（都是实测踩出来的）

### 1. 不能用 `.def` 转发

第一版写了：

```def
EXPORTS initWERHandler=WERHandler.initWERHandler
```

**会无限递归。** `WERHandler.dll` 是游戏自带的私有 DLL，`System32` 里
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
1800026A1: cmp  qword ptr [rcx+8], 0  ; ← 解引用 [rcx+8]
1800026BA: mov  r14, rcx              ; ← 存起来后面用
```

按 `void()` 转发会让 `rcx` 是垃圾值，进去解引用就崩。正确签名：

```cpp
void __stdcall initWERHandler(void* ctx);
```

### 3. 加载 mod 必须绕开 loader lock

**这是最花时间的一个坑。** 一开始在 `DllMain` 起的线程里直接
`LoadLibrary(ForceCloseOreUI.dll)`，日志停在：

```
loading mod: ...\ForceCloseOreUI.dll
```

然后就没有然后了 —— mod 的 `DllMain` 永远等不到。

原因：加载器锁在 `DllMain` 期间是持有的，新线程走到 `LoadLibrary` 会卡在那里，
而锁要等 `DllMain` 返回才释放。同理，在导出函数里同步加载也危险 ——
调用者（游戏初始化链）此刻可能也在锁内。

最终方案：

```
DllMain  →  只 CreateThread，不做任何加载
线程     →  Sleep 让出，再预热 LoadLibrary(WERHandler_orig.dll)
导出被调 →  只置标志 + 投递一个独立的 ModLoadThread
ModLoadThread → Sleep(200) 后 LoadLibrary(mod)
```

`Sleep(200)` 不是玄学：它给调用栈返回的时间，确保加载器锁已释放。
实测加上之后，`LoadLibrary` 耗时 0 ms。

### 4. 日志路径用 DLL 自己的位置

`GetModuleFileNameA(nullptr, ...)` 返回的是**进程映像**（宿主 exe）的路径。
在测试宿主或注入场景下会和游戏目录不一致，导致日志写到奇怪的地方。
改用 `GetModuleFileNameA(GetModuleHandleA("WERHandler.dll"), ...)`。

### 5. 不因为进程名不匹配就放弃

早期版本有个 `WaitForHostModule()`，进程名不是 `Minecraft.Windows.exe` 就
直接返回、什么都不做。结果**除了真游戏之外的任何宿主都不干活**，既没法自测
也没法排查。改成只把名字记进日志，然后照常继续。

## 构建

```powershell
# 不需要 vcvars64.bat，脚本自动探测 MSVC 和 Windows SDK
powershell -ExecutionPolicy Bypass -File build.ps1
```

或 xmake：

```sh
xmake f -p windows -m release -y
xmake
```

产物：`build\WERHandler.dll`（约 155 KB）

`build.ps1` 直接设 `PATH/INCLUDE/LIB` 调 `cl.exe`。这么做的原因：某些
BuildTools 精简安装里 `VC\Auxiliary\Build\vcvars64.bat` 不完整（只有 props
文件，没有 `.bat`），`vcvarsall.bat` 缺失。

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

用模拟宿主（加载 `WERHandler.dll` → 调 `initWERHandler` → 等待）跑通，
日志逐行证明每个环节：

```
[14:42:21.258] === proxy attached, pid=9020 ===
[14:42:21.259] self=00007FFAD1420000
[14:42:21.259] host exe: ...\host2.exe
[14:42:21.265] is Minecraft host: no
[14:42:21.269] real WERHandler_orig -> ...\WERHandler_orig.dll (h=00007FFAD6440000)
[14:42:21.270] <<< initWERHandler returned
[14:42:21.270] export called: yes
[14:42:21.275] queueing mod load (trigger: initWERHandler returned)
[14:42:21.278] mod load thread start (trigger: initWERHandler returned)
[14:42:21.483] loading mod: ...\ForceCloseOreUI.dll
[14:42:21.486]   (LoadLibrary took 0 ms)
[14:42:21.486] mod loaded OK (h=00007FFABF470000)
[14:42:21.486] === mod loaded (trigger: initWERHandler returned) ===
```

mod 侧也确认执行了 `DllMain`：

```
mod DllMain ran, self=...\gametest\ForceCloseOreUI.dll
```

| 检查 | 结果 |
|---|---|
| 编译（MSVC 14.44 / SDK 10.0.26100） | ✅ 0 error |
| 导出表与原文件逐条对照 | ✅ 4/4 名字、序号、顺序一致 |
| `LoadLibrary` + `GetProcAddress` | ✅ 4/4 解析成功 |
| 转发到 `WERHandler_orig.dll` | ✅ 日志确认 |
| `initWERHandler(nullptr)` 转发 | ✅ 安全返回（走原函数提前返回分支） |
| loader lock | ✅ 延迟线程方案，`LoadLibrary` 0 ms |
| mod 的 `DllMain` 被调用 | ✅ 日志确认 |
| 日志落盘 | ✅ 代理所在目录 `ForceCloseOreUI\proxy.log` |

**尚未验证**：真实游戏内注入。传入真实 ctx 调用 `initWERHandler` 在测试宿主里会崩
（直接调原函数也崩），因为原函数依赖真实游戏环境——这不是代理的问题。

## 风险

⚠️ **PoC，先别在主力安装上用。**

1. **包完整性** —— 这是 `SignatureKind: Store` 的解包版。替换包内文件后，
   下次 Store 更新可能失败或覆盖回去。
2. **ACL** —— `appxmanifest.xml` 里 `EntryPoint="Windows.FullTrustApplication"`
   （不是 AppContainer），理论上能 `LoadLibrary` 任意 DLL；真实游戏进程下未实测。
3. **时序** —— 真实游戏里 `initWERHandler` 什么时候被调、之后多久才用得上
   OreUI 配置，未实测。
4. **安全软件** —— 一个「替换系统 DLL + 加载其他 DLL」的模式，可能被拦。
   PoC 阶段请先加白名单。

## 许可

MIT
