// Android 运行器：同一份引擎，换掉 HAL（窗口/输入/文字/计时）
// 游戏本体是打包好的 .ggp，从 assets 里读出来直接喂给 ggs_project.cpp
//
// 与 Windows 版的分工：
//   ggs_project.cpp   解析项目包、装载项目、跑主循环（平台无关）
//   android_main.cpp  本文件：EGL + GLES2 把软件帧缓冲贴到屏幕、触摸/按键、TrueType 文字
#include <android/log.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>
#include <map>
#include <string>
#include <vector>
#include <sys/stat.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include "ggs_hal.h"
#include "ggs_project.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "GoGame", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "GoGame", __VA_ARGS__)

static android_app* gApp = 0;
static HalInput gInput;
static bool gHeadless = false;

// 手势产生的按键只保持一帧：halPump 在下一帧开头把它们松开
static int gTransient[8];
static int gTransientN = 0;

// ---------------------------------------------------------------- 平台：文件
bool readDiskFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = n ? fread(&out[0], 1, (size_t)n, f) : 0;
    fclose(f);
    out.resize(got);
    return true;
}

bool writeDiskFile(const std::string& path, const std::string& data) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t n = fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    return n == data.size();
}

bool fileExists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool dirExists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

void ggReportError(const std::string& msg) {
    LOGE("运行错误：%s", msg.c_str());
}

// ---------------------------------------------------------------- EGL 显示
static EGLDisplay gDpy = EGL_NO_DISPLAY;
static EGLSurface gSurf = EGL_NO_SURFACE;
static EGLContext gCtx = EGL_NO_CONTEXT;
static GLuint gTex = 0, gProg = 0, gVbo = 0;
static GLint gTexSizeLoc = -1;
static int gViewW = 0, gViewH = 0, gTexW = 0, gTexH = 0;
static int gSurfW = 0, gSurfH = 0;   // 实际屏幕尺寸（触摸坐标要用它换算）

static const char* kVert =
    "attribute vec2 p; varying vec2 uv;"
    "void main(){ uv = vec2((p.x+1.0)*0.5, 1.0-(p.y+1.0)*0.5); gl_Position = vec4(p,0.0,1.0); }";
static const char* kFrag =
    "precision mediump float; varying vec2 uv; uniform sampler2D tex;"
    "void main(){ gl_FragColor = texture2D(tex, uv); }";

