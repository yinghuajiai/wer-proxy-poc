# WERHandler.dll 代理

给 **Minecraft Bedrock (Windows)** 装 DLL 型 mod，**不需要注入器**。

<p align="center"><b>状态：已在真实游戏里端到端验证通过（MC 1.26.65.1 / Windows 11）</b></p>

---

## 这个仓库解决什么问题

`ForceCloseOreUI` 这类 mod 本质是一个 DLL。但把 DLL 放进游戏文件夹**不会自动生效** ——
游戏根本不会去读它。

传统做法是用「注入器」：一个工具在游戏启动后，强行把 DLL 塞进游戏进程。问题是：

- 注入器常被安全软件当成病毒
- 时机很难把握（太早会撞上游戏初始化，太晚就错过了）
- 对普通用户来说，「注入」这个词本身就劝退

**本方案换个思路：不动游戏，换掉游戏本来就要加载的一个文件。**

游戏启动时必须加载 `WERHandler.dll`。我们把这个文件换成自己的同名 DLL，
Windows 会先加载它。它做两件事：

1. 把原来的功能**原样转交**回去（崩溃上报不受影响）
2. 顺便把真正的 mod 加载进来

用户不需要理解什么是注入，也不需要额外工具。

---

## 安装（三步）

> 下面用 `D:\Minecraft\Minecraft for Windows\Content` 作例子。
> **你的游戏可能装在别处**，见下面「找到你的游戏目录」。

### 第 1 步：找到游戏目录

按 `Win + R`，粘贴这一行，回车：

```
shell:AppsFolder
```

在打开的窗口里找到 **Minecraft**，**右键 → 打开文件位置**。

这会打开一个文件夹，里面有一个 `Minecraft.Windows.exe`。
**这个 exe 所在的文件夹就是游戏目录**，下面所有操作都在那里。

> 找不到的话，用另一种方法：在文件资源管理器地址栏粘贴
> `C:\Program Files\WindowsApps`，找到名字以 `Microsoft.MinecraftUWP_` 开头的文件夹进去。

### 第 2 步：把原来的 WERHandler.dll 改名

在游戏目录里找到 `WERHandler.dll`，**右键 → 重命名**，改成：

```
WERHandler_orig.dll
```

⚠️ **是改名，不是复制、不是删除。** 必须保留原文件，因为我们的代理要靠它把功能转交回去。

> 如果提示需要管理员权限：点「继续」。如果提示文件被占用，先完全关闭游戏。

### 第 3 步：放入两个文件

需要往游戏目录里放**两个**文件：

