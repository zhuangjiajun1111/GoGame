// Windows 平台实现：Win32 窗口 + GDI 文字 + waveOut 音频
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <map>
#include <vector>
#include "ggs_hal.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 2
#endif

struct HalState {
    HWND hwnd;
    HDC hdc;
    HDC memDC;
    HBITMAP dib;
    void* dibBits;
    int w, h;
    bool running;
    bool quit;
    bool focus;
    double freq;
    long long startCount;
    bool rawKey[256];
    bool rawKeyPrev[256];
    int rawMouse[3];
    int rawMousePrev[3];
    int mouseX, mouseY;
    bool mouseIn;
    double wheelAcc;
    // 文字
    HFONT fonts[4];
    int fontSizes[4];
    bool fontBold[4];
    HDC textDC;
    HBITMAP textBmp;
    void* textBits;
    int textBmpW, textBmpH;
    // 音频
    HWAVEOUT wave;
    WAVEHDR hdr[4];
    short* abuf[4];
    int abufFrames;
    int channels, rate;
    void (*fill)(short*, int, void*);
    void* fillUd;
    HANDLE evt;
    HANDLE thread;
    volatile bool audioRun;
    double volume;
};

static HalState S;
static HalInput gInput;
static bool gInited = false;
static bool gHeadless = false;
static bool gFullscreen = false;
static RECT gWindowRectSaved;

void halSetHeadless(bool on) { gHeadless = on; }
bool halIsHeadless() { return gHeadless; }

// ---------------- 时间 ----------------
// 注意：LARGE_INTEGER 是 64 位整数，绝不能直接写进 double 字段
// （那会把 10000000 当成位模式写进去，得到 1e-318 的次正规数，
//  除法很快溢出成 inf，主循环 Sleep((int)inf) 就会永久卡死）。
static void initTimer() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    S.freq = (double)f.QuadPart;
    S.startCount = c.QuadPart;
    if (S.freq <= 0) S.freq = 1000.0;
}

double halNow() {
    if (S.freq <= 0) initTimer();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    if (S.freq <= 0) initTimer();
    return (double)(c.QuadPart - S.startCount) / S.freq;
}

void halSleepMs(int ms) { Sleep(ms); }

// ---------------- 编码：项目里的字符串统一是 UTF-8 ----------------
// Win32 的 *A 系列 API 会按系统 ANSI 代码页（中文 Windows = 936/GBK）解释字节，
// 直接把 UTF-8 传进去窗口标题必然乱码。所以窗口相关的 API 一律走 *W，
// 入口先把 UTF-8 转成 UTF-16；万一遇到老项目里的 GBK 字节，退回本地代码页兜底。
static std::wstring utf8ToWide(const char* s) {
    if (!s || !*s) return std::wstring();
    int len = (int)strlen(s);
    int need = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, len, 0, 0);
    if (need > 0) {
        std::wstring w((size_t)need, L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, len, &w[0], need);
        return w;
    }
    need = MultiByteToWideChar(CP_ACP, 0, s, len, 0, 0);
    if (need <= 0) return std::wstring(L"GoGame");
    std::wstring w((size_t)need, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s, len, &w[0], need);
    return w;
}

