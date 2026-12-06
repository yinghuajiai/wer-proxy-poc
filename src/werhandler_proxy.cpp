// WERHandler.dll 代理 —— ForceCloseOreUI 的无注入器加载方式（PoC）
//
// 原理
// ---------------------------------------------------------------------------
// Minecraft.Windows.exe 的导入表里有 WERHandler.dll，按名字导入 initWERHandler。
// 加载器解析导入表时，第一个搜索路径就是「应用程序目录」= exe 所在目录。
// WERHandler 不在 KnownDLLs 里，所以放一个同名 DLL 就能先被加载 ——
// 这一步发生在任何游戏代码之前，也不需要注入器。
//
// 关键约束：WERHandler.dll 是**游戏自带的私有 DLL**，System32 里没有同名文件。
//   所以不能用 .def 转发（`EXPORTS foo=WERHandler.foo`），那会解析回自己，
//   无限递归。正确做法是：
//     1. 安装时把原文件改名为 WERHandler_orig.dll，留在同目录
//     2. 本 DLL 运行时 LoadLibrary 那个改名文件，GetProcAddress 取真实函数再调过去
//
// 本 DLL 做三件事：
//   1. 4 个导出全部转给 WERHandler_orig.dll
//   2. DllMain(PROCESS_ATTACH) 起线程，等宿主模块就绪后加载 ForceCloseOreUI.dll
//   3. 全程写 proxy.log，方便判断时序
//
// 构建
// ---------------------------------------------------------------------------
//   xmake
//   或 cl /LD /EHsc /std:c++20 /DWIN32_LEAN_AND_MEAN src\werhandler_proxy.cpp
//   生成 WERHandler.dll；导出来自 __declspec(dllexport)，无需 .def

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------------------
// 日志
// ---------------------------------------------------------------------------
// 优先写 <exe目录>\ForceCloseOreUI\proxy.log，不可写时退回 %TEMP%。
// 绝不往 stdout 打 —— 那会污染游戏输出。
static void LogLine(const char* fmt, ...) {
    static volatile LONG inited = 0;   // 防重入：日志本身可能触发加载

    char msg[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char path[MAX_PATH]{};

    // 用代理 DLL 自己的位置，不是宿主 exe。
    // GetModuleFileNameA(nullptr, ...) 返回的是**进程映像**的路径，在测试宿主
    // 或注入场景下会和游戏目录不一致；用我们自己更可靠。
    char exeDir[MAX_PATH]{};
    HMODULE selfMod = GetModuleHandleA("WERHandler.dll");
    if (selfMod && GetModuleFileNameA(selfMod, exeDir, MAX_PATH)) {
        if (char* slash = strrchr(exeDir, '\\'))
            *(slash + 1) = 0;
        else
            exeDir[0] = 0;
    }
    if (exeDir[0]) {
        char dir[MAX_PATH]{};
        snprintf(dir, sizeof(dir), "%sForceCloseOreUI", exeDir);
        if (CreateDirectoryA(dir, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) {
            snprintf(path, sizeof(path), "%s\\proxy.log", dir);
            if (FILE* probe = fopen(path, "a")) {
                fclose(probe);
            } else {
                path[0] = 0;
            }
        }
    }
    if (!path[0]) {
        char tmp[MAX_PATH]{};
        DWORD n = GetTempPathA(MAX_PATH, tmp);
        if (n && n < MAX_PATH)
            snprintf(path, sizeof(path), "%sForceCloseOreUI-proxy.log", tmp);
        else
            return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    if (FILE* f = fopen(path, "a")) {
        fprintf(f, "[%02d:%02d:%02d.%03d] [tid %lu] %s\n",
                st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                GetCurrentThreadId(), msg);
        fclose(f);
    }
}

// ---------------------------------------------------------------------------
// 真实实现：WERHandler_orig.dll（同目录）
// ---------------------------------------------------------------------------
// 不能 LoadLibraryA("WERHandler.dll")：应用程序目录优先，会绕回自己。
//
// 这是**懒加载**：第一次转发调用时才真正去载。好处是不管游戏多早调
// initWERHandler，都能拿到可用的函数指针；坏处是这一下 LoadLibrary 可能在
// 加载器锁内发生。实测在 DllMain 线程里预热一次之后，导出调用时命中缓存，
// 就不再走加载路径了。见 InitThread。
static HMODULE RealWerHandler() {
    static HMODULE cached = nullptr;
    if (cached)
        return cached;

    // 用 ModuleHandle 拿自己的路径；拿不到说明我们还没被正常映射，直接放弃
    HMODULE selfMod = GetModuleHandleA("WERHandler.dll");
    if (!selfMod)
        return nullptr;

    char self[MAX_PATH]{};
    if (!GetModuleFileNameA(selfMod, self, MAX_PATH))
        return nullptr;
    if (char* slash = strrchr(self, '\\'))
        *(slash + 1) = 0;
    else
        return nullptr;

    char full[MAX_PATH]{};
    snprintf(full, sizeof(full), "%sWERHandler_orig.dll", self);

    HMODULE m = LoadLibraryA(full);
    if (!m) {
        DWORD e = GetLastError();
        LogLine("!!! WERHandler_orig.dll load FAILED (err=%lu) -- did you rename the original?", e);
        LogLine("    expected at: %s", full);
        return nullptr;
    }
    LogLine("real WERHandler_orig -> %s (h=%p)", full, (void*)m);
    cached = m;
    return cached;
}

// 从 orig 取函数并调用。签名统一按 void() 处理 —— 这 4 个导出都是
// 回调/初始化入口，不需要透传参数即可安全转发（游戏只调 initWERHandler）。
template <typename Fn>
static Fn RealProc(const char* name) {
    HMODULE m = RealWerHandler();
    if (!m)
        return nullptr;
    auto fn = (Fn)GetProcAddress(m, name);
    if (!fn)
        LogLine("orig missing export %s (err=%lu)", name, GetLastError());
    return fn;
}

// ---------------------------------------------------------------------------
// 导出是否被调用过。
// 加载器锁在 DllMain 期间是持有的，而「导出被调用」是唯一可靠的
// 「已经离开 DllMain」信号。线程里靠它决定何时安全地 LoadLibrary。
// ---------------------------------------------------------------------------
static volatile LONG g_exportCalled = 0;

// 前置声明（实现在文件后面）
static void QueueModLoad(const char* why);

// ---------------------------------------------------------------------------
// 4 个导出（用 __declspec(dllexport) 导出，函数名与真实 DLL 逐字对应）
// ---------------------------------------------------------------------------
extern "C" {

// ---------------------------------------------------------------------------
// 三个 WER 回调。
//
// **必须原样透传全部参数，而且返回 BOOL。** 早期版本按 `void()` 转发，
// 直接把三个参数吞掉 —— 反汇编原函数第一段就有：
//
//     mov dword ptr [r8],0        ; 第 3 个参数是输出指针，被写 0
//     test rdx,rdx                ; 第 2 个参数
//     cmp qword ptr [rdx+580h],0  ; 解引用 rdx+0x580
//
// 参数被吞后 r8/rdx 是垃圾值，往野指针写 0 立刻崩 —— 而且崩在 WER 自己的
// 崩溃处理里，表现就是「游戏没崩，但弹出崩溃报告」。
//
// 用 __cdecl 而不是 __stdcall：x64 只有一个调用约定，写 __stdcall 会被
// 编译器当成 __cdecl 处理，但保留原名更清楚。
// ---------------------------------------------------------------------------
using WerCallbackFn = BOOL(WINAPI*)(void* a1, void* a2, void* a3, void* a4);

static BOOL ForwardWerCallback(const char* name, void* a1, void* a2, void* a3, void* a4) {
    InterlockedExchange(&g_exportCalled, 1);
    if (auto fn = RealProc<WerCallbackFn>(name)) {
        BOOL r = fn(a1, a2, a3, a4);
        return r;
    }
    LogLine("orig missing callback %s", name);
    return FALSE;
}

__declspec(dllexport) BOOL WINAPI OutOfProcessExceptionEventCallback(
        void* a1, void* a2, void* a3, void* a4) {
    return ForwardWerCallback("OutOfProcessExceptionEventCallback", a1, a2, a3, a4);
}

__declspec(dllexport) BOOL WINAPI OutOfProcessExceptionEventDebuggerLaunchCallback(
        void* a1, void* a2, void* a3, void* a4) {
    return ForwardWerCallback("OutOfProcessExceptionEventDebuggerLaunchCallback", a1, a2, a3, a4);
}

__declspec(dllexport) BOOL WINAPI OutOfProcessExceptionEventSignatureCallback(
        void* a1, void* a2, void* a3, void* a4) {
    return ForwardWerCallback("OutOfProcessExceptionEventSignatureCallback", a1, a2, a3, a4);
}

// exe 唯一真正调用的导出。
//
// 签名不是 void()！反汇编原函数可见它把第一个参数当指针用：
//     test rcx,rcx            ; 空则直接返回
//     cmp  qword ptr [rcx],0  ; 检查 [rcx]
//     cmp  qword ptr [rcx+8],0 ; 检查 [rcx+8]
//     mov  r14,rcx            ; 存起来后面用
// 所以必须原样透传 rcx，否则里面拿垃圾指针去解引用就会崩。
__declspec(dllexport) void __stdcall initWERHandler(void* ctx) {
    InterlockedExchange(&g_exportCalled, 1);
    LogLine(">>> initWERHandler CALLED by game (ctx=%p)", ctx);
    using Fn = void(__stdcall*)(void*);
    if (auto fn = RealProc<Fn>("initWERHandler")) {
        fn(ctx);
        LogLine("<<< initWERHandler returned");
    } else {
        LogLine("!!! no real initWERHandler; no-op");
    }
    // 不要在导出函数里同步 LoadLibrary：调用者此刻很可能仍持有加载器锁
    // （比如游戏在初始化阶段从自己的 DllMain 链路里调过来），同步加载会死锁。
    // 只起一个独立线程，延迟一点再动手，那时调用栈早已返回。
    QueueModLoad("initWERHandler returned");
}

} // extern "C"

// ---------------------------------------------------------------------------
// 加载 ForceCloseOreUI.dll
// ---------------------------------------------------------------------------
static bool FileExists(const char* p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static HMODULE LoadMod() {
    // mod 应该和代理 DLL 放在一起（也就是游戏 Content 目录）。
    // 同样用代理自身的位置，而不是宿主 exe。
    char exeDir[MAX_PATH]{};
    HMODULE selfMod = GetModuleHandleA("WERHandler.dll");
    if (!selfMod || !GetModuleFileNameA(selfMod, exeDir, MAX_PATH))
        return nullptr;
    char* slash = strrchr(exeDir, '\\');
    if (!slash)
        return nullptr;
    *(slash + 1) = 0;

    char a[MAX_PATH]{}, b[MAX_PATH]{}, c[MAX_PATH]{};
    snprintf(a, sizeof(a), "%sForceCloseOreUI.dll", exeDir);
    snprintf(b, sizeof(b), "%smods\\ForceCloseOreUI.dll", exeDir);
    snprintf(c, sizeof(c), "%sForceCloseOreUI\\ForceCloseOreUI.dll", exeDir);
    const char* cands[] = {a, b, c};

    for (const char* p : cands) {
        if (!FileExists(p)) {
            LogLine("not found: %s", p);
            continue;
        }
        LogLine("loading mod: %s", p);
        // 用 LoadLibraryEx + LOAD_WITH_ALTERED_SEARCH_PATH 不行，
        // 但给个明确的计时，方便判断是不是撞了加载器锁
        DWORD t0 = GetTickCount();
        if (HMODULE m = LoadLibraryA(p)) {
            LogLine("  (LoadLibrary took %lu ms)", GetTickCount() - t0);
            LogLine("mod loaded OK (h=%p)", (void*)m);
            return m;
        }
        DWORD e = GetLastError();
        LogLine("  (LoadLibrary failed after %lu ms)", GetTickCount() - t0);
        LogLine("LoadLibrary failed (err=%lu)%s", e,
                e == 126 ? " -- 126 = missing dependency (VC++ x64 runtime?)" : "");
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// mod 加载：必须避开 loader lock
// ---------------------------------------------------------------------------
// 在 DllMain 里起线程后立刻 LoadLibrary 会死锁：DllMain 运行期间加载器锁
// 是持有的，新线程一旦走到 LoadLibrary 就会卡在那里，直到锁释放 —— 而锁
// 要等 DllMain 返回才释放，于是 mod 的 DllMain 永远等不到。
//
// 两种可靠做法：
//   A) 在某个导出被调用时加载（那时锁一定已释放）—— 见 initWERHandler
//   B) 线程里等到"确定已经离开 DllMain"再动手
//
// **只走 A，不走 B。** 早期版本让 init thread 也参与竞争，结果出现过一次
// 「mod loaded OK 但 DllMain 完全没跑」——线程抢在游戏初始化早期就 LoadLibrary，
// 模块被映射了，但 mod 的 DllMain 卡在加载器锁上一直排不上，最终什么都没写。
// 所以现在 init thread 只做预热（加载 orig），**从不**投递 mod 加载；
// 投递权只给「导出被调用」这一条路径。
//
// 如果某个版本的游戏从不调用 initWERHandler，那就退化成有超时的兜底：
// init thread 观察到导出确实没被调用、且时间超过 kFallbackWaitMs，才允许投递。
static const DWORD kFallbackWaitMs = 8000;

static volatile LONG g_modLoadAttempted = 0;
static volatile LONG g_modLoaded = 0;

// 工作线程：延迟后加载 mod。
// 为什么必须延迟：LoadLibrary 要拿加载器锁。如果此刻还有别的线程在锁内
// （典型情况是游戏自己的初始化链），直接调用会死锁 —— 实测过，日志停在
// "loading mod:" 就不动了，mod 的 DllMain 永远等不到。
static DWORD WINAPI ModLoadThread(LPVOID param) {
    const char* why = (const char*)param;
    LogLine("mod load thread start (trigger: %s)", why);

    // 给调用栈返回的时间。实测 200ms 在「导出被调用」路径上够用，
    // 但游戏刚启动时其他线程可能仍在初始化，加长到 1200ms 更稳。
    // 代价只是 mod 晚 1 秒生效，用户感知不到。
    Sleep(1200);

    DWORD t0 = GetTickCount();
    HMODULE m = LoadMod();
    DWORD dt = GetTickCount() - t0;

    if (m) {
        InterlockedExchange(&g_modLoaded, 1);
        // 验证 mod 的 DllMain 是否真的在跑：拿它导出的符号确认模块可用。
        // （mod 目前不导出任何东西，这里只记一条，便于对照 debug.log 是否出现）
        LogLine("=== mod loaded (trigger: %s, took %lu ms) ===", why, dt);
    } else {
        LogLine("!!! mod NOT loaded (trigger: %s, took %lu ms)", why, dt);
    }
    return 0;
}

// 投递一次加载请求（幂等）。只起线程，绝不在调用者线程里做 LoadLibrary。
static void QueueModLoad(const char* why) {
    if (InterlockedCompareExchange(&g_modLoadAttempted, 1, 0) != 0)
        return;
    LogLine("queueing mod load (trigger: %s)", why);
    HANDLE h = CreateThread(nullptr, 0, ModLoadThread, (LPVOID)why, 0, nullptr);
    if (h)
        CloseHandle(h);
    else
        LogLine("CreateThread(ModLoadThread) failed (err=%lu)", GetLastError());
}

// 等宿主模块就绪。代理在导入解析阶段加载，那时主模块还没初始化完。
//
// 注意：**不能因为进程名不是 Minecraft.Windows.exe 就放弃**。
// 那样除了真游戏之外的任何宿主（测试程序、调试器）都会直接不干活，
// 既没法自测也没法排查。这里只把名字记进日志，然后照常继续。
static bool IsMinecraftHost() {
    HMODULE host = GetModuleHandleA(nullptr);   // 进程 exe 基址
    if (!host)
        return false;
    char name[MAX_PATH]{};
    if (!GetModuleFileNameA(host, name, MAX_PATH))
        return false;
    const char* base = strrchr(name, '\\');
    base = base ? base + 1 : name;
    return _stricmp(base, "Minecraft.Windows.exe") == 0;
}

static DWORD WINAPI InitThread(LPVOID) {
    LogLine("=== proxy attached, pid=%lu ===", GetCurrentProcessId());
    LogLine("self=%p", (void*)GetModuleHandleA("WERHandler.dll"));

    char host[MAX_PATH]{};
    if (GetModuleFileNameA(nullptr, host, MAX_PATH))
        LogLine("host exe: %s", host);
    LogLine("is Minecraft host: %s", IsMinecraftHost() ? "YES" : "no");

    // 先加载真实实现。这是转发的前提：如果游戏在我们准备好之前就调
    // initWERHandler，转发函数自己还会再试一次，所以这里失败不致命。
    RealWerHandler();

    // 等导出被调用。游戏在解析完导入表后很快会调 initWERHandler，
    // 那一刻之后加载器锁一定已释放，是加载 mod 最安全的时机。
    for (DWORD waited = 0; waited < kFallbackWaitMs; waited += 50) {
        if (InterlockedCompareExchange(&g_exportCalled, 0, 0))
            break;
        Sleep(50);
    }

    const bool called = InterlockedCompareExchange(&g_exportCalled, 0, 0) != 0;
    LogLine("export called: %s", called ? "yes" : "no");

    if (called) {
        // 正常路径：导出已经走过，锁早已释放。
        // 但它自己会投递加载；这里只补一次幂等调用（已投递则直接返回）。
        QueueModLoad("init thread (export already called)");
    } else {
        // 兜底：这个版本的游戏居然没调 initWERHandler。
        // 等到现在（8 秒）也没等到，就自己上，否则 mod 永远不会加载。
        LogLine("WARNING: initWERHandler never called; falling back");
        QueueModLoad("init thread (fallback, export never called)");
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hInst);

        // 注意：不要在 DllMain 里同步 LoadLibrary **别的** DLL —— 会死锁，
        // 因为加载器锁正被我们持有，而对方 DllMain 也要拿同一把锁。
        // 所以这里只起线程，所有加载动作都放到线程里延迟执行。
        HANDLE h = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (h)
            CloseHandle(h);
    }
    return TRUE;
}