static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, 0);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), 0, log);
        LOGE("shader 编译失败: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static bool initGL() {
    if (!gApp || !gApp->window) return false;
    if (gDpy != EGL_NO_DISPLAY) return true;

    gDpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (gDpy == EGL_NO_DISPLAY) { LOGE("没有 EGL display"); return false; }
    if (!eglInitialize(gDpy, 0, 0)) { LOGE("eglInitialize 失败"); gDpy = EGL_NO_DISPLAY; return false; }

    const EGLint cfgAttr[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(gDpy, cfgAttr, &cfg, 1, &n) || n < 1) { LOGE("eglChooseConfig 失败"); return false; }

    const EGLint ctxAttr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    gCtx = eglCreateContext(gDpy, cfg, EGL_NO_CONTEXT, ctxAttr);
    if (gCtx == EGL_NO_CONTEXT) { LOGE("eglCreateContext 失败"); return false; }
    gSurf = eglCreateWindowSurface(gDpy, cfg, gApp->window, 0);
    if (gSurf == EGL_NO_SURFACE) { LOGE("eglCreateWindowSurface 失败"); return false; }
    if (!eglMakeCurrent(gDpy, gSurf, gSurf, gCtx)) { LOGE("eglMakeCurrent 失败"); return false; }

    GLuint vs = compile(GL_VERTEX_SHADER, kVert);
    GLuint fs = compile(GL_FRAGMENT_SHADER, kFrag);
    gProg = glCreateProgram();
    glAttachShader(gProg, vs);
    glAttachShader(gProg, fs);
    glLinkProgram(gProg);
    glDeleteShader(vs);
    glDeleteShader(fs);

    // 一个铺满屏幕的三角形条：(-1,-1)(1,-1)(-1,1)(1,1)
    const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    glGenBuffers(1, &gVbo);
    glBindBuffer(GL_ARRAY_BUFFER, gVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glGenTextures(1, &gTex);
    glBindTexture(GL_TEXTURE_2D, gTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glClearColor(0, 0, 0, 1);
    LOGI("GL 就绪 %d x %d", gViewW, gViewH);
    return true;
}

static void destroyGL() {
    if (gTex) { glDeleteTextures(1, &gTex); gTex = 0; }
    if (gVbo) { glDeleteBuffers(1, &gVbo); gVbo = 0; }
    if (gProg) { glDeleteProgram(gProg); gProg = 0; }
    if (gDpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(gDpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (gSurf != EGL_NO_SURFACE) eglDestroySurface(gDpy, gSurf);
        if (gCtx != EGL_NO_CONTEXT) eglDestroyContext(gDpy, gCtx);
        eglTerminate(gDpy);
    }
    gDpy = EGL_NO_DISPLAY; gSurf = EGL_NO_SURFACE; gCtx = EGL_NO_CONTEXT;
    gTexW = gTexH = 0;
}

// ---------------------------------------------------------------- 文字（TrueType）
struct Glyph {
    int w, h, xoff, yoff, adv;
    std::vector<unsigned char> bmp;
};

static unsigned char* gFontData = 0;
static size_t gFontSize = 0;
static stbtt_fontinfo gFont;
static bool gFontOk = false;
static std::map<long, Glyph> gGlyphCache;
static double gFontPx = 0;      // 当前 cache 对应的字号

static bool loadFontFile(const char* path) {
    std::string data;
    if (!readDiskFile(path, data) || data.empty()) return false;
    gFontData = (unsigned char*)malloc(data.size());
    if (!gFontData) return false;
    memcpy(gFontData, data.data(), data.size());
    gFontSize = data.size();
    int off = stbtt_GetFontOffsetForIndex(gFontData, 0);
    if (off < 0) return false;
    if (!stbtt_InitFont(&gFont, gFontData, off)) return false;
    LOGI("字体已加载：%s（%d KB）", path, (int)(gFontSize / 1024));
    return true;
}

static void initFont() {
    if (gFontOk) return;
    // 中文优先：这些是 Android 自带、且是 TrueType 轮廓（stb 只吃 TrueType）
    const char* cands[] = {
        "/system/fonts/DroidSansFallback.ttf",
        "/system/fonts/DroidSansFallbackFull.ttf",
        "/system/fonts/NotoSansCJK-Regular.ttc",
        "/system/fonts/NotoSansSC-Regular.ttf",
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/NotoSans-Regular.ttf",
    };
    for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
        if (loadFontFile(cands[i])) { gFontOk = true; return; }
    }
    LOGE("没找到可用字体，文字会退化成方块");
}

static const Glyph* glyphFor(int cp, double size) {
    long key = (long)((int)(size * 4) * 100000L + cp);
    std::map<long, Glyph>::iterator it = gGlyphCache.find(key);
    if (it != gGlyphCache.end()) return &it->second;

    Glyph g;
    g.w = g.h = g.xoff = g.yoff = g.adv = 0;
    if (gFontOk) {
        float scale = stbtt_ScaleForPixelHeight(&gFont, (float)size);
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&gFont, cp, &adv, &lsb);
        g.adv = (int)(adv * scale + 0.5);
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&gFont, cp, scale, scale, &x0, &y0, &x1, &y1);
        g.w = x1 - x0;
        g.h = y1 - y0;
        g.xoff = x0;
        g.yoff = y0;
        if (g.w > 0 && g.h > 0) {
            g.bmp.resize((size_t)g.w * g.h);
            stbtt_MakeCodepointBitmap(&gFont, &g.bmp[0], g.w, g.h, g.w, scale, scale, cp);
        }
    }
    std::pair<std::map<long, Glyph>::iterator, bool> r = gGlyphCache.insert(std::make_pair(key, g));
    return &r.first->second;
}

// UTF-8 解码
static int nextUtf8(const std::string& s, size_t& i) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { i += 1; return c; }
    int n = 0, cp = 0;
    if ((c & 0xE0) == 0xC0) { n = 1; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; }
    else { i += 1; return '?'; }
    if (i + n >= s.size()) { i += 1; return '?'; }
    for (int k = 1; k <= n; k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
    i += n + 1;
    return cp;
}