// ---------------- 键映射 ----------------
static const struct { const char* name; int code; } KEYMAP[] = {
    {"a", 'A'}, {"b", 'B'}, {"c", 'C'}, {"d", 'D'}, {"e", 'E'}, {"f", 'F'}, {"g", 'G'},
    {"h", 'H'}, {"i", 'I'}, {"j", 'J'}, {"k", 'K'}, {"l", 'L'}, {"m", 'M'}, {"n", 'N'},
    {"o", 'O'}, {"p", 'P'}, {"q", 'Q'}, {"r", 'R'}, {"s", 'S'}, {"t", 'T'}, {"u", 'U'},
    {"v", 'V'}, {"w", 'W'}, {"x", 'X'}, {"y", 'Y'}, {"z", 'Z'},
    {"0", '0'}, {"1", '1'}, {"2", '2'}, {"3", '3'}, {"4", '4'},
    {"5", '5'}, {"6", '6'}, {"7", '7'}, {"8", '8'}, {"9", '9'},
    {"space", VK_SPACE}, {"spacebar", VK_SPACE}, {"空格", VK_SPACE},
    {"enter", VK_RETURN}, {"return", VK_RETURN}, {"回车", VK_RETURN},
    {"esc", VK_ESCAPE}, {"escape", VK_ESCAPE},
    {"tab", VK_TAB}, {"backspace", VK_BACK}, {"back", VK_BACK},
    {"shift", VK_SHIFT}, {"lshift", VK_LSHIFT}, {"rshift", VK_RSHIFT},
    {"ctrl", VK_CONTROL}, {"control", VK_CONTROL}, {"lctrl", VK_LCONTROL}, {"rctrl", VK_RCONTROL},
    {"alt", VK_MENU}, {"lalt", VK_LMENU}, {"ralt", VK_RMENU},
    // 方向键：多种写法都认，方便用户按自己习惯写
    {"up", VK_UP}, {"arrowup", VK_UP}, {"uparrow", VK_UP}, {"↑", VK_UP}, {"上", VK_UP},
    {"down", VK_DOWN}, {"arrowdown", VK_DOWN}, {"downarrow", VK_DOWN}, {"↓", VK_DOWN}, {"下", VK_DOWN},
    {"left", VK_LEFT}, {"arrowleft", VK_LEFT}, {"leftarrow", VK_LEFT}, {"←", VK_LEFT}, {"左", VK_LEFT},
    {"right", VK_RIGHT}, {"arrowright", VK_RIGHT}, {"rightarrow", VK_RIGHT}, {"→", VK_RIGHT}, {"右", VK_RIGHT},
    {"f1", VK_F1}, {"f2", VK_F2}, {"f3", VK_F3}, {"f4", VK_F4}, {"f5", VK_F5}, {"f6", VK_F6},
    {"f7", VK_F7}, {"f8", VK_F8}, {"f9", VK_F9}, {"f10", VK_F10}, {"f11", VK_F11}, {"f12", VK_F12},
    {"plus", VK_OEM_PLUS}, {"=", VK_OEM_PLUS}, {"加", VK_OEM_PLUS},
    {"minus", VK_OEM_MINUS}, {"-", VK_OEM_MINUS}, {"减", VK_OEM_MINUS},
    {"comma", VK_OEM_COMMA}, {",", VK_OEM_COMMA},
    {"period", VK_OEM_PERIOD}, {".", VK_OEM_PERIOD},
    {"slash", VK_OEM_2}, {"/", VK_OEM_2},
    {"backslash", VK_OEM_5}, {"\\", VK_OEM_5},
    {"semicolon", VK_OEM_1}, {";", VK_OEM_1},
    {"quote", VK_OEM_7}, {"'", VK_OEM_7},
    {"bracketleft", VK_OEM_4}, {"[", VK_OEM_4},
    {"bracketright", VK_OEM_6}, {"]", VK_OEM_6},
    {"grave", VK_OEM_3}, {"`", VK_OEM_3},
    {"delete", VK_DELETE}, {"del", VK_DELETE},
    {"home", VK_HOME}, {"end", VK_END}, {"insert", VK_INSERT}, {"ins", VK_INSERT},
    {"pageup", VK_PRIOR}, {"pgup", VK_PRIOR},
    {"pagedown", VK_NEXT}, {"pgdn", VK_NEXT},
    {"capslock", VK_CAPITAL}, {"numlock", VK_NUMLOCK}, {"scrolllock", VK_SCROLL},
    {"pause", VK_PAUSE}, {"printscreen", VK_SNAPSHOT},
    {"numpad0", VK_NUMPAD0}, {"numpad1", VK_NUMPAD1}, {"numpad2", VK_NUMPAD2},
    {"numpad3", VK_NUMPAD3}, {"numpad4", VK_NUMPAD4}, {"numpad5", VK_NUMPAD5},
    {"numpad6", VK_NUMPAD6}, {"numpad7", VK_NUMPAD7}, {"numpad8", VK_NUMPAD8},
    {"numpad9", VK_NUMPAD9},
    {0, 0}
};

