/*
 * 机电班级随机点名系统 —— 零落地启动器 (Win7+, x86)
 *
 * 不写磁盘、不写注册表、不释放任何运行时文件：
 *   1. 从自身 exe 尾部读出内嵌的原版 HTML（只读打开自己）
 *   2. 在 127.0.0.1 上起一个极简 HTTP 服务，把 HTML 原样吐出
 *      （必须 http://，原页面在 file:// 下会主动跳过远程配置加载）
 *   3. 调用系统已安装的 Chromium 内核浏览器打开该地址
 *   4. 托盘图标常驻，右键退出；重复双击只打开新标签页
 *
 * 编译（Linux 交叉编译）：
 *   i686-w64-mingw32-gcc -Os -s -mwindows -static 零落地版启动器.c \
 *       -o 启动器.exe -lws2_32 -lshell32 -luser32 -lgdi32
 * 之后必须把 HTML 追加到 exe 尾部，格式见「追加载荷.py」/「构建说明.md」。
 */
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_MUTEX   L"JidianDianming_NoExtract_Mutex"
#define BASE_PORT   47821
#define PORT_TRIES  20
#define WM_TRAY     (WM_APP + 1)
#define IDM_EXIT    1001
#define TRAILER_MAGIC "DMHTMv01"   /* 8 bytes */

static unsigned char *g_html = NULL;
static DWORD          g_html_len = 0;
static volatile int   g_port = 0;
static volatile int   g_stop = 0;
static SOCKET         g_listen = INVALID_SOCKET;
static HWND           g_hwnd = NULL;
static NOTIFYICONDATAW g_nid;

/* 1x1 透明 PNG，供启动探测/浏览器图标请求 */
static const unsigned char PNG1X1[] = {
    0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,
    0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x08,0x06,0x00,0x00,0x00,0x1f,0x15,0xc4,
    0x89,0x00,0x00,0x00,0x0d,0x49,0x44,0x41,0x54,0x78,0x9c,0x63,0xfc,0xcf,0xc0,0x00,
    0x00,0x03,0x03,0x02,0x00,0x04,0x7d,0x8d,0x7c,0x00,0x00,0x00,0x00,0x49,0x45,0x4e,
    0x44,0xae,0x42,0x60,0x82
};

/* ---------- 读取追加在 exe 尾部的 HTML ---------- */
static int load_payload(void) {
    WCHAR path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD size = GetFileSize(f, NULL);
    if (size < 12 + 16) { CloseHandle(f); return 0; }
    unsigned char tail[12];
    DWORD got = 0;
    SetFilePointer(f, -(LONG)12, NULL, FILE_END);
    if (!ReadFile(f, tail, 12, &got, NULL) || got != 12 || memcmp(tail, TRAILER_MAGIC, 8) != 0) {
        CloseHandle(f); return 0;
    }
    DWORD len = tail[8] | (tail[9] << 8) | ((DWORD)tail[10] << 16) | ((DWORD)tail[11] << 24);
    if (len < 1024 || len + 12 > size) { CloseHandle(f); return 0; }
    g_html = (unsigned char *)malloc(len + 1);
    if (!g_html) { CloseHandle(f); return 0; }
    SetFilePointer(f, -(LONG)(len + 12), NULL, FILE_END);
    got = 0;
    if (!ReadFile(f, g_html, len, &got, NULL) || got != len) {
        free(g_html); g_html = NULL; CloseHandle(f); return 0;
    }
    g_html[len] = 0;
    g_html_len = len;
    CloseHandle(f);
    return 1;
}

/* ---------- 极简 HTTP ---------- */
static void send_all(SOCKET s, const char *buf, int len) {
    int off = 0;
    while (off < len) {
        int n = send(s, buf + off, len - off, 0);
        if (n <= 0) break;
        off += n;
    }
}

static void serve_one(SOCKET c) {
    char req[2048];
    int n = recv(c, req, sizeof(req) - 1, 0);
    if (n <= 0) { closesocket(c); return; }
    req[n] = 0;
    /* 取路径，去掉查询串 */
    char *p = req;
    if (strncmp(p, "GET ", 4) == 0 || strncmp(p, "HEAD ", 5) == 0) p = strchr(p, ' ') + 1;
    char *end = strpbrk(p, " ?");
    if (end) *end = 0;
    int is_png = (strcmp(p, "/ping.png") == 0 || strstr(p, ".png") != NULL ||
                  strstr(p, ".ico") != NULL);
    const unsigned char *body = is_png ? PNG1X1 : g_html;
    int blen = is_png ? (int)sizeof(PNG1X1) : (int)g_html_len;
    char hdr[512];
    int hl = _snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %d\r\n"
        "Cache-Control: no-store, no-cache, must-revalidate\r\n"
        "Connection: close\r\n"
        "\r\n",
        is_png ? "image/png" : "text/html; charset=utf-8", blen);
    if (hl > 0) send_all(c, hdr, hl);
    if (!is_png || strncmp(req, "HEAD", 4) != 0) send_all(c, (const char *)body, blen);
    closesocket(c);
}

static DWORD WINAPI serve_one_thread(LPVOID arg);