double halMeasureTextImpl(const std::string& utf8, double size, bool bold) {
    (void)bold;
    initFont();
    double w = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        int cp = nextUtf8(utf8, i);
        const Glyph* g = glyphFor(cp, size);
        w += g->adv;
    }
    return w;
}

void halDrawTextImpl(Framebuffer& fb, double x, double y, const std::string& utf8,
                     double size, uint32_t color, double alpha, bool bold) {
    initFont();
    int cr = colR(color), cg = colG(color), cb = colB(color);
    double penX = x;
    size_t i = 0;
    while (i < utf8.size()) {
        int cp = nextUtf8(utf8, i);
        const Glyph* g = glyphFor(cp, size);
        if (g->w > 0 && g->h > 0) {
            int ox = (int)(penX + g->xoff);
            int oy = (int)(y + g->yoff);
            for (int gy = 0; gy < g->h; gy++) {
                int py = oy + gy;
                if (py < 0 || py >= fb.h) continue;
                for (int gx = 0; gx < g->w; gx++) {
                    int px = ox + gx;
                    if (px < 0 || px >= fb.w) continue;
                    unsigned char a8 = g->bmp[(size_t)gy * g->w + gx];
                    if (!a8) continue;
                    double sa = (a8 / 255.0) * alpha;
                    fbBlend(fb, px, py, rgba(cr, cg, cb), sa);
                }
            }
            if (bold) {
                // 假的加粗：整体右移 1 像素再画一次
                for (int gy = 0; gy < g->h; gy++) {
                    int py = oy + gy;
                    if (py < 0 || py >= fb.h) continue;
                    for (int gx = 0; gx < g->w; gx++) {
                        int px = ox + gx + 1;
                        if (px < 0 || px >= fb.w) continue;
                        unsigned char a8 = g->bmp[(size_t)gy * g->w + gx];
                        if (!a8) continue;
                        fbBlend(fb, px, py, rgba(cr, cg, cb), (a8 / 255.0) * alpha * 0.85);
                    }
                }
            }
        }
        penX += g->adv;
    }
}

// ---------------------------------------------------------------- 按键
// 键码是平台自己的编号：名字 -> 键码 全在本文件里，脚本只写名字，
// 所以跟 Windows 的 VK 码不需要一致。
enum {
    K_UP = 1, K_DOWN, K_LEFT, K_RIGHT,
    K_SPACE, K_ENTER, K_ESCAPE, K_TAB, K_BACKSPACE,
    K_SHIFT, K_CTRL, K_ALT, K_DELETE
};

struct KeyName { const char* name; int code; };
static const KeyName kKeys[] = {
    {"up", K_UP}, {"arrowup", K_UP}, {"上", K_UP},
    {"down", K_DOWN}, {"arrowdown", K_DOWN}, {"下", K_DOWN},
    {"left", K_LEFT}, {"arrowleft", K_LEFT}, {"左", K_LEFT},
    {"right", K_RIGHT}, {"arrowright", K_RIGHT}, {"右", K_RIGHT},
    {"space", K_SPACE}, {"空格", K_SPACE},
    {"enter", K_ENTER}, {"return", K_ENTER}, {"回车", K_ENTER},
    {"escape", K_ESCAPE}, {"esc", K_ESCAPE},
    {"tab", K_TAB}, {"backspace", K_BACKSPACE},
    {"shift", K_SHIFT}, {"ctrl", K_CTRL}, {"control", K_CTRL},
    {"alt", K_ALT}, {"delete", K_DELETE}, {"del", K_DELETE},
};

int halKeyFromName(const char* name) {
    if (!name) return 0;
    std::string s;
    for (const char* p = name; *p; p++) s += (char)tolower((unsigned char)*p);
    for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++) {
        if (s == kKeys[i].name) return kKeys[i].code;
    }
    if (s.size() == 1) {
        char c = s[0];
        if (c >= 'a' && c <= 'z') return c;           // 字母直接用 ASCII
        if (c >= '0' && c <= '9') return c;
        if (c == ' ') return K_SPACE;
    }
    return 0;
}

