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
static HMODULE RealWerHandler() {
    static HMODULE cached = nullptr;
    if (cached)
        return cached;

    char self[MAX_PATH]{};
    if (!GetModuleFileNameA(GetModuleHandleA("WERHandler.dll"), self, MAX_PATH))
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
// 4 个导出（用 __declspec(dllexport) 导出，函数名与真实 DLL 逐字对应）
// ---------------------------------------------------------------------------
extern "C" {

__declspec(dllexport) void __stdcall OutOfProcessExceptionEventCallback() {
    using Fn = void(__stdcall*)();
    if (auto fn = RealProc<Fn>("OutOfProcessExceptionEventCallback")) {
        LogLine("fwd OutOfProcessExceptionEventCallback");
        fn();
    }
}

__declspec(dllexport) void __stdcall OutOfProcessExceptionEventDebuggerLaunchCallback() {
    using Fn = void(__stdcall*)();
    if (auto fn = RealProc<Fn>("OutOfProcessExceptionEventDebuggerLaunchCallback")) {
        LogLine("fwd OutOfProcessExceptionEventDebuggerLaunchCallback");
        fn();
    }
}

__declspec(dllexport) void __stdcall OutOfProcessExceptionEventSignatureCallback() {
    using Fn = void(__stdcall*)();
    if (auto fn = RealProc<Fn>("OutOfProcessExceptionEventSignatureCallback")) {
        LogLine("fwd OutOfProcessExceptionEventSignatureCallback");
        fn();
    }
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
    LogLine(">>> initWERHandler CALLED by game (ctx=%p)", ctx);
    using Fn = void(__stdcall*)(void*);
    if (auto fn = RealProc<Fn>("initWERHandler")) {
        fn(ctx);
        LogLine("<<< initWERHandler returned");
    } else {
        LogLine("!!! no real initWERHandler; no-op");
    }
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
        if (HMODULE m = LoadLibraryA(p)) {
            LogLine("mod loaded OK (h=%p)", (void*)m);
            return m;
        }
        DWORD e = GetLastError();
        LogLine("LoadLibrary failed (err=%lu)%s", e,
                e == 126 ? " -- 126 = missing dependency (VC++ x64 runtime?)" : "");
    }
    return nullptr;
}

// 等宿主模块就绪。代理在导入解析阶段加载，那时主模块还没初始化完。
static bool WaitForHostModule(DWORD timeoutMs) {
    const DWORD step = 50;
    for (DWORD waited = 0; waited < timeoutMs; waited += step) {
        HMODULE host = GetModuleHandleA(nullptr);   // 进程 exe 基址
        if (host) {
            char name[MAX_PATH]{};
            if (GetModuleFileNameA(host, name, MAX_PATH)) {
                const char* base = strrchr(name, '\\');
                base = base ? base + 1 : name;
                if (_stricmp(base, "Minecraft.Windows.exe") == 0)
                    return true;
            }
        }
        Sleep(step);
    }
    return false;
}

static DWORD WINAPI InitThread(LPVOID) {
    LogLine("=== proxy attached, pid=%lu ===", GetCurrentProcessId());
    LogLine("self=%p", (void*)GetModuleHandleA("WERHandler.dll"));

    // 先把真实实现载进来，这样即使游戏很早就调 initWERHandler 也不会空转
    RealWerHandler();

    if (!WaitForHostModule(30000)) {
        LogLine("host module not ready within 30s; giving up");
        return 0;
    }
    LogLine("host module ready");

    Sleep(500);   // 让游戏跑完早期初始化

    if (LoadMod())
        LogLine("=== done ===");
    else
        LogLine("!!! mod NOT loaded");

    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hInst);
        // DllMain 里不能做重活（加载器锁未释放），只起线程。
        HANDLE h = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (h)
            CloseHandle(h);
    }
    return TRUE;
}