static DWORD WINAPI server_thread(LPVOID unused) {
    (void)unused;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { WSACleanup(); return 1; }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int port = 0;
    for (int i = 0; i < PORT_TRIES; i++) {
        a.sin_port = htons((unsigned short)(BASE_PORT + i));
        if (bind(s, (struct sockaddr *)&a, sizeof(a)) == 0) { port = BASE_PORT + i; break; }
    }
    if (!port || listen(s, 16) != 0) { closesocket(s); WSACleanup(); return 1; }
    g_listen = s;
    g_port = port;
    while (!g_stop) {
        SOCKET c = accept(s, NULL, NULL);
        if (c == INVALID_SOCKET) break;
        /* 每连接一线程，浏览器并发请求不会互相阻塞 */
        HANDLE t = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)serve_one_thread,
                                (LPVOID)(ULONG_PTR)c, 0, NULL);
        if (t) CloseHandle(t); else serve_one(c);
    }
    closesocket(s);
    WSACleanup();
    return 0;
}

static DWORD WINAPI serve_one_thread(LPVOID arg) {
    serve_one((SOCKET)(ULONG_PTR)arg);
    return 0;
}

/* ---------- 找系统里的 Chromium 内核浏览器 ---------- */
static int exists(const WCHAR *p) {
    return p && *p && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static WCHAR *env_path(const WCHAR *var, const WCHAR *rest, WCHAR *out) {
    WCHAR base[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(var, base, MAX_PATH);
    if (!n || n >= MAX_PATH) return NULL;
    _snwprintf(out, MAX_PATH, L"%s%s", base, rest);
    return out;
}

static int launch_browser(const char *url) {
    WCHAR cand[MAX_PATH];
    /* Chrome / Edge / 360 / QQ 等 Win7 上常见的 Chromium 内核浏览器 */
    const WCHAR *vars[] = { L"PROGRAMFILES", L"PROGRAMFILES(X86)", L"LOCALAPPDATA", L"APPDATA" };
    const WCHAR *rests[] = {
        L"\\Google\\Chrome\\Application\\chrome.exe",
        L"\\Microsoft\\Edge\\Application\\msedge.exe",
        L"\\360Chrome\\Chrome\\Application\\360chrome.exe",
        L"\\360se6\\Application\\360se.exe",
        L"\\Tencent\\QQBrowser\\QQBrowser.exe",
        L"\\Google\\Chrome\\Application\\chrome.exe",
        L"\\Microsoft\\Edge\\Application\\msedge.exe",
        L"\\360se6\\Application\\360se.exe",
    };
    for (int i = 0; i < 8; i++) {
        WCHAR *p = env_path(vars[i % 4], rests[i], cand);
        if (exists(p)) {
            WCHAR cmd[600];
            _snwprintf(cmd, 600, L"\"%s\" %S", cand, url);
            STARTUPINFOW si; PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof(si)); memset(&pi, 0, sizeof(pi));
            si.cb = sizeof(si);
            if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
                CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
                return 1;
            }
        }
    }
    /* 兜底：系统默认浏览器 */
    WCHAR u[256];
    _snwprintf(u, 256, L"%S", url);
    return (int)(ULONG_PTR)ShellExecuteW(NULL, L"open", u, NULL, NULL, SW_SHOWNORMAL) > 32;
}

/* ---------- 隐藏窗口 + 托盘 ---------- */
static LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TRAY && LOWORD(l) == WM_RBUTTONUP) {
        POINT pt; GetCursorPos(&pt);
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, IDM_EXIT, L"退出点名系统");
        SetForegroundWindow(h);
        TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, NULL);
        DestroyMenu(menu);
    } else if (m == WM_COMMAND && LOWORD(w) == IDM_EXIT) {
        DestroyWindow(h);
    } else if (m == WM_DESTROY) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int tray_loop(void) {
    WNDCLASSW wc; memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"JidianDianmingNoExtractWnd";
    if (!RegisterClassW(&wc)) return 0;
    g_hwnd = CreateWindowW(wc.lpszClassName, L"点名系统", WS_OVERLAPPEDWINDOW,
                           0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    if (!g_hwnd) return 0;
    memset(&g_nid, 0, sizeof(g_nid));
    g_nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = LoadIconW(NULL, (LPCWSTR)(ULONG_PTR)32512);
    _snwprintf(g_nid.szTip, 128, L"机电班级随机点名（右键退出）");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return 1;
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show) {
    (void)hi; (void)hp; (void)cmd; (void)show;
    HANDLE mtx = CreateMutexW(NULL, TRUE, APP_MUTEX);
    if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
        char u[128];
        _snprintf(u, sizeof(u), "http://127.0.0.1:%d/index.html", BASE_PORT);
        launch_browser(u);
        return 0;
    }
    if (!load_payload()) {
        MessageBoxW(NULL, L"程序文件不完整，请重新下载完整的 exe。", L"点名系统", MB_ICONERROR);
        return 1;
    }
    HANDLE th = CreateThread(NULL, 0, server_thread, NULL, 0, NULL);
    if (!th) { MessageBoxW(NULL, L"无法启动本地服务。", L"点名系统", MB_ICONERROR); return 1; }
    for (int i = 0; i < 40 && !g_port; i++) Sleep(50);
    if (!g_port) {
        MessageBoxW(NULL, L"本地端口被占用或网络组件不可用，无法启动。", L"点名系统", MB_ICONERROR);
        return 1;
    }
    char url[128];
    _snprintf(url, sizeof(url), "http://127.0.0.1:%d/index.html", g_port);
    if (!launch_browser(url)) {
        MessageBoxW(NULL,
            L"未能打开浏览器。请安装 Chrome / Edge / 360 等现代浏览器后重试\n"
            L"（IE 内核无法正确显示本页面）。",
            L"点名系统", MB_ICONWARNING);
    }
    tray_loop();
    g_stop = 1;
    if (g_listen != INVALID_SOCKET) closesocket(g_listen);
    free(g_html);
    if (mtx) CloseHandle(mtx);
    return 0;
}