const char* halKeyName(int code) {
    static char buf[2] = { 0, 0 };
    for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++) {
        if (kKeys[i].code == code) return kKeys[i].name;
    }
    if (code > 32 && code < 127) { buf[0] = (char)code; return buf; }
    return "?";
}

static int mapAndroidKey(int32_t kc) {
    switch (kc) {
        case AKEYCODE_DPAD_UP: return K_UP;
        case AKEYCODE_DPAD_DOWN: return K_DOWN;
        case AKEYCODE_DPAD_LEFT: return K_LEFT;
        case AKEYCODE_DPAD_RIGHT: return K_RIGHT;
        case AKEYCODE_SPACE: return K_SPACE;
        case AKEYCODE_ENTER: case AKEYCODE_NUMPAD_ENTER: return K_ENTER;
        case AKEYCODE_ESCAPE: case AKEYCODE_BACK: return K_ESCAPE;
        case AKEYCODE_TAB: return K_TAB;
        case AKEYCODE_DEL: return K_BACKSPACE;
        case AKEYCODE_FORWARD_DEL: return K_DELETE;
        case AKEYCODE_SHIFT_LEFT: case AKEYCODE_SHIFT_RIGHT: return K_SHIFT;
        case AKEYCODE_CTRL_LEFT: case AKEYCODE_CTRL_RIGHT: return K_CTRL;
        case AKEYCODE_ALT_LEFT: case AKEYCODE_ALT_RIGHT: return K_ALT;
        default: break;
    }
    if (kc >= AKEYCODE_A && kc <= AKEYCODE_Z) return 'a' + (int)(kc - AKEYCODE_A);
    if (kc >= AKEYCODE_0 && kc <= AKEYCODE_9) return '0' + (int)(kc - AKEYCODE_0);
    return 0;
}

// ---------------------------------------------------------------- HAL 接口
bool halInit(int w, int h, const char* title) {
    (void)title;
    gViewW = w;
    gViewH = h;
    if (gHeadless) return true;
    // 等窗口就绪（NativeActivity 是异步给 window 的）
    int guard = 0;
    while (gApp && !gApp->window && guard++ < 6000) {
        int events = 0;
        android_poll_source* src = 0;
        while (ALooper_pollOnce(0, 0, &events, (void**)&src) >= 0) {
            if (src) src->process(gApp, src);
        }
        struct timespec ts = { 0, 8 * 1000 * 1000 };
        nanosleep(&ts, 0);
    }
    if (!initGL()) { LOGE("halInit：GL 初始化失败"); return false; }
    return true;
}

void halShutdown() { destroyGL(); }

bool halPump() {
    if (gHeadless) return !gInput.quit;
    for (int i = 0; i < 256; i++) {
        gInput.keyPressed[i] = false;
        gInput.keyReleased[i] = false;
    }
    gInput.mousePressed[0] = gInput.mousePressed[1] = gInput.mousePressed[2] = 0;
    gInput.mouseReleased[0] = gInput.mouseReleased[1] = gInput.mouseReleased[2] = 0;
    gInput.wheel = 0;
    // 上一帧由滑动/双指点出来的键，这一帧松手（否则游戏会以为一直按着）
    for (int i = 0; i < gTransientN; i++) gInput.keyDown[gTransient[i]] = false;
    gTransientN = 0;

    int events = 0;
    android_poll_source* src = 0;
    while (ALooper_pollOnce(0, 0, &events, (void**)&src) >= 0) {
        if (src) src->process(gApp, src);
        if (gApp->destroyRequested) { gInput.quit = true; return false; }
    }
    if (gApp->destroyRequested) { gInput.quit = true; return false; }
    if (!gApp->window) return !gInput.quit;
    if (!initGL()) return !gInput.quit;
    return !gInput.quit;
}