int halKeyFromName(const char* name) {
    if (!name) return 0;
    char low[64];
    int i = 0;
    for (; name[i] && i < 63; i++) {
        char c = name[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        low[i] = c;
    }
    low[i] = 0;
    for (int k = 0; KEYMAP[k].name; k++) {
        if (strcmp(KEYMAP[k].name, low) == 0) return KEYMAP[k].code;
    }
    // 也接受直接写 "A"
    if (i == 1) {
        char c = low[0];
        if (c >= 'a' && c <= 'z') return c - 32;
        if (c >= '0' && c <= '9') return c;
    }
    return 0;
}

const char* halKeyName(int code) {
    for (int k = 0; KEYMAP[k].name; k++) if ((int)KEYMAP[k].code == code) return KEYMAP[k].name;
    return "";
}

// ---------------- 窗口 ----------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE: S.quit = true; return 0;
        case WM_DESTROY: S.quit = true; PostQuitMessage(0); return 0;
        case WM_SETFOCUS: S.focus = true; return 0;
        case WM_KILLFOCUS:
            S.focus = false;
            memset(S.rawKey, 0, sizeof(S.rawKey));
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (wp < 256) S.rawKey[wp] = true;
            if (wp == VK_F11) halSetFullscreen(!gFullscreen);
            if (wp == VK_ESCAPE && gFullscreen) halSetFullscreen(false);
            if (wp == VK_F4 && (GetKeyState(VK_MENU) & 0x8000)) S.quit = true;
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (wp < 256) S.rawKey[wp] = false;
            return 0;
        case WM_MOUSEMOVE: {
            S.mouseX = (short)LOWORD(lp);
            S.mouseY = (short)HIWORD(lp);
            S.mouseIn = true;
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE: S.mouseIn = false; return 0;
        case WM_LBUTTONDOWN: SetCapture(hwnd); S.rawMouse[0] = 1; return 0;
        case WM_LBUTTONUP: ReleaseCapture(); S.rawMouse[0] = 0; return 0;
        case WM_RBUTTONDOWN: S.rawMouse[1] = 1; return 0;
        case WM_RBUTTONUP: S.rawMouse[1] = 0; return 0;
        case WM_MBUTTONDOWN: S.rawMouse[2] = 1; return 0;
        case WM_MBUTTONUP: S.rawMouse[2] = 0; return 0;
        case WM_MOUSEWHEEL: S.wheelAcc += (double)GET_WHEEL_DELTA_WPARAM(wp) / 120.0; return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (S.dib && S.memDC) BitBlt(dc, 0, 0, S.w, S.h, S.memDC, 0, 0, SRCCOPY);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)lp;
            RECT r;
            r.left = 0; r.top = 0; r.right = S.w; r.bottom = S.h;
            AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
            mm->ptMaxTrackSize.x = r.right - r.left;
            mm->ptMaxTrackSize.y = r.bottom - r.top;
            return 0;
        }
        case WM_SYSCOMMAND: {
            if ((wp & 0xFFF0) == SC_MAXIMIZE) return 0;
            break;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void halSetFullscreen(bool on) {
    if (!S.hwnd || gFullscreen == on) return;
    gFullscreen = on;
    if (on) {
        GetWindowRect(S.hwnd, &gWindowRectSaved);
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        GetMonitorInfo(MonitorFromWindow(S.hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        SetWindowLong(S.hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(S.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED);
    } else {
        SetWindowLong(S.hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX);
        SetWindowPos(S.hwnd, HWND_TOP, gWindowRectSaved.left, gWindowRectSaved.top,
                     gWindowRectSaved.right - gWindowRectSaved.left,
                     gWindowRectSaved.bottom - gWindowRectSaved.top, SWP_FRAMECHANGED);
    }
}

bool halInit(int w, int h, const char* title) {
    memset(&S, 0, sizeof(S));
    S.w = w; S.h = h;
    S.mouseX = w / 2; S.mouseY = h / 2;
    S.volume = 1.0;
    S.freq = 0;
    initTimer();
    S.focus = true;

    if (gHeadless) {
        HDC scr = GetDC(0);
        S.textDC = CreateCompatibleDC(scr);
        S.textBmpW = 256; S.textBmpH = 256;
        BITMAPINFO tbi;
        memset(&tbi, 0, sizeof(tbi));
        tbi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        tbi.bmiHeader.biWidth = S.textBmpW;
        tbi.bmiHeader.biHeight = -S.textBmpH;
        tbi.bmiHeader.biPlanes = 1;
        tbi.bmiHeader.biBitCount = 32;
        tbi.bmiHeader.biCompression = BI_RGB;
        S.textBmp = CreateDIBSection(S.textDC, &tbi, DIB_RGB_COLORS, &S.textBits, 0, 0);
        SelectObject(S.textDC, S.textBmp);
        SetBkMode(S.textDC, TRANSPARENT);
        SetTextColor(S.textDC, RGB(255, 255, 255));
        ReleaseDC(0, scr);
        gInited = true;
        return true;
    }

    HINSTANCE hi = GetModuleHandle(0);
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"GoGameWindow";
    wc.hIcon = LoadIcon(hi, "APPICON");
    RegisterClassW(&wc);

    RECT r;
    r.left = 0; r.top = 0; r.right = w; r.bottom = h;
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;

    std::wstring wtitle = utf8ToWide(title ? title : "GoGame");
    S.hwnd = CreateWindowExW(0, L"GoGameWindow", wtitle.c_str(), 
                             (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX),
                             sx, sy, ww, wh, 0, 0, hi, 0);
    if (!S.hwnd) return false;
    ShowWindow(S.hwnd, SW_SHOW);
    UpdateWindow(S.hwnd);
    S.hdc = GetDC(S.hwnd);

    S.memDC = CreateCompatibleDC(S.hdc);
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    S.dib = CreateDIBSection(S.memDC, &bi, DIB_RGB_COLORS, &S.dibBits, 0, 0);
    if (!S.dib) return false;
    SelectObject(S.memDC, S.dib);
    memset(S.dibBits, 0, (size_t)w * h * 4);

    S.textDC = CreateCompatibleDC(S.hdc);
    S.textBmpW = 256; S.textBmpH = 256;
    BITMAPINFO tbi;
    memset(&tbi, 0, sizeof(tbi));
    tbi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    tbi.bmiHeader.biWidth = S.textBmpW;
    tbi.bmiHeader.biHeight = -S.textBmpH;
    tbi.bmiHeader.biPlanes = 1;
    tbi.bmiHeader.biBitCount = 32;
    tbi.bmiHeader.biCompression = BI_RGB;
    S.textBmp = CreateDIBSection(S.textDC, &tbi, DIB_RGB_COLORS, &S.textBits, 0, 0);
    SelectObject(S.textDC, S.textBmp);
    SetBkMode(S.textDC, TRANSPARENT);
    SetTextColor(S.textDC, RGB(255, 255, 255));

    gInited = true;
    return true;
}

void halSetTitle(const char* t) {
    if (S.hwnd) {
        std::wstring w = utf8ToWide(t ? t : "");
        SetWindowTextW(S.hwnd, w.c_str());
    }
}

// 左右修饰键统一：按左 Shift 时 key("shift") 也要为真
// （Windows 发的是 VK_LSHIFT，不是 VK_SHIFT）
static void mergeModifiers(HalInput& in) {
    static const int mods[3][3] = {
        {VK_SHIFT, VK_LSHIFT, VK_RSHIFT},
        {VK_CONTROL, VK_LCONTROL, VK_RCONTROL},
        {VK_MENU, VK_LMENU, VK_RMENU}
    };
    for (int m = 0; m < 3; m++) {
        int g = mods[m][0], l = mods[m][1], r = mods[m][2];
        if (in.keyDown[l] || in.keyDown[r]) in.keyDown[g] = true;
        if (in.keyPressed[l] || in.keyPressed[r]) in.keyPressed[g] = true;
        if (in.keyReleased[l] || in.keyReleased[r]) in.keyReleased[g] = true;
    }
}

bool halPump() {
    if (gHeadless) {
        if (!gInited) { gInited = true; halNow(); }
        memset(&gInput, 0, sizeof(gInput));
        gInput.focus = true;
        // 自动化测试/回放用：GGS_TEST_KEYS="right:10-60,space:70"
        // 表示第 10~60 帧按住 right，第 70 帧起一直按住 space。
        // 平时不设这个变量就完全不生效。
        static int pumpFrame = 0;
        pumpFrame++;
        const char* spec = getenv("GGS_TEST_KEYS");
        if (spec && *spec) {
            std::string s(spec);
            size_t p = 0;
            while (true) {
                size_t comma = s.find(',', p);
                std::string one = s.substr(p, comma == std::string::npos ? std::string::npos : comma - p);
                if (!one.empty()) {
                    size_t colon = one.find(':');
                    std::string nm = colon == std::string::npos ? one : one.substr(0, colon);
                    int a = 0, b = 1 << 30;
                    if (colon != std::string::npos) {
                        std::string rng = one.substr(colon + 1);
                        size_t dash = rng.find('-');
                        if (dash == std::string::npos) a = atoi(rng.c_str());
                        else {
                            a = atoi(rng.substr(0, dash).c_str());
                            b = atoi(rng.substr(dash + 1).c_str());
                        }
                    }
                    int code = halKeyFromName(nm.c_str());
                    if (code > 0 && code < 256 && pumpFrame >= a && pumpFrame <= b)
                        gInput.keyDown[code] = true;
                }
                if (comma == std::string::npos) break;
                p = comma + 1;
            }
            // 边沿：上一帧没按、这一帧按了
            for (int i = 0; i < 256; i++) {
                gInput.keyPressed[i] = gInput.keyDown[i] && !S.rawKeyPrev[i];
                gInput.keyReleased[i] = !gInput.keyDown[i] && S.rawKeyPrev[i];
                S.rawKeyPrev[i] = gInput.keyDown[i];
            }
        }
        mergeModifiers(gInput);
        return true;
    }
    MSG msg;
    while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) S.quit = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // 生成帧输入
    memset(&gInput, 0, sizeof(gInput));
    for (int i = 0; i < 256; i++) {
        gInput.keyDown[i] = S.rawKey[i];
        gInput.keyPressed[i] = S.rawKey[i] && !S.rawKeyPrev[i];
        gInput.keyReleased[i] = !S.rawKey[i] && S.rawKeyPrev[i];
        S.rawKeyPrev[i] = S.rawKey[i];
    }
    mergeModifiers(gInput);
    for (int i = 0; i < 3; i++) {
        gInput.mouseDown[i] = S.rawMouse[i];
        gInput.mousePressed[i] = S.rawMouse[i] && !S.rawMousePrev[i];
        gInput.mouseReleased[i] = !S.rawMouse[i] && S.rawMousePrev[i];
        S.rawMousePrev[i] = S.rawMouse[i];
    }
    gInput.mouseX = S.mouseX;
    gInput.mouseY = S.mouseY;
    gInput.wheel = S.wheelAcc;
    S.wheelAcc = 0;
    gInput.quit = S.quit;
    gInput.focus = S.focus;
    return !S.quit;
}

void halPresent(Framebuffer& fb) {
    if (gHeadless || !S.dib || !S.dibBits) return;
    if (fb.w != S.w || fb.h != S.h) {
        // 尺寸变化：仅居中复制
        for (int y = 0; y < S.h && y < fb.h; y++)
            memcpy((unsigned char*)S.dibBits + (size_t)y * S.w * 4, &fb.px[(size_t)y * fb.w], (size_t)(S.w < fb.w ? S.w : fb.w) * 4);
    } else {
        memcpy(S.dibBits, &fb.px[0], (size_t)S.w * S.h * 4);
    }
    BitBlt(S.hdc, 0, 0, S.w, S.h, S.memDC, 0, 0, SRCCOPY);
}

// ---------------- 文字（GDI 字形缓存） ----------------
struct Glyph {
    int w, h, adv;
    std::vector<unsigned char> mask;
};
static std::map<unsigned long long, Glyph*> gGlyphs;

static HFONT getFont(int size, bool bold) {
    for (int i = 0; i < 4; i++) {
        if (S.fontSizes[i] == size && S.fontBold[i] == bold && S.fonts[i]) return S.fonts[i];
    }
    int slot = 0;
    for (int i = 0; i < 4; i++) if (!S.fonts[i]) { slot = i; break; }
    HFONT f = CreateFontW(-size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                          ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (S.fonts[slot]) DeleteObject(S.fonts[slot]);
    S.fonts[slot] = f;
    S.fontSizes[slot] = size;
    S.fontBold[slot] = bold;
    return f;
}

static void decodeUtf8(const std::string& s, std::vector<unsigned int>& out) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = s[i];
        unsigned int cp = 0;
        int extra = 0;
        if (c < 0x80) { cp = c; extra = 0; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
        else { i++; continue; }
        i++;
        for (int k = 0; k < extra; k++) {
            if (i >= s.size()) break;
            unsigned char cc = s[i];
            if ((cc & 0xC0) != 0x80) break;
            cp = (cp << 6) | (cc & 0x3F);
            i++;
        }
        out.push_back(cp);
    }
}

static Glyph* getGlyph(unsigned int cp, int size, bool bold) {
    unsigned long long key = ((unsigned long long)cp << 16) | ((unsigned long long)size << 1) | (bold ? 1 : 0);
    std::map<unsigned long long, Glyph*>::iterator it = gGlyphs.find(key);
    if (it != gGlyphs.end()) return it->second;
    if (!S.textDC) return 0;

    HFONT f = getFont(size, bold);
    HGDIOBJ old = SelectObject(S.textDC, f);
    // 清空画布
    memset(S.textBits, 0, (size_t)S.textBmpW * S.textBmpH * 4);
    wchar_t wbuf[4];
    int wlen = 0;
    if (cp < 0x10000) { wbuf[wlen++] = (wchar_t)cp; }
    else {
        unsigned int v = cp - 0x10000;
        wbuf[wlen++] = (wchar_t)(0xD800 + (v >> 10));
        wbuf[wlen++] = (wchar_t)(0xDC00 + (v & 0x3FF));
    }
    SIZE sz;
    GetTextExtentPoint32W(S.textDC, wbuf, wlen, &sz);
    TextOutW(S.textDC, 0, 0, wbuf, wlen);
    SelectObject(S.textDC, old);

    int gw = sz.cx > 0 ? sz.cx : 1;
    int gh = sz.cy > 0 ? sz.cy : 1;
    if (gw > S.textBmpW) gw = S.textBmpW;
    if (gh > S.textBmpH) gh = S.textBmpH;
    Glyph* g = new Glyph();
    g->w = gw; g->h = gh; g->adv = sz.cx;
    g->mask.resize((size_t)gw * gh);
    const unsigned char* bits = (const unsigned char*)S.textBits;
    for (int y = 0; y < gh; y++) {
        for (int x = 0; x < gw; x++) {
            const unsigned char* p = bits + ((size_t)y * S.textBmpW + x) * 4;
            // 白色文字：亮度即覆盖度
            int v = (p[0] + p[1] + p[2]) / 3;
            g->mask[(size_t)y * gw + x] = (unsigned char)v;
        }
    }
    gGlyphs[key] = g;
    return g;
}

void halDrawTextImpl(Framebuffer& fb, double x, double y, const std::string& utf8, double size, uint32_t color, double alpha, bool bold) {
    if (!S.textDC) return;
    int isize = (int)(size + 0.5);
    if (isize < 6) isize = 6;
    std::vector<unsigned int> cps;
    decodeUtf8(utf8, cps);
    double px = x;
    int r = colR(color), g2 = colG(color), b = colB(color);
    for (size_t i = 0; i < cps.size(); i++) {
        unsigned int cp = cps[i];
        if (cp == '\n') { px = x; y += isize * 1.2; continue; }
        if (cp == '\r') continue;
        Glyph* gl = getGlyph(cp, isize, bold);
        if (!gl) continue;
        int bx = (int)(px + 0.5), by = (int)(y + 0.5);
        for (int gy = 0; gy < gl->h; gy++) {
            int fy = by + gy;
            if (fy < 0 || fy >= fb.h) continue;
            const unsigned char* mrow = &gl->mask[(size_t)gy * gl->w];
            uint32_t* drow = &fb.px[(size_t)fy * fb.w];
            for (int gx = 0; gx < gl->w; gx++) {
                int fx = bx + gx;
                if (fx < 0 || fx >= fb.w) continue;
                int a = (int)(mrow[gx] * alpha);
                if (a <= 0) continue;
                uint32_t d = drow[fx];
                int dr = colR(d), dg = colG(d), db = colB(d);
                drow[fx] = rgba((r * a + dr * (255 - a)) / 255,
                                (g2 * a + dg * (255 - a)) / 255,
                                (b * a + db * (255 - a)) / 255, 255);
            }
        }
        px += gl->adv;
    }
}

double halMeasureTextImpl(const std::string& utf8, double size, bool bold) {
    int isize = (int)(size + 0.5);
    if (isize < 6) isize = 6;
    double wsum = 0;
    double maxw = 0;
    std::vector<unsigned int> cps;
    decodeUtf8(utf8, cps);
    for (size_t i = 0; i < cps.size(); i++) {
        if (cps[i] == '\n') { if (wsum > maxw) maxw = wsum; wsum = 0; continue; }
        Glyph* gl = getGlyph(cps[i], isize, bold);
        if (gl) wsum += gl->adv;
    }
    return wsum > maxw ? wsum : maxw;
}

// ---------------- 音频 ----------------
static DWORD WINAPI audioThread(LPVOID) {
    while (S.audioRun) {
        DWORD r = WaitForSingleObject(S.evt, 50);
        if (!S.audioRun) break;
        if (r != WAIT_OBJECT_0 && r != WAIT_TIMEOUT) continue;
        for (int i = 0; i < 4; i++) {
            if (!(S.hdr[i].dwFlags & WHDR_DONE)) continue;
            if (!S.audioRun) break;
            memset(S.abuf[i], 0, sizeof(short) * S.abufFrames * S.channels);
            if (S.fill) S.fill(S.abuf[i], S.abufFrames, S.fillUd);
            if (S.volume != 1.0) {
                int n = S.abufFrames * S.channels;
                for (int k = 0; k < n; k++) S.abuf[i][k] = (short)(S.abuf[i][k] * S.volume);
            }
            S.hdr[i].dwFlags &= ~WHDR_DONE;
            waveOutWrite(S.wave, &S.hdr[i], sizeof(WAVEHDR));
        }
    }
    return 0;
}

bool halAudioStart(int rate, int channels, void (*fill)(short*, int, void*), void* ud) {
    if (gHeadless) return false;
    if (S.wave) return true;
    S.rate = rate;
    S.channels = channels;
    S.fill = fill;
    S.fillUd = ud;
    S.abufFrames = 1024;
    WAVEFORMATEX wf;
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = (WORD)channels;
    wf.nSamplesPerSec = rate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = (WORD)(channels * 2);
    wf.nAvgBytesPerSec = rate * wf.nBlockAlign;
    S.evt = CreateEvent(0, FALSE, FALSE, 0);
    if (waveOutOpen(&S.wave, WAVE_MAPPER, &wf, (DWORD_PTR)S.evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        S.wave = 0;
        return false;
    }
    for (int i = 0; i < 4; i++) {
        S.abuf[i] = (short*)malloc(sizeof(short) * S.abufFrames * channels);
        memset(S.abuf[i], 0, sizeof(short) * S.abufFrames * channels);
        memset(&S.hdr[i], 0, sizeof(WAVEHDR));
        S.hdr[i].lpData = (LPSTR)S.abuf[i];
        S.hdr[i].dwBufferLength = S.abufFrames * channels * 2;
        waveOutPrepareHeader(S.wave, &S.hdr[i], sizeof(WAVEHDR));
        S.hdr[i].dwFlags |= WHDR_DONE;
    }
    S.audioRun = true;
    S.thread = CreateThread(0, 0, audioThread, 0, 0, 0);
    return true;
}

void halAudioStop() {
    if (!S.wave) return;
    S.audioRun = false;
    if (S.evt) SetEvent(S.evt);
    waveOutReset(S.wave);
    if (S.thread) { WaitForSingleObject(S.thread, 500); CloseHandle(S.thread); S.thread = 0; }
    for (int i = 0; i < 4; i++) {
        if (S.abuf[i]) { waveOutUnprepareHeader(S.wave, &S.hdr[i], sizeof(WAVEHDR)); free(S.abuf[i]); S.abuf[i] = 0; }
    }
    waveOutClose(S.wave);
    S.wave = 0;
    if (S.evt) { CloseHandle(S.evt); S.evt = 0; }
}

void halAudioSetVolume(double v) {
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    S.volume = v;
}

void halShutdown() {
    halAudioStop();
    for (std::map<unsigned long long, Glyph*>::iterator it = gGlyphs.begin(); it != gGlyphs.end(); ++it) delete it->second;
    gGlyphs.clear();
    for (int i = 0; i < 4; i++) if (S.fonts[i]) { DeleteObject(S.fonts[i]); S.fonts[i] = 0; }
    if (S.textBmp) DeleteObject(S.textBmp);
    if (S.textDC) DeleteDC(S.textDC);
    if (S.dib) DeleteObject(S.dib);
    if (S.memDC) DeleteDC(S.memDC);
    if (S.hdc && S.hwnd) ReleaseDC(S.hwnd, S.hdc);
    if (S.hwnd) DestroyWindow(S.hwnd);
    S.hwnd = 0;
    gInited = false;
}

// 供引擎读取帧输入
HalInput& halInput() { return gInput; }

// gfx.h 里的文字接口 -> 平台实现
void halDrawText(Framebuffer& fb, double x, double y, const std::string& utf8, double size, uint32_t color, double alpha, bool bold) {
    halDrawTextImpl(fb, x, y, utf8, size, color, alpha, bold);
}
double halMeasureText(const std::string& utf8, double size, bool bold) {
    return halMeasureTextImpl(utf8, size, bold);
}

// 音频锁（供混音器与主线程同步）
static CRITICAL_SECTION gAudioCs;
static bool gAudioCsInit = false;
void halAudioLock() { if (!gAudioCsInit) { InitializeCriticalSection(&gAudioCs); gAudioCsInit = true; } EnterCriticalSection(&gAudioCs); }
void halAudioUnlock() { if (gAudioCsInit) LeaveCriticalSection(&gAudioCs); }