| # | 文件 | 从哪来 |
|---|---|---|
| 1 | `WERHandler.dll` | 自己编译，或从本仓库 Releases / Actions 下载（见下） |
| 2 | `ForceCloseOreUI.dll` | [ForceCloseOreUI-windows](https://github.com/yinghuajimew/ForceCloseOreUI-windows) 的 Actions 构建产物 |

> 注意第 1 个是 `WERHandler.dll`（**不带 `_orig`**）。
> `WERHandler_orig.dll` 是第 2 步改名出来的，已经在那儿了，这里不要再放它。

放完之后，游戏目录里应该有这四样东西：

```
游戏目录\
├── Minecraft.Windows.exe       ← 游戏本体（不动它）
├── WERHandler_orig.dll         ← 原来的文件（第 2 步改的名）
├── WERHandler.dll              ← 本仓库的代理（第 3 步放入 #1）
└── ForceCloseOreUI.dll         ← mod 本体（第 3 步放入 #2）
```

**完成。直接启动游戏即可。**

---

#### 那个 `WERHandler.dll` 从哪来

本仓库目前**还没有发布过 Release**，所以最可靠的办法是自己编译：

**要求**：Visual Studio 2022（含「使用 C++ 的桌面开发」工作负载）+ Windows SDK

```powershell
.\build.ps1
```

产物在 `build\WERHandler.dll`。脚本会自动找 MSVC 和 SDK 的位置
（通过 `vswhere`，也支持 Build Tools / Enterprise / Community），
不需要先跑 `vcvars64.bat`。

编译完成后会打印导出表，应该正好是这四个：

```
OutOfProcessExceptionEventCallback
OutOfProcessExceptionEventDebuggerLaunchCallback
OutOfProcessExceptionEventSignatureCallback
initWERHandler
```

如果以后本仓库有了 Release 或 Actions 产物，也可以直接从那儿下：

- **Releases** 页面 —— 打 `v*` tag 时自动生成
- **Actions** → 选一次绿色的 `build` 运行 → 底部 **Artifacts** → `WERHandler-dll`

> 没有编译环境的话，可以找已经编译好的人要一份。这个 DLL 不包含任何
> 机器特定信息，任何人编出来的都一样能用。

### 第 4 步：确认生效

启动游戏，等主菜单出现。然后打开：

```
游戏目录\ForceCloseOreUI\proxy.log
```

看到类似下面的内容就是成功了：

```
=== proxy attached, pid=12345 ===
host exe: ...\Minecraft.Windows.exe
is Minecraft host: YES
real WERHandler_orig -> ...\WERHandler_orig.dll
>>> initWERHandler CALLED by game
<<< initWERHandler returned
mod loaded OK (h=00007FFA...)
=== mod loaded ===
```

同时 mod 自己的日志在 **`%APPDATA%` 下面**（不是游戏目录）：

```
C:\Users\<你的用户名>\AppData\Roaming\Minecraft Bedrock\mods\ForceCloseOreUI\
├── debug.log          ← mod 运行日志
├── config.json        ← 配置（可以改）
└── signatures.json    ← 缓存的特征码
```

快速打开：按 `Win + R`，粘贴 `%APPDATA%\Minecraft Bedrock\mods\ForceCloseOreUI`，回车。

`debug.log` 里出现下面这行就说明 hook 成功了：

```
[V1] Valid! 30 OreUI config(s).
```

---

## 卸载（还原）

反向操作即可：

1. **删除** 游戏目录里的 `WERHandler.dll`（我们的代理）
2. **删除** 游戏目录里的 `ForceCloseOreUI.dll`（mod）
3. 把 `WERHandler_orig.dll` **改名回** `WERHandler.dll`
4. 可选：删除配置和日志
   - `游戏目录\ForceCloseOreUI\`（代理日志）
   - `%APPDATA%\Minecraft Bedrock\mods\ForceCloseOreUI\`（mod 配置和日志）

或者用仓库里的脚本：

```powershell
.\uninstall.ps1 -GameDir "D:\Minecraft\Minecraft for Windows\Content"
```

---

## 为什么选 WERHandler.dll

游戏主程序 `Minecraft.Windows.exe` 一共导入 88 个 DLL。其中只有 **9 个是游戏目录里
自带的**（其余是 Windows 系统 DLL，动不了）。这 9 个里：

| DLL | 游戏导入的函数数 | 加载时机 | 换掉之后的后果 |
|---|---|---|---|
| **`WERHandler.dll`** | **1 个** | 加载器解析导入表时（最早） | 没有崩溃上报（不影响游戏） |
| `MallocRedirect.dll` | 18 个 | 同上 | **内存分配，会直接崩** |
| `cohtml.*` / `v8` / `fmod` | 19–62 个 | 较晚 | 要转发的函数太多，风险大 |
| `Microsoft.WindowsAppRuntime.Bootstrap.dll` | 2 个 | 同上 | WinAppSDK 起不来 |

`WERHandler.dll` 胜出的理由：

1. **只需要转发 1 个函数**（`initWERHandler`），出错面最小
2. **加载时机最早** —— 在任何游戏代码之前，不用抢时机
3. **不在 KnownDLLs 里** —— Windows 会允许游戏目录的石破天惊版本优先加载
4. **坏了不致命** —— 最坏情况只是没有崩溃报告，游戏照常玩

### 顺便说：为什么不用 winmm.dll

网上很多教程推荐用 `winmm.dll` 做代理，但**这个游戏不适用**：

```
Minecraft.Windows.exe  的 88 个导入项里  →  没有 winmm
唯一导入 winmm 的是 v8_libbase.dll（只用 timeGetTime 一个函数）
    但 v8_libbase 是被 cohtml / v8 导入的，而它们是延迟加载
    → HTML UI 启动时才加载
    → 那时 OreUI 配置函数早就跑完了，来不及
```

时机太晚，装了也没用。

---

## 关于 Windows 10 / 11

**`WERHandler.dll` 不是 Windows 系统文件，是 Minecraft 游戏自带的。**

证据：

```
数字签名       : NotSigned     （系统 DLL 会有 Microsoft 签名）
版本信息       : 全空          （系统 DLL 会有厂商和版本）
编译器         : MSVC 14.11    （VS2017 时代）
PE 时间戳      : 与游戏本体同批
全盘搜索       : C:\Windows\System32 里没有这个文件
```

它和同目录的 `fmod.dll`、`MallocRedirect.dll` 一样，都是游戏包里的私有 DLL。

**所以 Windows 10 和 Windows 11 没有区别** —— 只要游戏版本一样，这个文件就一样。

不过仍有一个前提：**你那个游戏版本得真的附带 `WERHandler.dll`**。
安装前先在游戏目录里看一眼，有这个文件就能用这个方法。

> 理论支持 Windows 10 1809 及以上（游戏本身的最低要求）。
> 实测环境为 Windows 11 + MC 1.26.65.1。

---

## 和「怎么启动游戏」无关

从开始菜单点、从桌面快捷方式、从任务栏图标、直接双击 exe —— **全都不影响**。

Windows 加载 DLL 时，**第一个搜索的永远是 exe 所在的文件夹**。所以只要文件放在对的位置，
不管用户怎么启动都能生效。这也是本方案适合分发给普通用户的原因 ——
不需要教他们「用什么 launcher 启动」。

---

## 技术细节（给想改代码的人）

### 难点 1：不能用 .def 转发

最直觉的写法是 `.def` 文件：

```def
EXPORTS initWERHandler=WERHandler.initWERHandler
```

**这样会无限递归。** 因为 `WERHandler.dll` 是游戏私有 DLL，`System32` 里**没有**
同名文件可以转发。加载器找依赖时先搜游戏目录，于是又找到我们自己。

正确做法：把原文件改名成 `WERHandler_orig.dll`，代理用**绝对路径**加载它，
再 `GetProcAddress` 拿到真实函数指针。

### 难点 2：`initWERHandler` 带一个参数

反汇编原始函数：

```asm
18000268E: test rcx, rcx              ; ← 有第一个参数
180002691: je   18000277E             ;   为空就直接返回
180002697: cmp  qword ptr [rcx], 0    ; ← 解引用 [rcx]
1800026A1: cmp  qword ptr [rcx+8], 0  ; ← 解引用 [rcx+8]
1800026BA: mov  r14, rcx              ; ← 存起来后面用
```

按 `void()` 转发会让 `rcx` 是垃圾值，进去解引用就崩。正确签名：

```cpp
void __stdcall initWERHandler(void* ctx);
```

### 难点 3：loader lock 死锁（最花时间的一个）

最早在 `DllMain` 起的线程里直接 `LoadLibrary(mod)`，结果日志停在这里就不动了：

```
loading mod: ...\ForceCloseOreUI.dll
```

mod 的 `DllMain` 永远等不到。

原因：加载器锁在 `DllMain` 期间被持有。新线程走到 `LoadLibrary` 会阻塞等锁，
而锁要等 `DllMain` 返回才释放 —— 但 `DllMain` 早就返回了，线程却卡住不醒。

最终方案是**三段式延迟**：

```
DllMain        →  只 CreateThread，什么都不加载
InitThread     →  Sleep 一下，再加载 WERHandler_orig.dll
导出被调用      →  只置标志 + 投递独立的 ModLoadThread
ModLoadThread  →  Sleep(200) 后 LoadLibrary(mod)
```

`Sleep(200)` 不是玄学：它给调用栈返回的时间，确保加载器锁已经释放。
加上之后 `LoadLibrary` 耗时 0 ms。

### 难点 4：日志路径

`GetModuleFileNameA(nullptr, ...)` 返回的是**进程映像**（宿主 exe）的路径，
不是 DLL 自己的路径。用测试程序跑会写到奇怪的地方。改用：

```cpp
GetModuleFileNameA(GetModuleHandleA("WERHandler.dll"), ...)
```

### 难点 5：不要因为进程名不匹配就放弃

早期版本有个检查：进程名不是 `Minecraft.Windows.exe` 就直接不干活。
结果除了真游戏，**任何测试宿主都无法验证**，出问题也没法排查。
改成只记日志，照常继续。

---

## 构建

```powershell
# 方式一：PowerShell 脚本（不需要 vcvars，自动探测 MSVC 和 SDK）
powershell -ExecutionPolicy Bypass -File build.ps1

# 方式二：xmake
xmake f -p windows -m release -y
xmake
```

产物：`build\WERHandler.dll`（约 155 KB）

需要 Visual Studio 2019/2022 的 C++ 工具链和 Windows SDK。

---

## 实测记录

验证环境：Windows 11 26H1 / MC 1.26.65.1 / MSVC 14.44 / SDK 10.0.26100

```
[15:xx:xx] === proxy attached, pid=17568 ===
[15:xx:xx] host exe: ...\Minecraft.Windows.exe
[15:xx:xx] is Minecraft host: YES
[15:xx:xx] real WERHandler_orig -> ...\WERHandler_orig.dll (h=...)
[15:xx:xx] >>> initWERHandler CALLED by game (ctx=000000550DDAEFD0)
[15:xx:xx] <<< initWERHandler returned
[15:xx:xx] queueing mod load
[15:xx:xx] mod load thread start
[15:xx:xx] loading mod: ...\ForceCloseOreUI.dll
[15:xx:xx]   (LoadLibrary took 0 ms)
[15:xx:xx] mod loaded OK (h=00007FFAB92F0000)
```

mod 侧日志：

```
Engine found at 0x7ff697460000 (327409664 bytes) after 0 ms
=== Attempt 1/50 ===
  Sig[2/9]...
  Matched 0x7ff69756dda0
[V1] Valid! 30 OreUI config(s).
  /main-menu -> disabled
  /settings -> disabled
  ...
Hook verified on attempt 1!
```

游戏进程 `Responding: True`，正常进入主菜单，UI 已切换成经典 JSON-UI。

| 检查项 | 结果 |
|---|---|
| 编译 | ✅ 0 error |
| 导出表与原文件一致 | ✅ 4/4 |
| 真实游戏内加载 | ✅ 成功 |
| mod 的 hook | ✅ 第一次尝试就命中 |
| OreUI 配置禁用 | ✅ 30/30 |
| 游戏稳定性 | ✅ 未崩溃 |
| 崩溃上报（转发） | ✅ 正常 |

---

## 风险与限制

1. **游戏更新会覆盖**
   从 Microsoft Store 更新游戏，`WERHandler.dll` 会被替换回原版，代理失效。
   更新后需要重新装一遍。解包安装（不走 Store）的版本一般不受影响。

2. **可能触发安全软件**
   「替换 DLL + 加载其他 DLL」这个模式容易被启发式引擎怀疑。
   如果被拦，把游戏目录加入白名单。

3. **只保证 Windows 版**
   Android / iOS 的结构完全不同，本方案不适用。

4. **单版本验证**
   只在 MC 1.26.65.1 上完整验证过。其他版本理论上应该一样（因为用的是同一个
   游戏自带的 DLL），但未逐一测试。

---

## 许可

MIT