void halPresent(Framebuffer& fb) {
    if (gHeadless || gDpy == EGL_NO_DISPLAY || !fb.w || !fb.h) return;
    if (!gTex) return;
    if (gTexW != fb.w || gTexH != fb.h) {
        gTexW = fb.w;
        gTexH = fb.h;
        glBindTexture(GL_TEXTURE_2D, gTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, gTexW, gTexH, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    }
    EGLint sw = 0, sh = 0;
    eglQuerySurface(gDpy, gSurf, EGL_WIDTH, &sw);
    eglQuerySurface(gDpy, gSurf, EGL_HEIGHT, &sh);
    if (sw <= 0 || sh <= 0) return;
    gSurfW = (int)sw;
    gSurfH = (int)sh;

    glViewport(0, 0, sw, sh);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindTexture(GL_TEXTURE_2D, gTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, gTexW, gTexH, GL_RGBA, GL_UNSIGNED_BYTE, &fb.px[0]);

    glUseProgram(gProg);
    glBindBuffer(GL_ARRAY_BUFFER, gVbo);
    GLint loc = glGetAttribLocation(gProg, "p");
    glEnableVertexAttribArray(loc);
    glVertexAttribPointer(loc, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, gTex);
    glUniform1i(glGetUniformLocation(gProg, "tex"), 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    eglSwapBuffers(gDpy, gSurf);
}

double halNow() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

void halSleepMs(int ms) {
    if (ms <= 0) return;
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, 0);
}

void halSetTitle(const char* t) { (void)t; }
void halSetFullscreen(bool on) { (void)on; }

bool halAudioStart(int rate, int channels, void (*fill)(short*, int, void*), void* ud) {
    (void)rate; (void)channels; (void)fill; (void)ud;
    return false;      // Android 版暂不放声音
}
void halAudioStop() {}
void halAudioSetVolume(double v) { (void)v; }
void halAudioLock() {}
void halAudioUnlock() {}

HalInput& halInput() { return gInput; }
void halSetHeadless(bool on) { gHeadless = on; }
bool halIsHeadless() { return gHeadless; }

// 存档不能写 cwd（Android 上是 /），应用私有目录才可写
std::string halUserPath(const std::string& name) {
    if (!name.empty() && name[0] == '/') return name;
    std::string dir;
    if (gApp && gApp->activity && gApp->activity->internalDataPath)
        dir = gApp->activity->internalDataPath;
    if (dir.empty()) return name;
    return dir + "/" + name;
}

// ---------------------------------------------------------------- 事件
// 手机上没有方向键，所以用单指滑动当方向键：滑一次算一次按键，手指不抬继续滑可以连发。
// 单指点按 = 鼠标左键；双指点按 = 空格（俄罗斯方块硬降这类操作）。
static float gSwipeX = 0, gSwipeY = 0;
static bool gSwiped = false;
static bool gMulti = false;
static void tapKey(int code) {
    if (code <= 0 || code >= 256) return;
    gInput.keyPressed[code] = true;
    gInput.keyDown[code] = true;
    if (gTransientN < 8) gTransient[gTransientN++] = code;
}

// 帧缓冲被拉伸铺满整屏，所以触摸坐标要按同一比例反算回逻辑画布坐标
static void setMouse(float sx, float sy) {
    float fx = sx, fy = sy;
    if (gSurfW > 0 && gTexW > 0) fx = sx * (float)gTexW / (float)gSurfW;
    if (gSurfH > 0 && gTexH > 0) fy = sy * (float)gTexH / (float)gSurfH;
    gInput.mouseX = (int)fx;
    gInput.mouseY = (int)fy;
}

static float dpToPx(float dp) {
    int dpi = 160;
    if (gApp && gApp->config) dpi = AConfiguration_getDensity(gApp->config);
    if (dpi <= 0) dpi = 160;
    return dp * (float)dpi / 160.0f;
}

static int32_t handleInput(android_app* app, AInputEvent* ev) {
    (void)app;
    int32_t type = AInputEvent_getType(ev);
    if (type == AINPUT_EVENT_TYPE_KEY) {
        int32_t kc = AKeyEvent_getKeyCode(ev);
        int32_t action = AKeyEvent_getAction(ev);
        int code = mapAndroidKey(kc);
        if (!code) return 0;
        if (action == AKEY_EVENT_ACTION_DOWN) {
            if (!gInput.keyDown[code]) gInput.keyPressed[code] = true;
            gInput.keyDown[code] = true;
        } else if (action == AKEY_EVENT_ACTION_UP) {
            if (gInput.keyDown[code]) gInput.keyReleased[code] = true;
            gInput.keyDown[code] = false;
        }
        return 1;
    }
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        int32_t action = AMotionEvent_getAction(ev) & AMOTION_EVENT_ACTION_MASK;
        float x = AMotionEvent_getX(ev, 0);
        float y = AMotionEvent_getY(ev, 0);
        setMouse(x, y);
        if (action == AMOTION_EVENT_ACTION_DOWN) {
            gInput.mouseDown[0] = 1;
            gInput.mousePressed[0] = 1;
            gSwipeX = x; gSwipeY = y;
            gSwiped = false;
            gMulti = false;
        } else if (action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
            gMulti = true;
            gInput.mouseDown[0] = 0;      // 多指时不算点击，免得误触发按钮
        } else if (action == AMOTION_EVENT_ACTION_MOVE) {
            float dx = x - gSwipeX, dy = y - gSwipeY;
            float step = dpToPx(26);
            if (step < 8) step = 8;
            if (fabsf(dx) > step || fabsf(dy) > step) {
                if (fabsf(dx) > fabsf(dy)) tapKey(dx > 0 ? K_RIGHT : K_LEFT);
                else tapKey(dy > 0 ? K_DOWN : K_UP);
                // 从新位置重新起算，这样一次按住就能连续换方向
                gSwipeX = x; gSwipeY = y;
                gSwiped = true;
            }
        } else if (action == AMOTION_EVENT_ACTION_UP) {
            if (gMulti) {
                if (!gSwiped) tapKey(K_SPACE);
                gMulti = false;
            } else if (!gSwiped) {
                gInput.mouseReleased[0] = 1;
            }
            gInput.mouseDown[0] = 0;
            gSwiped = false;
        } else if (action == AMOTION_EVENT_ACTION_CANCEL) {
            gInput.mouseDown[0] = 0;
            gSwiped = false;
            gMulti = false;
        }
        return 1;
    }
    return 0;
}

static void handleCmd(android_app* app, int32_t cmd) {
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app->window) initGL();
            break;
        case APP_CMD_TERM_WINDOW:
            destroyGL();
            break;
        case APP_CMD_GAINED_FOCUS:
            gInput.focus = true;
            break;
        case APP_CMD_LOST_FOCUS:
            gInput.focus = false;
            break;
        default:
            break;
    }
}

// 从 assets 里读游戏包
static bool loadGameFromAssets(const char* name, std::string& out, std::string& err) {
    if (!gApp || !gApp->activity || !gApp->activity->assetManager) { err = "没有 assetManager"; return false; }
    AAsset* a = AAssetManager_open(gApp->activity->assetManager, name, AASSET_MODE_BUFFER);
    if (!a) { err = std::string("assets 里没有 ") + name; return false; }
    off_t n = AAsset_getLength(a);
    out.resize((size_t)n);
    int got = (int)AAsset_read(a, &out[0], (size_t)n);
    AAsset_close(a);
    if (got <= 0) { err = "assets 里的游戏包是空的"; return false; }
    out.resize((size_t)got);
    return true;
}

void android_main(android_app* app) {
    gApp = app;
    app->onAppCmd = handleCmd;
    app->onInputEvent = handleInput;

    // 先把 .ggp 读进内存并挂上资源表：之后 loadProjectCfg("") 就能从包里取文件
    std::string blob, err;
    for (int i = 0; i < 200 && !loadGameFromAssets("game.ggp", blob, err); i++) {
        // 有些设备 assets 打开会慢一点，等一小会儿再试
        halSleepMs(30);
        int events = 0;
        android_poll_source* src = 0;
        while (ALooper_pollOnce(0, 0, &events, (void**)&src) >= 0) {
            if (src) src->process(app, src);
        }
    }
    if (blob.empty()) {
        LOGE("读不到 assets/game.ggp：%s", err.c_str());
        return;
    }
    if (!loadBundleFromBytes(blob, err)) {
        LOGE("游戏包解析失败：%s", err.c_str());
        return;
    }

    ProjCfg cfg;
    if (!loadProjectCfg("", cfg, err)) {
        LOGE("项目配置读取失败：%s", err.c_str());
        return;
    }
    LOGI("启动 %s（%d x %d）", cfg.title.c_str(), cfg.winW, cfg.winH);

    // 剩下的交给公共主循环：和 Windows 版走的是同一份代码
    runProject(cfg, 0, false);
    destroyGL();
}
