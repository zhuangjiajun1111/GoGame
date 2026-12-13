// GoGameScript 内置函数（引擎 API）与对象属性/方法
#include "ggs_engine.h"
#include "ggs_native.h"
#include "ggs_bind.h"
#include "ggs_vm.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

#define EN (*vm.engine)
// 没有 vm 参数的辅助函数用这个
#define EG (*engineGlobal())

static double argN(std::vector<Value>& a, size_t i, double def = 0) {
    if (i >= a.size()) return def;
    return toNum(a[i]);
}
static int argI(std::vector<Value>& a, size_t i, int def = 0) {
    if (i >= a.size()) return def;
    return (int)toNum(a[i]);
}
static std::string argS(std::vector<Value>& a, size_t i, const char* def = "") {
    if (i >= a.size()) return def;
    return valToStr(a[i]);
}
static bool argB(std::vector<Value>& a, size_t i, bool def = false) {
    if (i >= a.size()) return def;
    return isTruthy(a[i]);
}
// 颜色：支持 (r,g,b) 分量或打包色值
static int takeColor(const std::vector<Value>& a, size_t i, uint32_t& c) {
    if (i + 2 < a.size() && isNum(a[i]) && isNum(a[i + 1]) && isNum(a[i + 2]) &&
        toNum(a[i]) <= 255 && toNum(a[i + 1]) <= 255 && toNum(a[i + 2]) <= 255) {
        int al = 255;
        if (i + 3 < a.size() && isNum(a[i + 3]) && toNum(a[i + 3]) <= 255) al = (int)toNum(a[i + 3]);
        c = rgba((int)toNum(a[i]), (int)toNum(a[i + 1]), (int)toNum(a[i + 2]), al);
        return (al != 255 && i + 3 < a.size()) ? 4 : 3;
    }
    if (i < a.size()) {
        c = (uint32_t)toNum(a[i]);
        if ((c >> 24) == 0) c |= 0xFF000000u;
        return 1;
    }
    c = 0xFF000000u;
    return 0;
}

static Node* actorOf(VM& vm, const Value& v) {
    if (v.t != V_HANDLE || v.ht != H_ACTOR) return 0;
    return EN.getActor(v.h);
}
static Node* argActor(VM& vm, std::vector<Value>& a, size_t i) {
    if (i >= a.size()) return 0;
    return actorOf(vm, a[i]);
}
static int argTaskId(const Value& v) { return (v.t == V_HANDLE && v.ht == H_TASK) ? v.h : 0; }

// ---------------- 系统 ----------------
static Value n_print(VM& vm, std::vector<Value>& a) {
    (void)vm;
    for (size_t i = 0; i < a.size(); i++) {
        if (i) printf(" ");
        printf("%s", valToStr(a[i]).c_str());
    }
    printf("\n");
    fflush(stdout);
    return vNull();
}

static Value n_createWindow(VM& vm, std::vector<Value>& a) {
    int w = argI(a, 0, 800), h = argI(a, 1, 600);
    std::string t = argS(a, 2, "GoGame");
    EN.title = t;
    if (!EN.createdNow) {
        fbInit(EN.fb, w, h);
        halInit(EN.fb.w, EN.fb.h, t.c_str());
        EN.createdNow = true;
        EN.created = !halIsHeadless();
    } else {
        fbInit(EN.fb, w, h);
    }
    // 内存受限平台（ESP32）fbInit 可能缩小画布，逻辑坐标跟随实际画布
    EN.winW = EN.fb.w;
    EN.winH = EN.fb.h;
    (void)vm;
    return vNull();
}

static Value n_setTitle(VM& vm, std::vector<Value>& a) {
    EN.title = argS(a, 0, "GoGame");
    halSetTitle(EN.title.c_str());
    (void)vm;
    return vNull();
}

static Value n_setFPS(VM& vm, std::vector<Value>& a) {
    int f = argI(a, 0, 60);
    if (f < 1) f = 1;
    if (f > 240) f = 240;
    EN.targetFPS = f;
    EN.minFrameTime = 1.0 / f;
    (void)vm;
    return vNull();
}

static Value n_fullscreen(VM& vm, std::vector<Value>& a) {
    halSetFullscreen(argB(a, 0, true));
    (void)vm;
    return vNull();
}

static Value n_quit(VM& vm, std::vector<Value>& a) {
    EN.wantQuit = true;
    (void)vm; (void)a;
    return vNull();
}

static Value n_restart(VM& vm, std::vector<Value>& a) {
    EN.needRestart = true;
    (void)vm; (void)a;
    return vNull();
}

static Value n_time(VM& vm, std::vector<Value>& a) {
    (void)a;
    return vNum(EN.now - EN.startTime);
}
static Value n_dt(VM& vm, std::vector<Value>& a) { (void)a; return vNum(EN.dt); }
static Value n_fps(VM& vm, std::vector<Value>& a) {
    (void)a;
    return vNum(EN.dt > 0 ? 1.0 / EN.dt : 0);
}
static Value n_frame(VM& vm, std::vector<Value>& a) { (void)a; return vInt((i64)EN.frameCount); }
static Value n_width(VM& vm, std::vector<Value>& a) { (void)a; return vInt(EN.fb.w ? EN.fb.w : EN.winW); }
static Value n_height(VM& vm, std::vector<Value>& a) { (void)a; return vInt(EN.fb.h ? EN.fb.h : EN.winH); }

// ---------------- 数学 ----------------
static Value n_random(VM& vm, std::vector<Value>& a) {
    (void)vm;
    double lo = argN(a, 0, 0), hi = argN(a, 1, 1);
    double r = (double)rand() / RAND_MAX;
    return vNum(lo + (hi - lo) * r);
}
static Value n_randomInt(VM& vm, std::vector<Value>& a) {
    (void)vm;
    int lo = argI(a, 0, 0), hi = argI(a, 1, 10);
    if (hi < lo) { int t = lo; lo = hi; hi = t; }
    return vInt(lo + rand() % (hi - lo + 1));
}
#define MATH1(name, expr) \
    static Value n_##name(VM& vm, std::vector<Value>& a) { (void)vm; double x = argN(a, 0); return vNum(expr); }
MATH1(sin, std::sin(x))
MATH1(cos, std::cos(x))
MATH1(tan, std::tan(x))
MATH1(asin, std::asin(x))
MATH1(acos, std::acos(x))
MATH1(atan, std::atan(x))
MATH1(sqrt, x < 0 ? 0 : std::sqrt(x))
MATH1(abs, std::fabs(x))
MATH1(floor, std::floor(x))
MATH1(ceil, std::ceil(x))
MATH1(round, std::floor(x + 0.5))
MATH1(deg, x * 180.0 / 3.14159265358979)
MATH1(rad, x * 3.14159265358979 / 180.0)
MATH1(sign, x > 0 ? 1 : (x < 0 ? -1 : 0))

static Value n_atan2(VM& vm, std::vector<Value>& a) { (void)vm; return vNum(std::atan2(argN(a, 0), argN(a, 1))); }
static Value n_pow(VM& vm, std::vector<Value>& a) { (void)vm; return vNum(std::pow(argN(a, 0), argN(a, 1))); }
static Value n_min(VM& vm, std::vector<Value>& a) {
    (void)vm;
    double m = argN(a, 0);
    for (size_t i = 1; i < a.size(); i++) m = std::min(m, toNum(a[i]));
    return vNum(m);
}
static Value n_max(VM& vm, std::vector<Value>& a) {
    (void)vm;
    double m = argN(a, 0);
    for (size_t i = 1; i < a.size(); i++) m = std::max(m, toNum(a[i]));
    return vNum(m);
}
static Value n_lerp(VM& vm, std::vector<Value>& a) {
    (void)vm;
    return vNum(argN(a, 0) + (argN(a, 1) - argN(a, 0)) * argN(a, 2, 0));
}
static Value n_clamp(VM& vm, std::vector<Value>& a) {
    (void)vm;
    return vNum(clampd(argN(a, 0), argN(a, 1), argN(a, 2)));
}
static Value n_dist(VM& vm, std::vector<Value>& a) {
    (void)vm;
    double dx = argN(a, 2) - argN(a, 0), dy = argN(a, 3) - argN(a, 1);
    return vNum(std::sqrt(dx * dx + dy * dy));
}
static Value n_rgb(VM& vm, std::vector<Value>& a) {
    (void)vm;
    return vInt(rgba(argI(a, 0), argI(a, 1), argI(a, 2), (int)argN(a, 3, 255)));
}
static Value n_len(VM& vm, std::vector<Value>& a) {
    (void)vm;
    if (a.empty()) return vInt(0);
    if (a[0].t == V_ARR) return vInt((i64)asArr(a[0])->v.size());
    if (a[0].t == V_STR) return vInt((i64)asStr(a[0]).size());
    return vInt(0);
}
static Value n_str(VM& vm, std::vector<Value>& a) { (void)vm; return vStr(valToStr(a.empty() ? vNull() : a[0])); }
static Value n_num(VM& vm, std::vector<Value>& a) { (void)vm; return vNum(a.empty() ? 0 : toNum(a[0])); }
static Value n_int(VM& vm, std::vector<Value>& a) { (void)vm; return vInt(a.empty() ? 0 : toInt(a[0])); }
static Value n_bool(VM& vm, std::vector<Value>& a) { (void)vm; return vBool(a.empty() ? false : isTruthy(a[0])); }
static Value n_type(VM& vm, std::vector<Value>& a) { (void)vm; return vStr(a.empty() ? "null" : valTypeName(a[0])); }

// ---------------- 绘制 ----------------
static Value n_clear(VM& vm, std::vector<Value>& a) {
    uint32_t c;
    takeColor(a, 0, c);
    EN.bgColor = c;
    fbClear(EN.fb, c);
    EN.clearedThisFrame = true;
    (void)vm;
    return vNull();
}
static Value n_fillRect(VM& vm, std::vector<Value>& a) {
    if (!vm.engine) return vNull();
    double x = argN(a, 0), y = argN(a, 1), w = argN(a, 2), h = argN(a, 3);
    uint32_t c;
    takeColor(a, 4, c);
    double al = colA(c) / 255.0;
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbFillRect(EN.fb, x + ox, y + oy, w, h, c, al);
    return vNull();
}
static Value n_rect(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1), w = argN(a, 2), h = argN(a, 3);
    uint32_t c;
    takeColor(a, 4, c);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbRect(EN.fb, x + ox, y + oy, w, h, c, 1.5, colA(c) / 255.0);
    (void)vm;
    return vNull();
}
static Value n_fillCircle(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1), r = argN(a, 2);
    uint32_t c;
    takeColor(a, 3, c);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbFillCircle(EN.fb, x + ox, y + oy, r, c, colA(c) / 255.0);
    (void)vm;
    return vNull();
}
static Value n_circle(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1), r = argN(a, 2);
    uint32_t c;
    takeColor(a, 3, c);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbCircle(EN.fb, x + ox, y + oy, r, c, 1.5, colA(c) / 255.0);
    (void)vm;
    return vNull();
}
static Value n_line(VM& vm, std::vector<Value>& a) {
    double x0 = argN(a, 0), y0 = argN(a, 1), x1 = argN(a, 2), y1 = argN(a, 3);
    uint32_t c;
    takeColor(a, 4, c);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbLine(EN.fb, x0 + ox, y0 + oy, x1 + ox, y1 + oy, c, argN(a, 8, 1.0), colA(c) / 255.0);
    (void)vm;
    return vNull();
}
static Value n_text(VM& vm, std::vector<Value>& a) {
    std::string s = argS(a, 0);
    double x = argN(a, 1), y = argN(a, 2);
    double size = argN(a, 3, 20);
    uint32_t c;
    takeColor(a, 4, c);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    halDrawText(EN.fb, x + ox, y + oy, s, size, c, colA(c) / 255.0, false);
    (void)vm;
    return vNull();
}
static Value n_uiText(VM& vm, std::vector<Value>& a) {
    std::string s = argS(a, 0);
    double x = argN(a, 1), y = argN(a, 2);
    double size = argN(a, 3, 20);
    uint32_t c;
    takeColor(a, 4, c);
    // 走 UI 队列：屏幕坐标 + 画在所有场景节点之上
    DrawCmd d;
    d.kind = 0;
    d.text = s;
    d.a = x; d.b = y; d.size = size; d.color = c;
    EN.overlay.push_back(d);
    (void)vm;
    return vNull();
}
static Value n_uiRect(VM& vm, std::vector<Value>& a) {
    DrawCmd d;
    d.a = argN(a, 0);
    d.b = argN(a, 1);
    d.c = argN(a, 2, 100);
    d.d = argN(a, 3, 100);
    uint32_t col;
    int used = takeColor(a, 4, col);
    if (used <= 0) used = 1;
    d.color = col;
    size_t k = 4 + (size_t)used;
    bool fill = (k < a.size()) ? isTruthy(a[k]) : false;
    d.e = (k + 1 < a.size()) ? toNum(a[k + 1]) : 1.5;
    d.kind = fill ? 2 : 1;
    EN.overlay.push_back(d);
    (void)vm;
    return vNull();
}
static Value n_textWidth(VM& vm, std::vector<Value>& a) {
    (void)vm;
    return vNum(halMeasureText(argS(a, 0), argN(a, 1, 20), false));
}
static Value n_triangle(VM& vm, std::vector<Value>& a) {
    uint32_t c;
    takeColor(a, 6, c);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbTriangle(EN.fb, argN(a, 0) + ox, argN(a, 1) + oy, argN(a, 2) + ox, argN(a, 3) + oy,
               argN(a, 4) + ox, argN(a, 5) + oy, c, colA(c) / 255.0);
    (void)vm;
    return vNull();
}

// ---------------- 图片 ----------------
static Value n_loadImage(VM& vm, std::vector<Value>& a) {
    std::string p = argS(a, 0);
    int idx = EN.loadImageCached(p);
    if (idx < 0) { EN.setError("找不到图片：" + p); return vNull(); }
    return vHandle(idx, H_IMAGE);
}
static Value n_drawImage(VM& vm, std::vector<Value>& a) {
    if (a.empty() || a[0].t != V_HANDLE || a[0].ht != H_IMAGE) return vNull();
    int idx = a[0].h;
    if (idx < 0 || idx >= (int)EN.images.size() || !EN.images[idx]) return vNull();
    double x = argN(a, 1), y = argN(a, 2);
    double sc = argN(a, 3, 1), al = argN(a, 4, 1);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    Image* im = EN.images[idx];
    fbDrawImageSub(EN.fb, *im, 0, 0, im->w, im->h, x + ox, y + oy, im->w * sc, im->h * sc, al, false);
    (void)vm;
    return vNull();
}
static Value n_image(VM& vm, std::vector<Value>& a) {
    std::string p = argS(a, 0);
    int idx = EN.loadImageCached(p);
    if (idx < 0) { EN.setError("找不到图片：" + p); return vNull(); }
    double x = argN(a, 1), y = argN(a, 2);
    double sc = argN(a, 3, 1), al = argN(a, 4, 1);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    Image* im = EN.images[idx];
    fbDrawImageSub(EN.fb, *im, 0, 0, im->w, im->h, x + ox, y + oy, im->w * sc, im->h * sc, al, false);
    (void)vm;
    return vNull();
}
static Value n_drawRotated(VM& vm, std::vector<Value>& a) {
    if (a.empty() || a[0].t != V_HANDLE) return vNull();
    int idx = a[0].h;
    if (idx < 0 || idx >= (int)EN.images.size()) return vNull();
    Image* im = EN.images[idx];
    double x = argN(a, 1), y = argN(a, 2), ang = argN(a, 3), sc = argN(a, 4, 1), al = argN(a, 5, 1);
    double ox = EN.camActive ? -EN.camX : 0, oy = EN.camActive ? -EN.camY : 0;
    fbDrawImage(EN.fb, *im, x + ox - im->w * sc / 2, y + oy - im->h * sc / 2, sc, sc, ang, al, false, false, 0, 0, 0, 0);
    (void)vm;
    return vNull();
}
static int imgArg(VM& vm, std::vector<Value>& a, size_t i) {
    if (i >= a.size()) return -1;
    if (a[i].t == V_HANDLE && a[i].ht == H_IMAGE) return a[i].h;
    if (a[i].t == V_STR) return EN.loadImageCached(asStr(a[i]));
    (void)vm;
    return -1;
}
static Value n_imageWidth(VM& vm, std::vector<Value>& a) {
    int idx = imgArg(vm, a, 0);
    if (idx < 0) return vInt(0);
    if (idx < 0 || idx >= (int)EN.images.size()) return vInt(0);
    (void)vm;
    return vInt(EN.images[idx]->w);
}
static Value n_imageHeight(VM& vm, std::vector<Value>& a) {
    int idx = imgArg(vm, a, 0);
    if (idx < 0) return vInt(0);
    if (idx < 0 || idx >= (int)EN.images.size()) return vInt(0);
    (void)vm;
    return vInt(EN.images[idx]->h);
}

// ---------------- 角色 ----------------
static Value n_actor(VM& vm, std::vector<Value>& a) {
    Node* ac = EN.addNode("actor", "", 0);
    ac->x = EN.winW / 2.0;
    ac->y = EN.winH / 2.0;
    ac->w = 32;
    ac->h = 32;
    size_t i = 0;
    if (i < a.size() && (a[i].t == V_STR)) {
        int idx = EN.loadImageCached(asStr(a[i]));
        if (idx >= 0) {
            ac->img = idx;
            ac->w = EN.images[idx]->w;
            ac->h = EN.images[idx]->h;
        } else {
            EN.setError("找不到角色图片：" + asStr(a[i]));
        }
        i++;
    } else if (i < a.size() && a[i].t == V_HANDLE && a[i].ht == H_IMAGE) {
        ac->img = a[i].h;
        ac->w = EN.images[a[i].h]->w;
        ac->h = EN.images[a[i].h]->h;
        i++;
    }
    if (i < a.size() && isNum(a[i])) { ac->x = toNum(a[i]); i++; }
    if (i < a.size() && isNum(a[i])) { ac->y = toNum(a[i]); i++; }
    if (i < a.size() && isNum(a[i])) { ac->w = toNum(a[i]); i++; }
    if (i < a.size() && isNum(a[i])) { ac->h = toNum(a[i]); i++; }
    (void)vm;
    return vHandle(ac->id, H_ACTOR);
}
static Value n_removeActor(VM& vm, std::vector<Value>& a) {
    Node* ac = argActor(vm, a, 0);
    if (ac) EN.removeActor(ac->id);
    return vNull();
}
static Value n_actorCount(VM& vm, std::vector<Value>& a) {
    (void)vm; (void)a;
    int n = 0;
    for (size_t i = 0; i < EN.nodes.size(); i++) if (EN.nodes[i]->alive) n++;
    return vInt(n);
}
static Value n_findActor(VM& vm, std::vector<Value>& a) {
    std::string nm = argS(a, 0);
    for (size_t i = 0; i < EN.nodes.size(); i++)
        if (EN.nodes[i]->alive && EN.nodes[i]->name == nm) return vHandle(EN.nodes[i]->id, H_ACTOR);
    (void)vm;
    return vNull();
}
static Value n_actors(VM& vm, std::vector<Value>& a) {
    (void)a;
    Value r = vArr();
    GArr* g = asArr(r);
    for (size_t i = 0; i < EN.nodes.size(); i++)
        if (EN.nodes[i]->alive) g->v.push_back(vHandle(EN.nodes[i]->id, H_ACTOR));
    (void)vm;
    return r;
}

static Value n_automove(VM& vm, std::vector<Value>& a) {
    Node* ac = argActor(vm, a, 0);
    if (!ac) { EN.setError("automove 需要传入角色，例如 automove(hero, 220)"); return vNull(); }
    ac->autoMove = true;
    ac->speed = argN(a, 1, 200);
    EN.heroId = ac->id;
    return vNull();
}

static Value n_autobackgroundmove(VM& vm, std::vector<Value>& a) {
    Node* ac = argActor(vm, a, 0);
    if (!ac) { EN.setError("autobackgroundmove 第一个参数要传角色"); return vNull(); }
    int img = -1;
    if (a.size() > 1) {
        if (a[1].t == V_HANDLE && a[1].ht == H_IMAGE) img = a[1].h;
        else if (a[1].t == V_STR) img = EN.loadImageCached(asStr(a[1]));
    }
    EN.heroId = ac->id;
    ac->autoMove = true;
    EN.camActive = true;
    EN.bgImage = img;
    if (a.size() > 2) EN.bgMode = argS(a, 2, "repeat");
    EN.bgParallax = argN(a, 3, 1.0);
    EN.camX = ac->x - EN.winW / 2.0;
    EN.camY = ac->y - EN.winH / 2.0;
    return vNull();
}

static Value n_autoCamera(VM& vm, std::vector<Value>& a) {
    EN.camActive = argB(a, 0, true);
    (void)vm;
    return vNull();
}
static Value n_setCamera(VM& vm, std::vector<Value>& a) {
    EN.camActive = false;
    EN.camX = argN(a, 0) - EN.winW / 2.0;
    EN.camY = argN(a, 1) - EN.winH / 2.0;
    (void)vm;
    return vNull();
}
static Value n_cameraX(VM& vm, std::vector<Value>& a) { (void)a; (void)vm; return vNum(EN.camX + EN.winW / 2.0); }
static Value n_cameraY(VM& vm, std::vector<Value>& a) { (void)a; (void)vm; return vNum(EN.camY + EN.winH / 2.0); }
static Value n_bgMode(VM& vm, std::vector<Value>& a) {
    EN.bgMode = argS(a, 0, "repeat");
    EN.bgParallax = argN(a, 1, 1.0);
    (void)vm;
    return vNull();
}
static Value n_setBackground(VM& vm, std::vector<Value>& a) {
    int img = -1;
    if (!a.empty()) {
        if (a[0].t == V_HANDLE && a[0].ht == H_IMAGE) img = a[0].h;
        else if (a[0].t == V_STR) img = EN.loadImageCached(asStr(a[0]));
    }
    EN.bgImage = img;
    (void)vm;
    return vNull();
}
// 背景绘制尺寸：默认跟图片一样大。设了之后平铺/居中都用这个尺寸，
// 可以把 64x64 的图铺成 256x256 的格子，也可以把大图缩小当远景。
static Value n_setBackgroundSize(VM& vm, std::vector<Value>& a) {
    EN.bgW = argN(a, 0, 0);
    EN.bgH = argN(a, 1, 0);
    (void)vm;
    return vNull();
}
static Value n_backgroundSize(VM& vm, std::vector<Value>& a) {
    double w = EN.bgW, h = EN.bgH;
    if ((w <= 0 || h <= 0) && EN.bgImage >= 0 && EN.bgImage < (int)EN.images.size()) {
        Image* im = EN.images[EN.bgImage];
        if (im) {
            if (w <= 0) w = im->w;
            if (h <= 0) h = im->h;
        }
    }
    (void)vm; (void)a;
    Value r = vArr();
    GArr* g = asArr(r);
    if (g) { g->v.push_back(vNum(w)); g->v.push_back(vNum(h)); }
    return r;
}

static Value n_collide(VM& vm, std::vector<Value>& a) {
    Node* x = argActor(vm, a, 0);
    Node* y = argActor(vm, a, 1);
    if (!x || !y) return vBool(false);
    return vBool(EN.nodesOverlap(x->id, y->id, 0));
}
static Value n_distance(VM& vm, std::vector<Value>& a) {
    Node* x = argActor(vm, a, 0);
    Node* y = argActor(vm, a, 1);
    if (!x || !y) return vNum(0);
    double dx = x->x - y->x, dy = x->y - y->y;
    return vNum(std::sqrt(dx * dx + dy * dy));
}
static Value n_onCollision(VM& vm, std::vector<Value>& a) {
    Node* x = argActor(vm, a, 0);
    Node* y = argActor(vm, a, 1);
    if (!x || !y) { EN.setError("onCollision(角色A, 角色B, 函数)"); return vNull(); }
    if (a.size() < 3 || a[2].t != V_FUNC) { EN.setError("onCollision 第三个参数要是函数名"); return vNull(); }
    CollisionEv ev;
    ev.a = x->id; ev.b = y->id; ev.fn = a[2]; ev.prev = false;
    EN.collisionEvents.push_back(ev);
    return vNull();
}
static Value n_anim(VM& vm, std::vector<Value>& a) {
    Node* ac = argActor(vm, a, 0);
    if (!ac) return vNull();
    ac->animCols = argI(a, 1, 1);
    ac->animRows = argI(a, 2, 1);
    ac->animCount = ac->animCols * ac->animRows;
    ac->animFPS = argN(a, 3, 8);
    ac->animFrame = 0;
    ac->animTime = 0;
    (void)vm;
    return vNull();
}
static Value n_tween(VM& vm, std::vector<Value>& a) {
    Node* ac = argActor(vm, a, 0);
    if (!ac) { EN.setError("tween(角色, \"x\", 目标值, 秒数)"); return vNull(); }
    std::string f = argS(a, 1, "x");
    TweenEv tw;
    tw.nodeId = ac->id;
    tw.dur = argN(a, 3, 1);
    tw.to = argN(a, 2, 0);
    tw.ease = argI(a, 4, 3);
    if (a.size() > 5 && a[5].t == V_FUNC) tw.onDone = a[5];
    if (f == "x") { tw.field = 0; tw.from = ac->x; }
    else if (f == "y") { tw.field = 1; tw.from = ac->y; }
    else if (f == "angle") { tw.field = 2; tw.from = ac->angle; }
    else if (f == "alpha") { tw.field = 3; tw.from = ac->alpha; }
    else if (f == "scale") { tw.field = 4; tw.from = ac->sx; }
    else if (f == "w") { tw.field = 5; tw.from = ac->w; }
    else if (f == "h") { tw.field = 6; tw.from = ac->h; }
    else { EN.setError("tween 不支持属性 " + f); return vNull(); }
    EN.tweens.push_back(tw);
    (void)vm;
    return vNull();
}
static Value n_shake(VM& vm, std::vector<Value>& a) {
    EN.shakeAmt = argN(a, 0, 6);
    EN.shakeDur = argN(a, 1, 0.3);
    EN.shakeTime = EN.shakeDur;
    (void)vm;
    return vNull();
}
static Value n_particles(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1);
    int n = argI(a, 2, 10);
    uint32_t c;
    takeColor(a, 3, c);
    double spread = argN(a, 7, 120);
    for (int i = 0; i < n; i++) {
        Particle p;
        p.x = x; p.y = y;
        double ang = (rand() % 360) * 3.14159265 / 180.0;
        double sp = spread * (0.3 + (rand() % 100) / 100.0);
        p.vx = std::cos(ang) * sp;
        p.vy = std::sin(ang) * sp;
        p.maxLife = 0.4 + (rand() % 100) / 150.0;
        p.life = p.maxLife;
        p.size = 2 + rand() % 3;
        p.gravity = 0;
        p.color = c;
        p.fade = 1;
        p.alive = true;
        EN.particles.push_back(p);
    }
    (void)vm;
    return vNull();
}

// ---------------- 输入 ----------------
static const HalInput& IN() { return halInput(); }
// 把一串参数解析成键码：支持 "space" / "跳跃"(动作名) / 65 / ["left","a"]
static Value makeArrOf(const std::vector<Value>& items) {
    Value r = vArr();
    GArr* g = asArr(r);
    if (g) g->v = items;
    return r;
}

static void collectKeys(VM& vm, const Value& v, std::vector<int>& out) {
    if (v.t == V_ARR) {
        GArr* g = asArr(v);
        if (g) for (size_t i = 0; i < g->v.size(); i++) collectKeys(vm, g->v[i], out);
        return;
    }
    if (isNum(v)) {
        int c = (int)toNum(v);
        if (c > 0 && c < 256) out.push_back(c);
        return;
    }
    std::string n = valToStr(v);
    std::vector<int> one;
    EN.keyResolveAll(n, one);
    out.insert(out.end(), one.begin(), one.end());
}

static Value n_key(VM& vm, std::vector<Value>& a) {
    if (a.empty()) return vBool(false);
    // 名字可以是：键名 "left"、自定义动作 "跳跃"、键码 65
    return vBool(EN.keyIsDown(valToStr(a[0])));
}
static Value n_keyPressed(VM& vm, std::vector<Value>& a) {
    if (a.empty()) return vBool(false);
    return vBool(EN.keyWasPressed(valToStr(a[0])));
}

// bindKey("跳跃", "space", "w", "up")
static Value n_bindKey(VM& vm, std::vector<Value>& a) {
    if (a.size() < 2) { EN.setError("bindKey(动作名, 键1, 键2, ...)"); return vNull(); }
    std::string action = argS(a, 0);
    if (action.empty()) { EN.setError("bindKey 的动作名不能为空"); return vNull(); }
    std::vector<int> codes;
    for (size_t i = 1; i < a.size(); i++) collectKeys(vm, a[i], codes);
    if (codes.empty()) {
        EN.setError("bindKey：'" + action + "' 没有可用的键名（可用 pressedKeys() 查键名）");
        return vNull();
    }
    EN.setBind(action, codes);
    return vNull();
}
static Value n_unbindKey(VM& vm, std::vector<Value>& a) {
    (void)vm;
    return vBool(EN.removeBind(argS(a, 0)));
}
static Value n_keysOf(VM& vm, std::vector<Value>& a) {
    (void)vm;
    std::vector<Value> out;
    std::string action = argS(a, 0);
    const KeyBind* b = EN.findBind(action);
    std::vector<int> codes;
    if (b) codes = b->codes;
    else {
        int c = EN.keyResolve(action);
        if (c) codes.push_back(c);
    }
    for (size_t i = 0; i < codes.size(); i++) {
        const char* nm = halKeyName(codes[i]);
        out.push_back(vStr(nm && *nm ? nm : std::to_string(codes[i])));
    }
    return makeArrOf(out);
}

// setMoveKeys(左, 右, 上, 下)，每个参数可以是键名、动作名或数组
static Value n_setMoveKeys(VM& vm, std::vector<Value>& a) {
    if (a.size() < 4) { EN.setError("setMoveKeys(左键, 右键, 上键, 下键)"); return vNull(); }
    for (int d = 0; d < 4; d++) {
        std::vector<int> codes;
        collectKeys(vm, a[d], codes);
        if (codes.empty()) {
            EN.setError("setMoveKeys：第 " + std::to_string(d + 1) + " 个参数没有可用的键名");
            return vNull();
        }
        EN.moveKeys[d] = codes;
    }
    return vNull();
}
static Value n_moveKeysOf(VM& vm, std::vector<Value>& a) {
    (void)vm;
    int d = -1;
    std::string s = argS(a, 0);
    if (s == "left" || s == "左" || s == "0") d = 0;
    else if (s == "right" || s == "右" || s == "1") d = 1;
    else if (s == "up" || s == "上" || s == "2") d = 2;
    else if (s == "down" || s == "下" || s == "3") d = 3;
    else d = argI(a, 0, -1);
    if (d < 0 || d > 3) return makeArrOf(std::vector<Value>());
    std::vector<Value> out;
    for (size_t i = 0; i < EN.moveKeys[d].size(); i++) {
        const char* nm = halKeyName(EN.moveKeys[d][i]);
        out.push_back(vStr(nm && *nm ? nm : std::to_string(EN.moveKeys[d][i])));
    }
    return makeArrOf(out);
}

static Value n_saveKeys(VM& vm, std::vector<Value>& a) {
    (void)vm;
    std::string path = argS(a, 0, "keys.txt");
    std::string err;
    if (!EN.saveKeyMap(path, err)) { EN.setError(err); return vBool(false); }
    return vBool(true);
}
static Value n_loadKeys(VM& vm, std::vector<Value>& a) {
    (void)vm;
    std::string path = argS(a, 0, "keys.txt");
    std::string err;
    if (!EN.loadKeyMap(path, err)) { EN.setError(err); return vBool(false); }
    return vBool(true);
}

// 调试用：把此刻按住的键名列出来，方便查名字
static Value n_pressedKeys(VM& vm, std::vector<Value>& a) {
    (void)vm; (void)a;
    const HalInput& in = halInput();
    std::vector<Value> out;
    for (int i = 0; i < 256; i++) {
        if (!in.keyDown[i]) continue;
        const char* nm = halKeyName(i);
        if (nm && *nm) out.push_back(vStr(nm));
        else out.push_back(vStr(std::to_string(i)));
    }
    return makeArrOf(out);
}
static Value n_keyName(VM& vm, std::vector<Value>& a) {
    (void)vm;
    int c = argI(a, 0);
    const char* nm = halKeyName(c);
    return vStr(nm && *nm ? nm : "");
}
static Value n_keyCode(VM& vm, std::vector<Value>& a) {
    (void)vm;
    return vInt(EN.keyResolve(argS(a, 0)));
}
static Value n_mouseX(VM& vm, std::vector<Value>& a) { (void)a; (void)vm; return vInt(IN().mouseX); }
static Value n_mouseY(VM& vm, std::vector<Value>& a) { (void)a; (void)vm; return vInt(IN().mouseY); }
static Value n_mouseDown(VM& vm, std::vector<Value>& a) {
    (void)vm;
    int b = argI(a, 0, 0);
    return vBool(IN().mouseDown[b & 1]);
}
static Value n_mouseClicked(VM& vm, std::vector<Value>& a) {
    (void)vm;
    int b = argI(a, 0, 0);
    return vBool(IN().mousePressed[b & 1]);
}
static Value n_onKey(VM& vm, std::vector<Value>& a) {
    std::vector<int> codes;
    if (!a.empty()) collectKeys(vm, a[0], codes);
    if (codes.empty()) {
        EN.setError("onKey 的按键名不认识：" + argS(a, 0) + "（可用 pressedKeys() 查键名）");
        return vNull();
    }
    if (a.size() < 2 || a[1].t != V_FUNC) { EN.setError("onKey(按键, 函数)"); return vNull(); }
    // 动作名可能绑了多个键，每个键都挂一条事件
    for (size_t i = 0; i < codes.size(); i++) {
        KeyEv ev;
        ev.code = codes[i];
        ev.fn = a[1];
        ev.prev = false;
        EN.keyEvents.push_back(ev);
    }
    return vNull();
}
static Value n_onClick(VM& vm, std::vector<Value>& a) {
    if (a.empty() || a[0].t != V_FUNC) { EN.setError("onClick(函数)"); return vNull(); }
    ClickEv ev;
    ev.button = argI(a, 1, 0);
    ev.fn = a[0];
    ev.prev = false;
    EN.clickEvents.push_back(ev);
    (void)vm;
    return vNull();
}

// ---------------- 音频 ----------------
static Value n_music(VM& vm, std::vector<Value>& a) {
    std::string p = argS(a, 0);
    int idx = EN.loadClipCached(p);
    if (idx < 0) { EN.setError("找不到音乐文件：" + p); return vNull(); }
    EN.musicHandle = idx;
    EN.musicVolume = argN(a, 1, 0.6);
    (void)vm;
    return vNull();
}
static Value n_musicVolume(VM& vm, std::vector<Value>& a) {
    EN.musicVolume = argN(a, 0, 0.6);
    (void)vm;
    return vNull();
}
static Value n_stopMusic(VM& vm, std::vector<Value>& a) {
    EN.musicHandle = -1;
    (void)vm; (void)a;
    return vNull();
}
static Value n_sound(VM& vm, std::vector<Value>& a) {
    std::string p = argS(a, 0);
    int idx = EN.loadClipCached(p);
    if (idx < 0) { EN.setError("找不到音效文件：" + p); return vNull(); }
    EN.playSound(idx, argN(a, 1, 1.0));
    (void)vm;
    return vNull();
}

// ---------------- 时间/调度 ----------------
static Value n_every(VM& vm, std::vector<Value>& a) {
    if (a.size() < 2 || a[1].t != V_FUNC) { EN.setError("every(秒数, 函数)"); return vNull(); }
    int id = EN.addTimer(argN(a, 0, 1), true, a[1]);
    (void)vm;
    return vInt(id + 1);
}
static Value n_after(VM& vm, std::vector<Value>& a) {
    if (a.size() < 2 || a[1].t != V_FUNC) { EN.setError("after(秒数, 函数)"); return vNull(); }
    int id = EN.addTimer(argN(a, 0, 1), false, a[1]);
    (void)vm;
    return vInt(id + 1);
}
static Value n_taskDone(VM& vm, std::vector<Value>& a) {
    int id = a.empty() ? 0 : argTaskId(a[0]);
    if (!id) return vBool(true);
    Task* t = vm.findTask(id);
    return vBool(!t || t->state == TS_DONE || t->state == TS_ERROR);
}

// ---------------- UI ----------------
static Value n_button(VM& vm, std::vector<Value>& a) {
    std::string s = argS(a, 0);
    double x = argN(a, 1, 0), y = argN(a, 2, 0), w = argN(a, 3, 120), h = argN(a, 4, 40);
    uint32_t c = rgba(60, 120, 220);
    Value fn;
    size_t ci = 5;
    if (ci < a.size() && a[ci].t == V_FUNC) { fn = a[ci]; ci++; }
    if (ci < a.size()) takeColor(a, ci, c);
    const HalInput& in = IN();
    bool hover = (in.mouseX >= x && in.mouseX <= x + w && in.mouseY >= y && in.mouseY <= y + h);
    uint32_t cc = c;
    if (hover) cc = rgba(std::min(255, colR(c) + 40), std::min(255, colG(c) + 40), std::min(255, colB(c) + 40));
    DrawCmd bg; bg.kind = 2; bg.a = x; bg.b = y; bg.c = w; bg.d = h; bg.color = cc;
    EN.overlay.push_back(bg);
    DrawCmd bd; bd.kind = 1; bd.a = x; bd.b = y; bd.c = w; bd.d = h;
    bd.color = rgba(255, 255, 255, 60); bd.e = 1;
    EN.overlay.push_back(bd);
    double tw = halMeasureText(s, 18, false);
    DrawCmd tx; tx.kind = 0; tx.text = s; tx.a = x + (w - tw) / 2; tx.b = y + (h - 20) / 2;
    tx.size = 18; tx.color = rgba(255, 255, 255);
    EN.overlay.push_back(tx);
    bool clicked = hover && in.mousePressed[0];
    if (clicked && fn.t == V_FUNC) { std::vector<Value> aa; EN.spawnTask((int)fn.n, aa); }
    (void)vm;
    return vBool(clicked);
}
static Value n_bar(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1), w = argN(a, 2, 100), h = argN(a, 3, 16);
    double v = argN(a, 4, 0), m = argN(a, 5, 100);
    uint32_t c = rgba(80, 220, 120);
    if (a.size() > 6) takeColor(a, 6, c);
    DrawCmd bg2; bg2.kind = 2; bg2.a = x; bg2.b = y; bg2.c = w; bg2.d = h;
    bg2.color = rgba(0, 0, 0, 140);
    EN.overlay.push_back(bg2);
    double k = m > 0 ? clampd(v / m, 0, 1) : 0;
    DrawCmd fg; fg.kind = 2; fg.a = x; fg.b = y; fg.c = w * k; fg.d = h; fg.color = c;
    EN.overlay.push_back(fg);
    (void)vm;
    return vNull();
}
static Value n_label(VM& vm, std::vector<Value>& a) {
    std::string s = argS(a, 0);
    double x = argN(a, 1), y = argN(a, 2), size = argN(a, 3, 18);
    uint32_t c = rgba(240, 240, 240);
    if (a.size() > 4) takeColor(a, 4, c);
    DrawCmd d;
    d.kind = 0;
    d.text = s;
    d.a = x; d.b = y; d.size = size; d.color = c;
    EN.overlay.push_back(d);
    (void)vm;
    return vNull();
}

// ---------------- 场景 / 存档 ----------------
static Value n_goScene(VM& vm, std::vector<Value>& a) {
    // 只登记，帧末由 Engine::frame() 统一切换（否则会释放正在运行的当前任务）
    EN.unit().pendingScene = argS(a, 0);
    (void)vm;
    return vNull();
}
static Value n_sceneName(VM& vm, std::vector<Value>& a) {
    (void)a;
    ScriptUnit& u = EN.unit();
    if (u.curScene >= 0 && u.curScene < (int)u.scenes.size()) return vStr(u.scenes[u.curScene]);
    (void)vm;
    return vStr("");
}
static Value n_save(VM& vm, std::vector<Value>& a) {
    std::string key = argS(a, 0);
    std::string val = valRepr(a.size() > 1 ? a[1] : vNull());
    // 读取已有内容（路径由 HAL 决定：桌面上是当前目录，Android 是应用私有目录）
    std::string path = halUserPath("ggsave.txt");
    std::map<std::string, std::string> kv;
    {
        FILE* f = fopen(path.c_str(), "rb");
        if (f) {
            char line[1024];
            while (fgets(line, sizeof(line), f)) {
                std::string s(line);
                while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
                size_t eq = s.find('=');
                if (eq != std::string::npos) kv[s.substr(0, eq)] = s.substr(eq + 1);
            }
            fclose(f);
        }
    }
    kv[key] = val;
    FILE* f = fopen(path.c_str(), "wb");
    if (f) {
        for (std::map<std::string, std::string>::iterator it = kv.begin(); it != kv.end(); ++it)
            fprintf(f, "%s=%s\n", it->first.c_str(), it->second.c_str());
        fclose(f);
    }
    (void)vm;
    return vNull();
}
static Value n_load(VM& vm, std::vector<Value>& a) {
    std::string key = argS(a, 0);
    std::string path = halUserPath("ggsave.txt");
    FILE* f = fopen(path.c_str(), "rb");
    if (f) {
        char line[1024];
        while (fgets(line, sizeof(line), f)) {
            std::string s(line);
            while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
            size_t eq = s.find('=');
            if (eq != std::string::npos && s.substr(0, eq) == key) {
                std::string v = s.substr(eq + 1);
                fclose(f);
                if (v.size() >= 2 && v[0] == '"' && v[v.size() - 1] == '"') return vStr(v.substr(1, v.size() - 2));
                if (v == "true") return vBool(true);
                if (v == "false") return vBool(false);
                if (v == "null") return vNull();
                return vNum(atof(v.c_str()));
            }
        }
        fclose(f);
    }
    (void)vm;
    return a.size() > 1 ? a[1] : vNull();
}
static Value n_version(VM& vm, std::vector<Value>& a) {
    (void)vm; (void)a;
    return vStr(ggsVersion());
}
// ---------------- 注册表 ----------------
// ---------------- 跨脚本共享 ----------------
static Value n_setShared(VM& vm, std::vector<Value>& a) {
    Engine* e = vm.engine;
    if (!e || a.empty()) return vNull();
    e->shared[argS(a, 0)] = a.size() > 1 ? a[1] : vNull();
    return vNull();
}

static Value n_getShared(VM& vm, std::vector<Value>& a) {
    Engine* e = vm.engine;
    if (!e || a.empty()) return vNull();
    std::map<std::string, Value>::iterator it = e->shared.find(argS(a, 0));
    if (it == e->shared.end()) return a.size() > 1 ? a[1] : vNull();
    return it->second;
}

static Value n_me(VM& vm, std::vector<Value>& a) {
    (void)a;
    Engine* e = vm.engine;
    if (!e) return vNull();
    int id = e->unit().actorId;
    if (!id) return vNull();
    return vHandle(id, H_ACTOR);
}

static Value n_scriptName(VM& vm, std::vector<Value>& a) {
    (void)a;
    Engine* e = vm.engine;
    if (!e) return vStr("");
    return vStr(e->unit().path);
}

// ================================================================
// 节点 / 碰撞箱 / 物理 / 场景（v1.1 新增）
// ================================================================
static Node* nodeOf(VM& vm, const Value& v) {
    if (v.t != V_HANDLE) return 0;
    if (v.ht == H_ACTOR || v.ht == H_ANY) return EN.getNode(v.h);
    return 0;
}
static Node* argNode(VM& vm, std::vector<Value>& a, size_t i) {
    if (i >= a.size()) return 0;
    return nodeOf(vm, a[i]);
}
static Shape* argShape(VM& vm, std::vector<Value>& a, size_t i) {
    (void)vm;
    if (i >= a.size() || a[i].t != V_HANDLE || a[i].ht != H_SHAPE) return 0;
    return EN.getShape(a[i].h);
}
static Value nodeVal(Node* n) { return n ? vHandle(n->id, H_ACTOR) : vNull(); }
static Value shapeVal(Shape* s) { return s ? vHandle(s->id, H_SHAPE) : vNull(); }

static void objSet(Value& o, const char* k, const Value& v) {
    GObj* g = asObj(o);
    if (!g) return;
    if (g->m.find(k) == g->m.end()) g->keys.push_back(k);
    g->m[k] = v;
}
static Value newObj() { return vObj(); }

// 从一个节点沿父链拼出路径，例如 /player/body
static std::string nodePathOf(Node* n) {
    std::vector<std::string> parts;
    int guard = 0;
    while (n && n->id != 0 && guard++ < 256) {
        parts.push_back(n->name.empty() ? ("node" + valToStr(vInt((i64)n->id))) : n->name);
        n = EG.getNode(n->parent);
    }
    std::string s;
    for (size_t i = parts.size(); i > 0; i--) s += "/" + parts[i - 1];
    return s.empty() ? "/" : s;
}

// ---------------- 节点基础 ----------------
static Value n_root(VM& vm, std::vector<Value>& a) {
    (void)vm; (void)a;
    return vHandle(0, H_ACTOR);
}

static Value n_node(VM& vm, std::vector<Value>& a) {
    std::string type = argS(a, 0, "node");
    std::string name = argS(a, 1, "");
    Node* n = EN.addNode(type, name, 0);
    (void)vm;
    return nodeVal(n);
}

static Value n_addNode(VM& vm, std::vector<Value>& a) {
    Node* p = argNode(vm, a, 0);
    if (!p) p = EN.getNode(0);
    std::string type = argS(a, 1, "node");
    std::string name = argS(a, 2, "");
    return nodeVal(EN.addNode(type, name, p->id));
}

static Value n_addChild(VM& vm, std::vector<Value>& a) {
    Node* p = argNode(vm, a, 0);
    Node* c = argNode(vm, a, 1);
    if (!p || !c) return vBool(false);
    EN.attachNode(c->id, p->id);
    return vBool(true);
}

static Value n_removeChild(VM& vm, std::vector<Value>& a) {
    Node* p = argNode(vm, a, 0);
    Node* c = argNode(vm, a, 1);
    if (!p || !c) return vNull();
    for (size_t i = 0; i < p->children.size(); i++)
        if (p->children[i] == c->id) { EN.detachNode(c->id); break; }
    return vNull();
}

static Value n_removeNode(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (n) EN.removeNode(n->id);
    return vNull();
}

static Value n_getParent(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    return nodeVal(EN.getNode(n->parent));
}

static Value n_getChildren(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    Value r = vArr();
    if (!n) return r;
    GArr* g = asArr(r);
    for (size_t i = 0; i < n->children.size(); i++) {
        Node* c = EN.getNode(n->children[i]);
        if (c) g->v.push_back(vHandle(c->id, H_ACTOR));
    }
    return r;
}

static Value n_getChild(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    std::string want = argS(a, 1);
    for (size_t i = 0; i < n->children.size(); i++) {
        Node* c = EN.getNode(n->children[i]);
        if (c && c->name == want) return vHandle(c->id, H_ACTOR);
    }
    return vNull();
}

static Value n_childCount(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vInt(n ? (i64)n->children.size() : 0);
}

static Value n_findNode(VM& vm, std::vector<Value>& a) {
    std::string path = argS(a, 0);
    Node* from = argNode(vm, a, 1);
    Node* r = EN.findNode(path, from ? from->id : 0);
    return nodeVal(r);
}

// ---------------- 脚本绑定与「调用别的节点」 ----------------
// 一个节点可以挂一个脚本（project.json 里 files[].actor / files[].actors），
// callOn 就是在这个节点自己的 VM 里同步执行它的一个函数，相当于 A 节点调用 B 节点的方法。
static Value n_scriptOf(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vStr("");
    ScriptUnit* u = EN.unitOfNode(n->id);
    if (u && !u->path.empty()) return vStr(u->path);
    return vStr(n->script);
}

static Value n_hasFunc(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vBool(false);
    ScriptUnit* u = EN.unitOfNode(n->id);
    if (!u || !u->compiled) return vBool(false);
    return vBool(u->chunk.findFunc(argS(a, 1)) >= 0);
}

static Value n_funcsOf(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    Value r = vArr();
    if (!n) return r;
    ScriptUnit* u = EN.unitOfNode(n->id);
    if (!u || !u->compiled) return r;
    GArr* g = asArr(r);
    for (size_t i = 0; i < u->chunk.funcs.size(); i++) g->v.push_back(vStr(u->chunk.funcs[i].name));
    return r;
}

static Value n_callOn(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n || a.size() < 2) return vNull();
    Engine& E = EN;
    int uidx = E.unitIndexOfNode(n->id);
    if (uidx < 0) return vNull();
    ScriptUnit* u = E.units[uidx];
    if (!u || !u->vm || !u->compiled) return vNull();
    int fi = u->chunk.findFunc(argS(a, 1));
    if (fi < 0) return vNull();
    // 递归保护：A 调 B、B 又调 A 时不至于把栈打爆
    if (E.callDepth >= 32) return vNull();
    std::vector<Value> args;
    for (size_t i = 2; i < a.size(); i++) args.push_back(a[i]);
    int saveUnit = E.activeUnit;
    E.activeUnit = uidx;
    E.callDepth++;
    bool ok = false;
    Value r = u->vm->callNow(fi, args, &ok);
    E.callDepth--;
    E.activeUnit = saveUnit;
    return ok ? r : vNull();
}


// ---------------- 动画 ----------------
static Value n_playAnim(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vBool(false);
    std::string want = argS(a, 1);
    bool restart = a.size() > 2 ? argB(a, 2) : true;
    // 子节点里可能有 anim 节点，动画组其实存在它身上
    int rc = EN.playAnimOn(n->id, want, restart);
    (void)vm;
    return vBool(rc >= 0);
}
static Value n_animName(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    (void)vm;
    return vStr(n ? EN.animNameOf(n->id) : "");
}
static Value n_animPlaying(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    (void)vm;
    return vBool(n ? n->animPlaying : false);
}
static Value n_stopAnim(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (n) n->animPlaying = false;
    (void)vm;
    return vNull();
}
static Value n_animNames(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    Value r = vArr();
    GArr* g = asArr(r);
    if (n && g) for (size_t i = 0; i < n->anims.size(); i++) g->v.push_back(vStr(n->anims[i].name));
    (void)vm;
    return r;
}
// 运行时加一组动画（不用改 project.json）
static Value n_addAnim(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    AnimClip c;
    c.name = argS(a, 1);
    c.from = (int)argN(a, 2, 0);
    c.to = (int)argN(a, 3, c.from);
    c.fps = argN(a, 4, 8);
    c.loop = a.size() > 5 ? argB(a, 5) : true;
    n->anims.push_back(c);
    if (n->animCount <= c.to) n->animCount = c.to + 1;
    (void)vm;
    return vNum((double)(n->anims.size() - 1));
}
// 让角色按移动方向自动切 run_right / run_left / run_up / run_down / run_idle
static Value n_autoAnim(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    n->animAuto = argS(a, 1);
    (void)vm;
    return vNull();
}
// 精灵图一键切帧：setSheet(角色, "hero.png", 列, 行, 帧数, 帧率)
static Value n_setSheet(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    int img = -1;
    if (a.size() > 1) {
        if (a[1].t == V_HANDLE && a[1].ht == H_IMAGE) img = a[1].h;
        else if (a[1].t == V_STR) img = EN.loadImageCached(asStr(a[1]));
    }
    if (img >= 0) n->img = img;
    n->animCols = argN(a, 2, 1);
    n->animRows = argN(a, 3, 1);
    n->animCount = (int)argN(a, 4, n->animCols * n->animRows);
    n->animFPS = argN(a, 5, 8);
    n->animFrame = 0;
    n->animTime = 0;
    (void)vm;
    return vNull();
}


// ---------------- 瓦片地图 ----------------
static Value n_tileAt(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0);
    (void)vm;
    if (!m) return vNum(0);
    return vNum(EN.tileIndexOf(m->id, (int)argN(a, 1, 0), (int)argN(a, 2, 0)));
}
static Value n_setTile(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0);
    if (!m || m->type != "tilemap") return vNull();
    int c = (int)argN(a, 1, 0), r = (int)argN(a, 2, 0), idx = (int)argN(a, 3, 0);
    if (c < 0 || r < 0 || c >= m->tileCols || r >= m->tileRows) return vNull();
    size_t k = (size_t)r * m->tileCols + c;
    if (k >= m->tiles.size()) m->tiles.resize(k + 1, 0);
    m->tiles[k] = idx;
    EN.rebuildTileShapes(m->id);     // 改了就得重建碰撞
    return vNull();
}
static Value n_fillTiles(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0);
    if (!m || m->type != "tilemap") return vNull();
    int idx = (int)argN(a, 1, 0);
    if (m->tileCols > 0 && m->tileRows > 0)
        m->tiles.assign((size_t)m->tileCols * m->tileRows, idx);
    EN.rebuildTileShapes(m->id);
    return vNull();
}
static Value n_tileWidth(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0); (void)vm;
    return vNum(m ? m->tileW : 0);
}
static Value n_tileHeight(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0); (void)vm;
    return vNum(m ? m->tileH : 0);
}
// 世界坐标 → 格子（返回 [-1,-1] 表示不在图上）
static Value n_worldToTile(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0);
    Value r = vArr();
    GArr* g = asArr(r);
    if (!m || m->tileW <= 0 || m->tileH <= 0) { if (g) { g->v.push_back(vNum(-1)); g->v.push_back(vNum(-1)); } return r; }
    double wx = argN(a, 1, 0), wy = argN(a, 2, 0);
    double gx, gy; EN.nodeWorldPos(m, gx, gy);
    double halfW = m->tileCols * m->tileW / 2.0, halfH = m->tileRows * m->tileH / 2.0;
    int c = (int)std::floor((wx - (gx - halfW)) / m->tileW);
    int rr = (int)std::floor((wy - (gy - halfH)) / m->tileH);
    if (g) { g->v.push_back(vNum(c)); g->v.push_back(vNum(rr)); }
    (void)vm;
    return r;
}
static Value n_solidTiles(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0);
    Value r = vArr();
    GArr* g = asArr(r);
    if (m && g) for (size_t i = 0; i < m->solidTiles.size(); i++) g->v.push_back(vNum(m->solidTiles[i]));
    (void)vm;
    return r;
}
static Value n_setSolidTiles(VM& vm, std::vector<Value>& a) {
    Node* m = argNode(vm, a, 0);
    if (!m) return vNull();
    m->solidTiles.clear();
    for (size_t i = 1; i < a.size(); i++) m->solidTiles.push_back((int)argN(a, i, 0));
    EN.rebuildTileShapes(m->id);
    (void)vm;
    return vNull();
}

static Value n_nodesWithScript(VM& vm, std::vector<Value>& a) {
    std::string want = argS(a, 0);
    Value r = vArr();
    GArr* g = asArr(r);
    for (size_t i = 1; i < EN.nodes.size(); i++) {
        Node* n = EN.nodes[i];
        if (!n || n->id == 0 || !n->alive) continue;   // 场景切换后旧节点只是标记删除
        ScriptUnit* u = EN.unitOfNode(n->id);
        std::string sp = u ? u->path : n->script;
        if (!want.empty() && sp == want) g->v.push_back(vHandle(n->id, H_ACTOR));
    }
    (void)vm;
    return r;
}

static Value n_nodeName(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vStr(n ? n->name : "");
}
static Value n_setNodeName(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (n) n->name = argS(a, 1);
    return vNull();
}
static Value n_nodeType(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vStr(n ? n->type : "");
}
static Value n_nodePath(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vStr(n ? nodePathOf(n) : "");
}
static Value n_isInTree(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vBool(n && EN.nodeInTree(n));
}

static Value n_reparent(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    Node* p = argNode(vm, a, 1);
    if (!n || !p) return vNull();
    if (argB(a, 2, false)) EN.setNodeParentKeepWorld(n->id, p->id);
    else EN.attachNode(n->id, p->id);
    return vNull();
}

static Value n_cloneNode(VM& vm, std::vector<Value>& a) {
    Node* src = argNode(vm, a, 0);
    if (!src) return vNull();
    bool deep = argB(a, 1, true);
    Node* dst = EN.addNode(src->type, src->name, src->parent >= 0 ? src->parent : 0);
    if (!dst) return vNull();
    int keepId = dst->id;
    std::vector<int> keepKids = dst->children;
    // 复制属性（保留 id / parent / children / shapes）
    double sx0 = dst->sx, sy0 = dst->sy;
    std::string nm = dst->name;
    *dst = *src;
    dst->id = keepId;
    dst->alive = true;
    dst->children = keepKids;
    dst->shapes.clear();
    dst->name = nm.empty() ? src->name : nm;
    dst->sx = sx0; dst->sy = sy0;
    (void)sx0; (void)sy0;
    for (size_t i = 0; i < src->shapes.size(); i++) {
        Shape* s = EN.getShape(src->shapes[i]);
        if (!s) continue;
        Shape* c = EN.addShape(dst->id, s->kind);
        if (!c) continue;
        int cid = c->id;
        *c = *s;
        c->id = cid;
        c->node = dst->id;
    }
    if (deep) {
        for (size_t i = 0; i < src->children.size(); i++) {
            Node* ch = EN.getNode(src->children[i]);
            if (!ch) continue;
            // 递归复制：借用一个临时 vector<Value> 调用自身
            std::vector<Value> args;
            args.push_back(vHandle(ch->id, H_ACTOR));
            args.push_back(vBool(true));
            Value nv = n_cloneNode(vm, args);
            Node* cp = nodeOf(vm, nv);
            if (cp) EN.attachNode(cp->id, dst->id);
        }
    }
    return nodeVal(dst);
}

static Value n_setGlobalPos(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    double gx = argN(a, 1), gy = argN(a, 2);
    Node* p = EN.getNode(n->parent);
    double px = 0, py = 0, pa = 0, psx = 1, psy = 1;
    if (p) EN.nodeWorldTransform(p, px, py, pa, psx, psy);
    double rad = -pa * 3.14159265358979 / 180.0;
    double dx = gx - px, dy = gy - py;
    n->x = (dx * std::cos(rad) - dy * std::sin(rad)) / (std::fabs(psx) > 1e-6 ? psx : 1);
    n->y = (dx * std::sin(rad) + dy * std::cos(rad)) / (std::fabs(psy) > 1e-6 ? psy : 1);
    return vNull();
}

static Value n_globalX(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNum(0);
    double gx, gy;
    EN.nodeWorldPos(n, gx, gy);
    return vNum(gx);
}
static Value n_globalY(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNum(0);
    double gx, gy;
    EN.nodeWorldPos(n, gx, gy);
    return vNum(gy);
}

static Value n_translate(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    n->x += argN(a, 1);
    n->y += argN(a, 2);
    return vNull();
}

// ---------------- 物理 ----------------
static Value n_setBody(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    n->body = argS(a, 1, "static");
    if (n->body == "dynamic" && n->mass <= 0) n->mass = 1;
    if (n->body == "area") { n->solid = false; for (size_t i = 0; i < n->shapes.size(); i++) { Shape* s = EN.getShape(n->shapes[i]); if (s) { s->solid = false; s->trigger = true; } } }
    if (n->body != "area") { n->solid = (n->body != ""); }
    EN.physDirty = true;
    return vNull();
}

static Value n_setGravity(VM& vm, std::vector<Value>& a) {
    EN.gravityX = argN(a, 0, 0);
    EN.gravityY = argN(a, 1, 0);
    (void)vm;
    return vNull();
}

static Value n_applyImpulse(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    double m = n->mass > 0 ? n->mass : 1;
    n->vx += argN(a, 1) / m;
    n->vy += argN(a, 2) / m;
    return vNull();
}

static Value n_setVelocity(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    n->vx = argN(a, 1);
    n->vy = argN(a, 2);
    return vNull();
}

static Value n_isOnFloor(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vBool(n && n->onFloor);
}
static Value n_isOnWall(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vBool(n && n->onWall);
}
static Value n_isOnCeiling(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vBool(n && n->onCeiling);
}

// 把节点沿 (dx,dy) 移动，遇到实体就推出来；返回最深的那次碰撞
static bool moveAndCollideImpl(Node* n, double dx, double dy, Contact& best, bool& found) {
    found = false;
    n->x += dx;
    n->y += dy;
    double bd = 0;
    for (size_t i = 0; i < n->shapes.size(); i++) {
        ShapeXf mine;
        if (!EG.shapeWorldOf(n->shapes[i], mine)) continue;
        for (size_t k = 1; k < EG.shapes.size(); k++) {
            Shape* o = EG.shapes[k];
            if (!o || !o->enabled || o->node == n->id) continue;
            if (!o->solid || o->trigger) continue;
            Node* on = EG.getNode(o->node);
            if (!on || on->body == "area") continue;
            ShapeXf ox;
            if (!EG.shapeWorldOf(o->id, ox)) continue;
            Hit h;
            if (!shapeOverlap(mine, ox, h)) continue;
            if (h.depth <= bd) continue;
            bd = h.depth;
            best.a = n->id; best.b = on->id;
            best.sa = n->shapes[i]; best.sb = o->id;
            best.nx = h.nx; best.ny = h.ny;
            best.depth = h.depth;
            found = true;
        }
    }
    if (found) {
        n->x -= best.nx * (best.depth + 0.01);
        n->y -= best.ny * (best.depth + 0.01);
    }
    return found;
}

static Value contactObj(const Contact& c, int selfId) {
    Value o = newObj();
    bool selfIsA = (c.a == selfId);
    objSet(o, "other", vHandle(selfIsA ? c.b : c.a, H_ACTOR));
    objSet(o, "myShape", vHandle(selfIsA ? c.sa : c.sb, H_SHAPE));
    objSet(o, "otherShape", vHandle(selfIsA ? c.sb : c.sa, H_SHAPE));
    objSet(o, "nx", vNum(selfIsA ? c.nx : -c.nx));
    objSet(o, "ny", vNum(selfIsA ? c.ny : -c.ny));
    objSet(o, "depth", vNum(c.depth));
    return o;
}

static Value n_moveAndCollide(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    Contact c;
    bool found = false;
    moveAndCollideImpl(n, argN(a, 1), argN(a, 2), c, found);
    if (!found) return vNull();
    return contactObj(c, n->id);
}

static Value n_moveAndSlide(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    double dx = n->vx * EN.dt, dy = n->vy * EN.dt;
    if (a.size() > 1) dx = argN(a, 1);
    if (a.size() > 2) dy = argN(a, 2);
    Contact c;
    bool found = false;
    if (moveAndCollideImpl(n, dx, dy, c, found)) {
        double vn = n->vx * c.nx + n->vy * c.ny;
        if (vn < 0) { n->vx -= vn * c.nx; n->vy -= vn * c.ny; }
        if (c.ny < -0.7) n->onFloor = true;
        if (std::fabs(c.nx) > 0.7) n->onWall = true;
    }
    return vNull();
}

// ---------------- 碰撞箱 ----------------
static Shape* makeShape(VM& vm, std::vector<Value>& a, ShapeKind kind) {
    Node* n = argNode(vm, a, 0);
    if (!n) return 0;
    Shape* s = EN.addShape(n->id, kind);
    if (!s) return 0;
    if (kind == SHAPE_RECT) {
        s->name = argS(a, 1, "body");
        s->w = argN(a, 2, n->w > 0 ? n->w : 32);
        s->h = argN(a, 3, n->h > 0 ? n->h : 32);
        s->ox = argN(a, 4, 0);
        s->oy = argN(a, 5, 0);
    } else {
        s->name = argS(a, 1, "body");
        double def = (n->w > 0 && n->w < n->h ? n->w : n->h) / 2;
        if (def <= 0) def = 16;
        s->r = argN(a, 2, def);
        s->ox = argN(a, 3, 0);
        s->oy = argN(a, 4, 0);
    }
    return s;
}

static Value n_addBox(VM& vm, std::vector<Value>& a) {
    return shapeVal(makeShape(vm, a, SHAPE_RECT));
}
static Value n_addCircle(VM& vm, std::vector<Value>& a) {
    return shapeVal(makeShape(vm, a, SHAPE_CIRCLE));
}

static Value n_removeShape(VM& vm, std::vector<Value>& a) {
    Shape* s = argShape(vm, a, 0);
    if (s) EN.removeShape(s->id);
    return vNull();
}
static Value n_removeShapeAt(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    int i = argI(a, 1, 0);
    if (i < 0 || i >= (int)n->shapes.size()) return vNull();
    EN.removeShape(n->shapes[i]);
    return vNull();
}
static Value n_clearShapes(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (n) EN.clearShapes(n->id);
    return vNull();
}
static Value n_shapeCount(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    return vInt(n ? (i64)n->shapes.size() : 0);
}
static Value n_shapeAt(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    int i = argI(a, 1, 0);
    if (i < 0 || i >= (int)n->shapes.size()) return vNull();
    return shapeVal(EN.getShape(n->shapes[i]));
}
static Value n_shapesOf(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    Value r = vArr();
    if (!n) return r;
    GArr* g = asArr(r);
    for (size_t i = 0; i < n->shapes.size(); i++)
        g->v.push_back(vHandle(n->shapes[i], H_SHAPE));
    return r;
}
static Value n_shapeNode(VM& vm, std::vector<Value>& a) {
    Shape* s = argShape(vm, a, 0);
    return nodeVal(s ? EN.getNode(s->node) : 0);
}
// 用「shape 节点」建的箱子：返回那个节点，方便查它的名字/父节点/子节点
static Value n_shapeTreeNode(VM& vm, std::vector<Value>& a) {
    Shape* s = argShape(vm, a, 0);
    if (!s || !s->shapeNode) return vNull();
    return nodeVal(EN.getNode(s->shapeNode));
}
static Value n_shapePart(VM& vm, std::vector<Value>& a) {
    Shape* s = argShape(vm, a, 0);
    return s ? vStr(s->name) : vStr("");
}
static Value n_findShape(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) return vNull();
    std::string want = argS(a, 1);
    for (size_t i = 0; i < n->shapes.size(); i++) {
        Shape* s = EN.getShape(n->shapes[i]);
        if (s && s->name == want) return shapeVal(s);
    }
    return vNull();
}

static Value n_overlaps(VM& vm, std::vector<Value>& a) {
    Node* x = argNode(vm, a, 0);
    Node* y = argNode(vm, a, 1);
    if (!x || !y) return vBool(false);
    return vBool(EN.nodesOverlap(x->id, y->id, 0));
}

static Value n_overlapInfo(VM& vm, std::vector<Value>& a) {
    Node* x = argNode(vm, a, 0);
    Node* y = argNode(vm, a, 1);
    Value o = newObj();
    Contact c;
    bool hit = x && y && EN.nodesOverlap(x->id, y->id, &c);
    objSet(o, "hit", vBool(hit));
    if (hit) {
        objSet(o, "myShape", vHandle(c.a == x->id ? c.sa : c.sb, H_SHAPE));
        objSet(o, "otherShape", vHandle(c.a == x->id ? c.sb : c.sa, H_SHAPE));
        objSet(o, "nx", vNum(c.a == x->id ? c.nx : -c.nx));
        objSet(o, "ny", vNum(c.a == x->id ? c.ny : -c.ny));
        objSet(o, "depth", vNum(c.depth));
    }
    return o;
}

static Value n_shapesOverlap(VM& vm, std::vector<Value>& a) {
    Shape* x = argShape(vm, a, 0);
    Shape* y = argShape(vm, a, 1);
    if (!x || !y) return vBool(false);
    ShapeXf ax, ay;
    if (!EN.shapeWorldOf(x->id, ax) || !EN.shapeWorldOf(y->id, ay)) return vBool(false);
    Hit h;
    return vBool(shapeOverlap(ax, ay, h));
}

static Value n_collisions(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    Value r = vArr();
    if (!n) return r;
    GArr* g = asArr(r);
    for (size_t i = 0; i < EN.contacts.size(); i++) {
        const Contact& c = EN.contacts[i];
        if (c.a != n->id && c.b != n->id) continue;
        g->v.push_back(contactObj(c, n->id));
    }
    return r;
}

static Value n_shapesAt(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1);
    Value r = vArr();
    GArr* g = asArr(r);
    for (size_t i = 1; i < EN.shapes.size(); i++) {
        Shape* s = EN.shapes[i];
        if (!s || !s->enabled) continue;
        ShapeXf xf;
        if (!EN.shapeWorldOf(s->id, xf)) continue;
        if (shapeContains(xf, x, y)) g->v.push_back(vHandle(s->id, H_SHAPE));
    }
    return r;
}

static Value n_nodesAt(VM& vm, std::vector<Value>& a) {
    double x = argN(a, 0), y = argN(a, 1);
    Value r = vArr();
    GArr* g = asArr(r);
    std::set<int> seen;
    for (size_t i = 1; i < EN.shapes.size(); i++) {
        Shape* s = EN.shapes[i];
        if (!s || !s->enabled) continue;
        ShapeXf xf;
        if (!EN.shapeWorldOf(s->id, xf)) continue;
        if (!shapeContains(xf, x, y)) continue;
        if (seen.count(s->node)) continue;
        seen.insert(s->node);
        g->v.push_back(vHandle(s->node, H_ACTOR));
    }
    return r;
}

static Value rayResult(double hx, double hy, double nx, double ny,
                       int nodeId, int shapeId, double dist) {
    Value o = newObj();
    objSet(o, "node", vHandle(nodeId, H_ACTOR));
    objSet(o, "shape", vHandle(shapeId, H_SHAPE));
    objSet(o, "x", vNum(hx));
    objSet(o, "y", vNum(hy));
    objSet(o, "nx", vNum(nx));
    objSet(o, "ny", vNum(ny));
    objSet(o, "dist", vNum(dist));
    return o;
}

static Value n_raycast(VM& vm, std::vector<Value>& a) {
    int layer = argI(a, 4, 0x7FFFFFFF);
    Node* skip = argNode(vm, a, 5);
    double hx = 0, hy = 0, nx = 0, ny = 0, dist = 0;
    int nodeId = 0, shapeId = 0;
    if (!EN.raycast(argN(a, 0), argN(a, 1), argN(a, 2), argN(a, 3), layer,
                    hx, hy, nx, ny, nodeId, shapeId, dist, skip ? skip->id : 0))
        return vNull();
    (void)vm;
    return rayResult(hx, hy, nx, ny, nodeId, shapeId, dist);
}

static Value n_raycastAll(VM& vm, std::vector<Value>& a) {
    double x0 = argN(a, 0), y0 = argN(a, 1), x1 = argN(a, 2), y1 = argN(a, 3);
    int layer = argI(a, 4, 0x7FFFFFFF);
    Node* skip = argNode(vm, a, 5);
    Value r = vArr();
    GArr* g = asArr(r);
    double dx = x1 - x0, dy = y1 - y0;
    double len = std::sqrt(dx * dx + dy * dy);
    struct R { double d; double hx, hy, nx, ny; int node, shape; };
    std::vector<R> hits;
    for (size_t i = 1; i < EN.shapes.size(); i++) {
        Shape* s = EN.shapes[i];
        if (!s || !s->enabled) continue;
        if ((s->layer & layer) == 0) continue;
        if (skip && s->node == skip->id) continue;
        ShapeXf xf;
        if (!EN.shapeWorldOf(s->id, xf)) continue;
        double t, tnx, tny;
        if (!rayShape(xf, x0, y0, x1, y1, t, tnx, tny)) continue;
        R h;
        h.d = t * len; h.hx = x0 + dx * t; h.hy = y0 + dy * t;
        h.nx = tnx; h.ny = tny; h.node = s->node; h.shape = s->id;
        hits.push_back(h);
    }
    for (size_t i = 1; i < hits.size(); i++) {
        R k = hits[i];
        size_t j = i;
        while (j > 0 && hits[j - 1].d > k.d) { hits[j] = hits[j - 1]; j--; }
        hits[j] = k;
    }
    for (size_t i = 0; i < hits.size(); i++)
        g->v.push_back(rayResult(hits[i].hx, hits[i].hy, hits[i].nx, hits[i].ny,
                                 hits[i].node, hits[i].shape, hits[i].d));
    (void)vm;
    return r;
}

static Value addBodyEv(VM& vm, std::vector<Value>& a, bool enter, bool areaOnly) {
    Node* n = argNode(vm, a, 0);
    if (!n) { EN.setError("第一个参数要是节点"); return vNull(); }
    if (a.size() < 2 || a[1].t != V_FUNC) { EN.setError("第二个参数要是函数名"); return vNull(); }
    BodyEv ev;
    ev.node = n->id;
    // 允许 onBodyEnter(节点, 另一个节点, 函数)
    if (a.size() >= 3 && a[1].t == V_HANDLE && a[2].t == V_FUNC) {
        Node* o = nodeOf(vm, a[1]);
        ev.other = o ? o->id : 0;
        ev.fn = a[2];
    } else {
        ev.fn = a[1];
    }
    ev.enter = enter;
    ev.areaOnly = areaOnly;
    ev.unit = EN.activeUnit;
    EN.bodyEvents.push_back(ev);
    return vNull();
}

static Value n_onBodyEnter(VM& vm, std::vector<Value>& a) { return addBodyEv(vm, a, true, false); }
static Value n_onBodyExit(VM& vm, std::vector<Value>& a) { return addBodyEv(vm, a, false, false); }
static Value n_onAreaEnter(VM& vm, std::vector<Value>& a) { return addBodyEv(vm, a, true, true); }
static Value n_onAreaExit(VM& vm, std::vector<Value>& a) { return addBodyEv(vm, a, false, true); }

// ---------------- 摄像机 / 场景 ----------------
static Value n_cameraFollow(VM& vm, std::vector<Value>& a) {
    Node* n = argNode(vm, a, 0);
    if (!n) { EN.camActive = false; EN.camNode = 0; return vNull(); }
    EN.camActive = true;
    EN.camNode = n->id;
    EN.heroId = 0;
    double gx, gy;
    EN.nodeWorldPos(n, gx, gy);
    EN.camX = gx - EN.winW / 2.0;
    EN.camY = gy - EN.winH / 2.0;
    if (a.size() > 1) {
        EN.camSmooth = argB(a, 1, true);
        if (a.size() > 2) EN.camLerpSpeed = argN(a, 2, 8);
    }
    return vNull();
}

static Value n_changeScene(VM& vm, std::vector<Value>& a) {
    std::string nm = argS(a, 0);
    if (nm.empty()) return vBool(false);
    EN.unit().pendingScene = nm;
    (void)vm;
    return vBool(true);
}

static Value n_currentScene(VM& vm, std::vector<Value>& a) {
    (void)vm; (void)a;
    return vStr(EN.sceneName);
}

static Value n_reloadScene(VM& vm, std::vector<Value>& a) {
    (void)a;
    // 走 pendingScene，下一帧开头统一处理：先清任务再重建节点，避免任务里还拿着旧句柄
    EN.unit().pendingScene = EN.sceneName.empty() ? std::string() : EN.sceneName;
    (void)vm;
    return vBool(!EN.sceneName.empty());
}

static Value n_addScene(VM& vm, std::vector<Value>& a) {
    std::string nm = argS(a, 0);
    if (nm.empty()) return vNull();
    std::string text;
    std::string p1 = "scenes/" + nm + ".scene";
    std::string p2 = nm + ".scene";
    if (!EN.readFile(p1, text) && !EN.readFile(p2, text)) {
        EN.setError("找不到场景文件：" + p1);
        return vNull();
    }
    Node* holder = EN.addNode("node", nm, 0);
    if (!holder) return vNull();
    holder->fromScene = true;
    std::string err;
    if (!EN.instantiateSceneJson(text, holder->id, err, 0)) {
        EN.setError("场景 " + nm + " 解析失败：" + err);
        EN.removeNode(holder->id);
        return vNull();
    }
    (void)vm;
    return nodeVal(holder);
}

static Value n_debugShapes(VM& vm, std::vector<Value>& a) {
    EN.debugShapes = argB(a, 0, true);
    (void)vm;
    return vNull();
}

static Value n_physicsInfo(VM& vm, std::vector<Value>& a) {
    (void)a;
    Value o = newObj();
    objSet(o, "gravityY", vNum(EN.gravityY));
    objSet(o, "iterations", vInt(EN.physicsIterations));
    objSet(o, "subSteps", vInt(EN.physicsSubSteps));
    objSet(o, "shapeCount", vInt((i64)(EN.shapes.size() > 0 ? EN.shapes.size() - 1 : 0)));
    objSet(o, "contacts", vInt((i64)EN.contacts.size()));
    (void)vm;
    return o;
}

static const NativeDef TABLE[] = {
    {"print", 0, 8, "print(a, ...)", "在控制台输出内容", n_print},
    {"log", 0, 8, "log(a, ...)", "同 print", n_print},
    {"createWindow", 2, 3, "createWindow(宽, 高, 标题)", "创建游戏窗口（写在 setup 里）", n_createWindow},
    {"setTitle", 1, 1, "setTitle(标题)", "修改窗口标题", n_setTitle},
    {"setFPS", 1, 1, "setFPS(帧率)", "设置目标帧率，默认 60", n_setFPS},
    {"fullscreen", 0, 1, "fullscreen(开)", "切换全屏", n_fullscreen},
    {"quit", 0, 0, "quit()", "退出游戏", n_quit},
    {"restart", 0, 0, "restart()", "重新开始游戏", n_restart},
    {"time", 0, 0, "time()", "游戏运行了多少秒", n_time},
    {"dt", 0, 0, "dt()", "上一帧耗时（秒）", n_dt},
    {"fps", 0, 0, "fps()", "当前帧率", n_fps},
    {"frame", 0, 0, "frame()", "当前帧编号", n_frame},
    {"width", 0, 0, "width()", "画面宽度", n_width},
    {"height", 0, 0, "height()", "画面高度", n_height},
    {"version", 0, 0, "version()", "引擎版本", n_version},

    {"random", 0, 2, "random(最小, 最大)", "随机小数", n_random},
    {"randomInt", 0, 2, "randomInt(最小, 最大)", "随机整数（含两端）", n_randomInt},
    {"sin", 1, 1, "sin(角度)", "正弦（弧度）", n_sin},
    {"cos", 1, 1, "cos(角度)", "余弦（弧度）", n_cos},
    {"tan", 1, 1, "tan(角度)", "正切（弧度）", n_tan},
    {"asin", 1, 1, "asin(x)", "反正弦", n_asin},
    {"acos", 1, 1, "acos(x)", "反余弦", n_acos},
    {"atan", 1, 1, "atan(x)", "反正切", n_atan},
    {"atan2", 2, 2, "atan2(y, x)", "两参数反正切（求方向）", n_atan2},
    {"sqrt", 1, 1, "sqrt(x)", "开平方", n_sqrt},
    {"abs", 1, 1, "abs(x)", "绝对值", n_abs},
    {"floor", 1, 1, "floor(x)", "向下取整", n_floor},
    {"ceil", 1, 1, "ceil(x)", "向上取整", n_ceil},
    {"round", 1, 1, "round(x)", "四舍五入", n_round},
    {"deg", 1, 1, "deg(弧度)", "弧度转角度", n_deg},
    {"rad", 1, 1, "rad(角度)", "角度转弧度", n_rad},
    {"sign", 1, 1, "sign(x)", "符号 -1/0/1", n_sign},
    {"pow", 2, 2, "pow(底数, 指数)", "幂运算", n_pow},
    {"min", 1, 4, "min(a, b)", "较小值", n_min},
    {"max", 1, 4, "max(a, b)", "较大值", n_max},
    {"lerp", 2, 3, "lerp(起点, 终点, 比例)", "线性插值", n_lerp},
    {"clamp", 3, 3, "clamp(值, 最小, 最大)", "把值限制在范围内", n_clamp},
    {"dist", 2, 4, "dist(x1, y1, x2, y2)", "两点距离", n_dist},
    {"rgb", 3, 4, "rgb(r, g, b, 透明度)", "合成颜色值", n_rgb},
    {"len", 1, 1, "len(数组或字符串)", "长度", n_len},
    {"str", 1, 1, "str(值)", "转成字符串", n_str},
    {"num", 1, 1, "num(值)", "转成数字", n_num},
    {"int", 1, 1, "int(值)", "转成整数", n_int},
    {"bool", 1, 1, "bool(值)", "转成真假", n_bool},
    {"type", 1, 1, "type(值)", "值的类型名", n_type},

    {"clear", 1, 4, "clear(r, g, b)", "清屏并设置背景色", n_clear},
    {"fillRect", 5, 8, "fillRect(x, y, 宽, 高, r, g, b)", "画实心矩形", n_fillRect},
    {"rect", 5, 8, "rect(x, y, 宽, 高, r, g, b)", "画矩形边框", n_rect},
    {"fillCircle", 4, 7, "fillCircle(x, y, 半径, r, g, b)", "画实心圆", n_fillCircle},
    {"circle", 4, 7, "circle(x, y, 半径, r, g, b)", "画圆环", n_circle},
    {"line", 5, 9, "line(x1, y1, x2, y2, r, g, b)", "画直线", n_line},
    {"triangle", 7, 10, "triangle(x1,y1,x2,y2,x3,y3,r,g,b)", "画实心三角形", n_triangle},
    {"text", 3, 8, "text(内容, x, y, 字号, r, g, b)", "在世界上写文字", n_text},
    {"uiText", 2, 8, "uiText(内容, x, y, 字号, r, g, b)", "屏幕坐标文字，画在所有节点之上", n_uiText},
    {"uiRect", 2, 9, "uiRect(x, y, 宽, 高, r, g, b, 填充, 线宽)", "屏幕坐标矩形（UI 层）", n_uiRect},
    {"textWidth", 1, 2, "textWidth(内容, 字号)", "文字宽度", n_textWidth},

    {"loadImage", 1, 1, "loadImage(路径)", "加载图片", n_loadImage},
    {"drawImage", 2, 5, "drawImage(图片, x, y, 缩放, 透明度)", "绘制图片", n_drawImage},
    {"image", 2, 5, "image(路径, x, y, 缩放, 透明度)", "直接绘制一张图片", n_image},
    {"drawRotated", 3, 6, "drawRotated(图片, x, y, 角度, 缩放, 透明度)", "旋转绘制图片", n_drawRotated},
    {"imageWidth", 1, 1, "imageWidth(图片)", "图片宽度", n_imageWidth},
    {"imageHeight", 1, 1, "imageHeight(图片)", "图片高度", n_imageHeight},

    {"actor", 0, 6, "actor(图片或x, y, 宽, 高)", "新建一个角色", n_actor},
    {"removeActor", 1, 1, "removeActor(角色)", "删除角色", n_removeActor},
    {"actorCount", 0, 0, "actorCount()", "角色数量", n_actorCount},
    {"findActor", 1, 1, "findActor(名字)", "按名字找角色", n_findActor},
    {"actors", 0, 0, "actors()", "所有角色组成的数组", n_actors},
    {"automove", 1, 2, "automove(角色, 速度)", "让角色用方向键/WASD 移动", n_automove},
    {"autobackgroundmove", 1, 4, "autobackgroundmove(角色, 背景, \"repeat\", 视差)", "角色不动、背景移动（摄像机跟随）", n_autobackgroundmove},
    {"autoCamera", 0, 1, "autoCamera(开)", "打开/关闭摄像机跟随", n_autoCamera},
    {"setCamera", 2, 2, "setCamera(中心x, 中心y)", "手动设置摄像机中心", n_setCamera},
    {"cameraX", 0, 0, "cameraX()", "摄像机中心 x", n_cameraX},
    {"cameraY", 0, 0, "cameraY()", "摄像机中心 y", n_cameraY},
    {"bgMode", 0, 2, "bgMode(拼接方式, 视差)", "背景拼接方式 repeat/repeat-x/repeat-y/stretch/clamp", n_bgMode},
    {"setBackground", 0, 2, "setBackground(图片)", "设置自动绘制的背景", n_setBackground},
    {"setBackgroundSize", 0, 2, "setBackgroundSize(宽, 高)", "背景绘制尺寸（0 = 用图片原始尺寸）", n_setBackgroundSize},
    {"backgroundSize", 0, 0, "backgroundSize()", "背景当前的绘制尺寸 [宽, 高]", n_backgroundSize},
    {"collide", 2, 2, "collide(角色A, 角色B)", "两个角色是否相碰", n_collide},
    {"distance", 2, 2, "distance(角色A, 角色B)", "两个角色的距离", n_distance},
    {"onCollision", 3, 3, "onCollision(角色A, 角色B, 函数)", "相碰时调用函数", n_onCollision},
    {"anim", 3, 4, "anim(角色, 列数, 行数, 帧率)", "设置角色帧动画", n_anim},
    {"playAnim", 2, 3, "playAnim(节点, 动画名, 重播)", "切换到某一组动画（run_up / run_left …）", n_playAnim},
    {"animName", 1, 1, "animName(节点)", "当前在播的动画组名字", n_animName},
    {"animPlaying", 1, 1, "animPlaying(节点)", "动画还在播吗（非循环播完变 false）", n_animPlaying},
    {"stopAnim", 1, 1, "stopAnim(节点)", "停在当前帧", n_stopAnim},
    {"animNames", 1, 1, "animNames(节点)", "这个节点有哪些动画组（数组）", n_animNames},
    {"addAnim", 2, 6, "addAnim(节点, 名字, 起始帧, 结束帧, 帧率, 循环)", "运行时加一组动画", n_addAnim},
    {"autoAnim", 2, 2, "autoAnim(节点, 前缀)", "按移动方向自动切 前缀_right/_left/_up/_down/_idle", n_autoAnim},
    {"setSheet", 1, 6, "setSheet(节点, 图片, 列, 行, 帧数, 帧率)", "精灵图一键切帧", n_setSheet},
    {"tileAt", 2, 3, "tileAt(地图, 列, 行)", "某一格的图块序号（0 = 空）", n_tileAt},
    {"setTile", 3, 4, "setTile(地图, 列, 行, 序号)", "改一格（会重建碰撞箱）", n_setTile},
    {"fillTiles", 1, 2, "fillTiles(地图, 序号)", "整张地图填满某个图块", n_fillTiles},
    {"tileWidth", 1, 1, "tileWidth(地图)", "单块宽", n_tileWidth},
    {"tileHeight", 1, 1, "tileHeight(地图)", "单块高", n_tileHeight},
    {"worldToTile", 1, 3, "worldToTile(地图, x, y)", "世界坐标转格子 [列, 行]", n_worldToTile},
    {"solidTiles", 1, 1, "solidTiles(地图)", "哪些图块算实体", n_solidTiles},
    {"setSolidTiles", 1, 9, "setSolidTiles(地图, 序号...)", "设置实体图块（会重建碰撞箱）", n_setSolidTiles},
    {"tween", 4, 6, "tween(角色, 属性, 目标值, 秒数, 缓动)", "补间动画", n_tween},
    {"shake", 0, 2, "shake(强度, 秒数)", "屏幕震动", n_shake},
    {"particles", 3, 8, "particles(x, y, 数量, r, g, b)", "粒子爆发", n_particles},

    {"key", 1, 1, "key(按键名或动作名)", "按键是否按住", n_key},
    {"keyPressed", 1, 1, "keyPressed(按键名或动作名)", "按键是否刚按下", n_keyPressed},
    {"bindKey", 2, 9, "bindKey(动作名, 键1, 键2...)", "把多个键绑成同一个动作", n_bindKey},
    {"unbindKey", 1, 1, "unbindKey(动作名)", "删除一个动作绑定", n_unbindKey},
    {"keysOf", 1, 1, "keysOf(动作名)", "这个动作绑了哪些键（数组）", n_keysOf},
    {"setMoveKeys", 4, 4, "setMoveKeys(左, 右, 上, 下)", "自定义自动移动用的按键", n_setMoveKeys},
    {"moveKeysOf", 1, 1, "moveKeysOf(方向)", "某个方向绑定的键（数组）", n_moveKeysOf},
    {"saveKeys", 0, 1, "saveKeys(路径)", "把当前键位存到文件", n_saveKeys},
    {"loadKeys", 0, 1, "loadKeys(路径)", "从文件读回键位", n_loadKeys},
    {"pressedKeys", 0, 0, "pressedKeys()", "当前按住的所有键名（调试用）", n_pressedKeys},
    {"keyName", 1, 1, "keyName(键码)", "键码转键名", n_keyName},
    {"keyCode", 1, 1, "keyCode(键名)", "键名转键码", n_keyCode},
    {"mouseX", 0, 0, "mouseX()", "鼠标 x", n_mouseX},
    {"mouseY", 0, 0, "mouseY()", "鼠标 y", n_mouseY},
    {"mouseDown", 0, 1, "mouseDown(键)", "鼠标是否按住", n_mouseDown},
    {"mouseClicked", 0, 1, "mouseClicked(键)", "鼠标是否刚按下", n_mouseClicked},
    {"onKey", 2, 2, "onKey(按键名, 函数)", "按键时调用函数", n_onKey},
    {"onClick", 1, 2, "onClick(函数)", "鼠标点击时调用函数", n_onClick},

    {"music", 1, 2, "music(路径, 音量)", "循环播放背景音乐", n_music},
    {"musicVolume", 1, 1, "musicVolume(音量)", "设置背景音乐音量", n_musicVolume},
    {"stopMusic", 0, 0, "stopMusic()", "停止背景音乐", n_stopMusic},
    {"sound", 1, 2, "sound(路径, 音量)", "播放一次音效", n_sound},

    {"every", 2, 2, "every(秒数, 函数)", "每隔一段时间调用函数", n_every},
    {"after", 2, 2, "after(秒数, 函数)", "过一段时间调用一次函数", n_after},
    {"taskDone", 1, 1, "taskDone(任务)", "任务是否结束", n_taskDone},

    {"button", 5, 7, "button(文字, x, y, 宽, 高, 函数)", "画一个按钮", n_button},
    {"bar", 5, 9, "bar(x, y, 宽, 高, 值, 最大值, r, g, b)", "进度条", n_bar},
    {"label", 2, 8, "label(文字, x, y, 字号)", "界面上写文字", n_label},

    {"goScene", 1, 1, "goScene(场景名)", "切换场景", n_goScene},
    {"sceneName", 0, 0, "sceneName()", "当前场景名", n_sceneName},
    {"save", 2, 2, "save(键, 值)", "保存数据", n_save},
    {"load", 1, 2, "load(键, 默认值)", "读取数据", n_load},

    {"setShared", 2, 2, "setShared(键, 值)", "写入跨脚本共享数据", n_setShared},
    {"getShared", 1, 2, "getShared(键, 默认值)", "读取跨脚本共享数据", n_getShared},
    {"me", 0, 0, "me()", "当前脚本绑定的角色（多文件项目）", n_me},
    {"scriptName", 0, 0, "scriptName()", "当前脚本文件名", n_scriptName},

    // ---------------- 节点树 ----------------
    {"root", 0, 0, "root()", "根节点（世界）", n_root},
    {"node", 0, 2, "node(类型, 名字)", "新建一个节点并挂到根上", n_node},
    {"addNode", 1, 3, "addNode(父节点, 类型, 名字)", "在指定节点下新建子节点", n_addNode},
    {"addChild", 2, 2, "addChild(父节点, 子节点)", "把一个节点挂到另一个节点下", n_addChild},
    {"removeChild", 2, 2, "removeChild(父节点, 子节点)", "从父节点上摘下来（不删除）", n_removeChild},
    {"removeNode", 1, 1, "removeNode(节点)", "删除节点（连同所有子节点）", n_removeNode},
    {"getParent", 1, 1, "getParent(节点)", "父节点", n_getParent},
    {"getChildren", 1, 1, "getChildren(节点)", "所有子节点（数组）", n_getChildren},
    {"getChild", 2, 2, "getChild(节点, 名字)", "按名字取直接子节点", n_getChild},
    {"childCount", 1, 1, "childCount(节点)", "子节点个数", n_childCount},
    {"findNode", 1, 2, "findNode(路径, 起点)", "按路径找节点，比如 \"player/hitbox\"", n_findNode},
    {"getNode", 1, 2, "getNode(路径, 起点)", "同 findNode", n_findNode},
    {"nodeName", 1, 1, "nodeName(节点)", "节点名字", n_nodeName},
    {"setNodeName", 2, 2, "setNodeName(节点, 名字)", "改名", n_setNodeName},
    {"nodeType", 1, 1, "nodeType(节点)", "节点类型：node/actor/area/label/camera", n_nodeType},
    {"nodePath", 1, 1, "nodePath(节点)", "节点在树里的完整路径", n_nodePath},
    {"isInTree", 1, 1, "isInTree(节点)", "节点是否还挂在树上", n_isInTree},
    {"scriptOf", 1, 1, "scriptOf(节点)", "这个节点绑定的脚本文件（没绑返回空串）", n_scriptOf},
    {"hasFunc", 2, 2, "hasFunc(节点, 函数名)", "这个节点的脚本里有没有这个函数", n_hasFunc},
    {"funcsOf", 1, 1, "funcsOf(节点)", "这个节点的脚本里所有函数名（数组）", n_funcsOf},
    {"callOn", 2, 9, "callOn(节点, 函数名, 参数...)", "在别的节点的脚本里调用函数并取回返回值", n_callOn},
    {"nodesWithScript", 1, 1, "nodesWithScript(脚本文件)", "所有绑了这个脚本的节点（数组）", n_nodesWithScript},
    {"reparent", 2, 3, "reparent(节点, 新父, 保持位置)", "换父节点", n_reparent},
    {"cloneNode", 1, 2, "cloneNode(节点, 深度)", "复制一个节点（含碰撞箱和子节点）", n_cloneNode},
    {"setGlobalPos", 3, 3, "setGlobalPos(节点, x, y)", "按世界坐标定位（会换算成父空间）", n_setGlobalPos},
    {"globalX", 1, 1, "globalX(节点)", "世界坐标 x", n_globalX},
    {"globalY", 1, 1, "globalY(节点)", "世界坐标 y", n_globalY},
    {"translate", 3, 3, "translate(节点, dx, dy)", "相对移动", n_translate},

    // ---------------- 物理 ----------------
    {"setBody", 2, 2, "setBody(节点, 类型)", "设置物理体：static/kinematic/dynamic/area", n_setBody},
    {"setGravity", 2, 2, "setGravity(x, y)", "设置全局重力（默认 0,0）", n_setGravity},
    {"applyImpulse", 3, 3, "applyImpulse(节点, x, y)", "施加冲量（按质量换算成速度）", n_applyImpulse},
    {"setVelocity", 3, 3, "setVelocity(节点, vx, vy)", "直接设置速度", n_setVelocity},
    {"moveAndCollide", 3, 3, "moveAndCollide(节点, dx, dy)", "移动并返回碰撞信息", n_moveAndCollide},
    {"moveAndSlide", 1, 3, "moveAndSlide(节点)", "按当前速度移动并贴着墙滑", n_moveAndSlide},
    {"isOnFloor", 1, 1, "isOnFloor(节点)", "是否站在地面上", n_isOnFloor},
    {"isOnWall", 1, 1, "isOnWall(节点)", "是否贴着墙", n_isOnWall},
    {"isOnCeiling", 1, 1, "isOnCeiling(节点)", "是否顶着天花板", n_isOnCeiling},

    // ---------------- 碰撞箱 ----------------
    {"addBox", 2, 6, "addBox(节点, 名字, 宽, 高, 偏移x, 偏移y)", "加一个矩形碰撞箱", n_addBox},
    {"addCircle", 2, 5, "addCircle(节点, 名字, 半径, 偏移x, 偏移y)", "加一个圆形碰撞箱", n_addCircle},
    {"removeShape", 1, 1, "removeShape(碰撞箱)", "删除一个碰撞箱", n_removeShape},
    {"removeShapeAt", 2, 2, "removeShapeAt(节点, 序号)", "按序号删除碰撞箱", n_removeShapeAt},
    {"clearShapes", 1, 1, "clearShapes(节点)", "删掉节点上所有碰撞箱", n_clearShapes},
    {"shapeCount", 1, 1, "shapeCount(节点)", "碰撞箱个数", n_shapeCount},
    {"shapeAt", 2, 2, "shapeAt(节点, 序号)", "取第 i 个碰撞箱", n_shapeAt},
    {"shapes", 1, 1, "shapes(节点)", "所有碰撞箱（数组）", n_shapesOf},
    {"shapeNode", 1, 1, "shapeNode(碰撞箱)", "这个箱子属于哪个节点（真正走物理的那个）", n_shapeNode},
    {"shapeTreeNode", 1, 1, "shapeTreeNode(碰撞箱)", "用碰撞箱节点建的箱子：返回那个节点，否则 null", n_shapeTreeNode},
    {"shapePart", 1, 1, "shapePart(碰撞箱)", "这个箱子的部位名（节点名 / shapes[].name）", n_shapePart},
    {"findShape", 2, 2, "findShape(节点, 名字)", "按名字找碰撞箱", n_findShape},
    {"overlaps", 2, 2, "overlaps(节点A, 节点B)", "两个节点有没有碰撞箱重叠", n_overlaps},
    {"overlapInfo", 2, 2, "overlapInfo(节点A, 节点B)", "重叠详情：哪个箱撞了哪个箱", n_overlapInfo},
    {"shapeOverlaps", 2, 2, "shapeOverlaps(箱A, 箱B)", "两个碰撞箱是否重叠", n_shapesOverlap},
    {"collisions", 1, 1, "collisions(节点)", "这一帧所有接触（含箱信息）", n_collisions},
    {"shapesAt", 2, 2, "shapesAt(x, y)", "这个点上有哪些碰撞箱", n_shapesAt},
    {"nodesAt", 2, 2, "nodesAt(x, y)", "这个点上有哪些节点", n_nodesAt},
    {"raycast", 4, 6, "raycast(x1, y1, x2, y2, 层掩码, 跳过节点)", "射线检测，返回最近的命中", n_raycast},
    {"raycastAll", 4, 6, "raycastAll(x1, y1, x2, y2, 层掩码, 跳过节点)", "射线穿过去，返回所有命中", n_raycastAll},
    {"onBodyEnter", 2, 3, "onBodyEnter(节点, 函数)", "有实体进入时调用 fn(self, other, 自己的箱, 对方的箱)", n_onBodyEnter},
    {"onBodyExit", 2, 3, "onBodyExit(节点, 函数)", "有实体离开时调用", n_onBodyExit},
    {"onAreaEnter", 2, 3, "onAreaEnter(节点, 函数)", "有触发区进入时调用", n_onAreaEnter},
    {"onAreaExit", 2, 3, "onAreaExit(节点, 函数)", "有触发区离开时调用", n_onAreaExit},

    // ---------------- 摄像机 / 场景 ----------------
    {"cameraFollow", 1, 3, "cameraFollow(节点, 平滑, 速度)", "摄像机跟随节点", n_cameraFollow},
    {"changeScene", 1, 1, "changeScene(场景名)", "切换到场景文件（下一帧生效）", n_changeScene},
    {"currentScene", 0, 0, "currentScene()", "当前场景名", n_currentScene},
    {"reloadScene", 0, 0, "reloadScene()", "重新加载当前场景", n_reloadScene},
    {"addScene", 1, 1, "addScene(场景名)", "把场景文件当作子树加进来", n_addScene},
    {"debugShapes", 0, 1, "debugShapes(开)", "画出所有碰撞箱（调试）", n_debugShapes},
    {"physicsInfo", 0, 0, "physicsInfo()", "物理统计：重力/接触数/箱数", n_physicsInfo},
};

// ---------------- 用户注册的原生函数（见 ggs_bind.h） ----------------
// 用指针数组保存，元素地址稳定：NativeDef 里存的是 name/sig/doc 的 c_str()，
// 如果直接用 vector<UserNative> 扩容搬移对象，指针就会悬空。
namespace {
struct UserNative {
    std::string name;
    std::string sig;
    std::string doc;
    GgsNativeFn fn;
    NativeDef def;
};
std::vector<UserNative*>& userNatives() {
    static std::vector<UserNative*> v;
    return v;
}
int builtinCount() { return (int)(sizeof(TABLE) / sizeof(TABLE[0])); }
}

void ggsRegisterNative(const char* name, GgsNativeFn fn,
                       const char* sig, const char* doc,
                       int minArgs, int maxArgs) {
    if (!name || !*name || !fn) return;
    // 内置函数优先：不允许用户函数覆盖，避免脚本行为随扩展而变
    for (int i = 0; i < builtinCount(); i++)
        if (strcmp(TABLE[i].name, name) == 0) return;
    for (size_t i = 0; i < userNatives().size(); i++) {
        UserNative* u = userNatives()[i];
        if (u->name == name) {   // 重名则替换实现（方便热更新）
            u->fn = fn; u->def.fn = fn;
            if (sig) u->sig = sig;
            if (doc) u->doc = doc;
            return;
        }
    }
    UserNative* u = new UserNative();
    u->name = name;
    u->sig = sig ? sig : name;
    u->doc = doc ? doc : "";
    u->fn = fn;
    u->def.name = u->name.c_str();
    u->def.sig = u->sig.c_str();
    u->def.doc = u->doc.c_str();
    u->def.minA = minArgs;
    u->def.maxA = maxArgs;
    u->def.fn = fn;
    userNatives().push_back(u);
}

int ggsUserNativeCount() { return (int)userNatives().size(); }

int ggsNativeCount() { return builtinCount() + (int)userNatives().size(); }
const NativeDef* ggsNativeAt(int i) {
    if (i < 0) return 0;
    if (i < builtinCount()) return &TABLE[i];
    int k = i - builtinCount();
    if (k >= (int)userNatives().size()) return 0;
    return &userNatives()[k]->def;
}
int ggsNativeFind(const char* name) {
    for (int i = 0; i < builtinCount(); i++)
        if (strcmp(TABLE[i].name, name) == 0) return i;
    for (size_t i = 0; i < userNatives().size(); i++)
        if (userNatives()[i]->name == name) return builtinCount() + (int)i;
    return -1;
}

// 给 ggs_bind.h 用的取值工具（内置函数内部用的是一批 static 小函数）
double ggsNum(std::vector<Value>& a, size_t i, double def) { return argN(a, i, def); }
int ggsInt(std::vector<Value>& a, size_t i, int def) { return argI(a, i, def); }
bool ggsBool(std::vector<Value>& a, size_t i, bool def) { return argB(a, i, def); }
std::string ggsStr(std::vector<Value>& a, size_t i, const char* def) { return argS(a, i, def); }

static std::string jsEsc(const char* p) {
    std::string o;
    for (; p && *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') o += "\\\"";
        else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o;
}

std::string ggsNativesJson() {
    std::string s = "[";
    for (int i = 0; i < ggsNativeCount(); i++) {
        if (i) s += ",";
        const NativeDef& d = TABLE[i];
        s += "{\"name\":\"";
        s += jsEsc(d.name);
        s += "\",\"sig\":\"";
        s += jsEsc(d.sig);
        s += "\",\"doc\":\"";
        s += jsEsc(d.doc);
        s += "\",\"min\":";
        char b[32];
        snprintf(b, sizeof(b), "%d,\"max\":%d}", d.minA, d.maxA);
        s += b;
    }
    s += "]";
    return s;
}

// ---------------- 对象属性 ----------------
// 节点和碰撞箱都支持「点属性」读写：a.x / s.enabled 之类。
static bool nodeFieldGet(Engine* e, Node* a, const std::string& name, Value& out) {
    if (name == "x") { out = vNum(a->x); return true; }
    if (name == "y") { out = vNum(a->y); return true; }
    if (name == "gx" || name == "globalX") { double gx, gy; e->nodeWorldPos(a, gx, gy); out = vNum(gx); return true; }
    if (name == "gy" || name == "globalY") { double gx, gy; e->nodeWorldPos(a, gx, gy); out = vNum(gy); return true; }
    if (name == "vx") { out = vNum(a->vx); return true; }
    if (name == "vy") { out = vNum(a->vy); return true; }
    if (name == "w" || name == "width") { out = vNum(a->w); return true; }
    if (name == "h" || name == "height") { out = vNum(a->h); return true; }
    if (name == "angle") { out = vNum(a->angle); return true; }
    if (name == "alpha") { out = vNum(a->alpha); return true; }
    if (name == "scale") { out = vNum(a->sx); return true; }
    if (name == "sx") { out = vNum(a->sx); return true; }
    if (name == "sy") { out = vNum(a->sy); return true; }
    if (name == "z") { out = vInt(a->z); return true; }
    if (name == "speed") { out = vNum(a->speed); return true; }
    if (name == "gravity") { out = vNum(a->gravity); return true; }
    if (name == "gravityScale") { out = vNum(a->gravityScale); return true; }
    if (name == "mass") { out = vNum(a->mass); return true; }
    if (name == "restitution") { out = vNum(a->restitution); return true; }
    if (name == "friction") { out = vNum(a->friction); return true; }
    if (name == "name") { out = vStr(a->name); return true; }
    if (name == "type") { out = vStr(a->type); return true; }
    if (name == "tag") { out = vStr(a->tag); return true; }
    if (name == "path") { out = vStr(nodePathOf(a)); return true; }
    if (name == "script") { out = vStr(a->script); return true; }
    if (name == "image") { out = a->img >= 0 ? vStr(e->images[a->img]->path) : vStr(""); return true; }
    if (name == "text") { out = vStr(a->text); return true; }
    if (name == "textSize") { out = vNum(a->textSize); return true; }
    if (name == "color" || name == "fillColor") {
        if (!a->fillColor) { out = vNull(); return true; }
        Value arr = vArr();
        GArr* g = asArr(arr);
        g->v.push_back(vInt((a->fillColor >> 16) & 255));
        g->v.push_back(vInt((a->fillColor >> 8) & 255));
        g->v.push_back(vInt(a->fillColor & 255));
        g->v.push_back(vInt((a->fillColor >> 24) & 255));
        out = arr; return true;
    }
    if (name == "visible") { out = vBool(a->visible); return true; }
    if (name == "alive") { out = vBool(a->alive); return true; }
    if (name == "solid") { out = vBool(a->solid); return true; }
    if (name == "body") { out = vStr(a->body); return true; }
    if (name == "flipx" || name == "flip") { out = vBool(a->flipSign != 0); return true; }
    if (name == "fixedScreen") { out = vBool(a->fixedScreen); return true; }
    if (name == "onFloor") { out = vBool(a->onFloor); return true; }
    if (name == "onWall") { out = vBool(a->onWall); return true; }
    if (name == "onCeiling") { out = vBool(a->onCeiling); return true; }
    if (name == "parent") { out = a->parent >= 0 && e->getNode(a->parent) ? vHandle(a->parent, H_ACTOR) : vNull(); return true; }
    if (name == "children") {
        Value r = vArr();
        GArr* g = asArr(r);
        for (size_t i = 0; i < a->children.size(); i++)
            if (e->getNode(a->children[i])) g->v.push_back(vHandle(a->children[i], H_ACTOR));
        out = r; return true;
    }
    if (name == "childCount") { out = vInt((i64)a->children.size()); return true; }
    if (name == "shapeCount") { out = vInt((i64)a->shapes.size()); return true; }
    if (name == "shapes") {
        Value r = vArr();
        GArr* g = asArr(r);
        for (size_t i = 0; i < a->shapes.size(); i++) g->v.push_back(vHandle(a->shapes[i], H_SHAPE));
        out = r; return true;
    }
    if (name == "index") {
        Node* p = e->getNode(a->parent);
        int idx = 0;
        if (p) for (size_t i = 0; i < p->children.size(); i++) if (p->children[i] == a->id) { idx = (int)i; break; }
        out = vInt(idx); return true;
    }
    return false;
}

static bool shapeFieldGet(Engine* e, Shape* s, const std::string& name, Value& out) {
    if (name == "gx" || name == "globalX") {
        ShapeXf xf;
        if (!e->shapeWorldOf(s->id, xf)) { out = vNum(0); return true; }
        out = vNum(xf.cx); return true;
    }
    if (name == "gy" || name == "globalY") {
        ShapeXf xf;
        if (!e->shapeWorldOf(s->id, xf)) { out = vNum(0); return true; }
        out = vNum(xf.cy); return true;
    }
    if (name == "angleTotal") {
        ShapeXf xf;
        if (!e->shapeWorldOf(s->id, xf)) { out = vNum(0); return true; }
        out = vNum(xf.ang * 180.0 / 3.14159265358979); return true;
    }
    if (name == "id") { out = vInt(s->id); return true; }
    if (name == "node") { out = vHandle(s->node, H_ACTOR); return true; }
    if (name == "name") { out = vStr(s->name); return true; }
    if (name == "kind") { out = vStr(s->kind == SHAPE_CIRCLE ? "circle" : "rect"); return true; }
    if (name == "w") { out = vNum(s->w); return true; }
    if (name == "h") { out = vNum(s->h); return true; }
    if (name == "r") { out = vNum(s->r); return true; }
    if (name == "ox") { out = vNum(s->ox); return true; }
    if (name == "oy") { out = vNum(s->oy); return true; }
    if (name == "angle") { out = vNum(s->angle); return true; }
    if (name == "enabled") { out = vBool(s->enabled); return true; }
    if (name == "solid") { out = vBool(s->solid); return true; }
    if (name == "trigger") { out = vBool(s->trigger); return true; }
    if (name == "layer") { out = vInt(s->layer); return true; }
    if (name == "mask") { out = vInt(s->mask); return true; }
    return false;
}

bool engineFieldGet(VM* vm, const Value& obj, const std::string& name, Value& out) {
    Engine* e = engineGlobal();
    if (!e) return false;
    if (obj.t == V_HANDLE && obj.ht == H_ACTOR) {
        Node* a = e->getNode(obj.h);
        if (!a) return false;
        return nodeFieldGet(e, a, name, out);
    }
    if (obj.t == V_HANDLE && obj.ht == H_SHAPE) {
        Shape* s = e->getShape(obj.h);
        if (!s) return false;
        return shapeFieldGet(e, s, name, out);
    }
    if (obj.t == V_HANDLE && obj.ht == H_IMAGE) {
        if (obj.h < 0 || obj.h >= (int)e->images.size()) return false;
        Image* im = e->images[obj.h];
        if (name == "w" || name == "width") { out = vInt(im->w); return true; }
        if (name == "h" || name == "height") { out = vInt(im->h); return true; }
        if (name == "path") { out = vStr(im->path); return true; }
        return false;
    }
    (void)vm;
    return false;
}

static bool nodeFieldSet(Engine* e, Node* a, const std::string& name, const Value& val, const char** err) {
    if (name == "x") { a->x = toNum(val); return true; }
    if (name == "y") { a->y = toNum(val); return true; }
    if (name == "gx" || name == "globalX") {
        double gx, gy;
        e->nodeWorldPos(a, gx, gy);
        // 借 setGlobalPos 的算法
        Node* p = e->getNode(a->parent);
        double px = 0, py = 0, pa = 0, psx = 1, psy = 1;
        if (p) e->nodeWorldTransform(p, px, py, pa, psx, psy);
        double rad = -pa * 3.14159265358979 / 180.0;
        double dx = toNum(val) - px, dy = gy - py;
        a->x = (dx * std::cos(rad) - dy * std::sin(rad)) / (std::fabs(psx) > 1e-6 ? psx : 1);
        a->y = (dx * std::sin(rad) + dy * std::cos(rad)) / (std::fabs(psy) > 1e-6 ? psy : 1);
        return true;
    }
    if (name == "gy" || name == "globalY") {
        double gx, gy;
        e->nodeWorldPos(a, gx, gy);
        Node* p = e->getNode(a->parent);
        double px = 0, py = 0, pa = 0, psx = 1, psy = 1;
        if (p) e->nodeWorldTransform(p, px, py, pa, psx, psy);
        double rad = -pa * 3.14159265358979 / 180.0;
        double dx = gx - px, dy = toNum(val) - py;
        a->x = (dx * std::cos(rad) - dy * std::sin(rad)) / (std::fabs(psx) > 1e-6 ? psx : 1);
        a->y = (dx * std::sin(rad) + dy * std::cos(rad)) / (std::fabs(psy) > 1e-6 ? psy : 1);
        return true;
    }
    if (name == "vx") { a->vx = toNum(val); return true; }
    if (name == "vy") { a->vy = toNum(val); return true; }
    if (name == "w" || name == "width") { a->w = toNum(val); return true; }
    if (name == "h" || name == "height") { a->h = toNum(val); return true; }
    if (name == "angle") { a->angle = toNum(val); return true; }
    if (name == "alpha") { a->alpha = toNum(val); return true; }
    if (name == "scale") { a->sx = toNum(val); a->sy = toNum(val); return true; }
    if (name == "sx") { a->sx = toNum(val); return true; }
    if (name == "sy") { a->sy = toNum(val); return true; }
    if (name == "z") { a->z = (int)toNum(val); return true; }
    if (name == "speed") { a->speed = toNum(val); return true; }
    if (name == "gravity") { a->gravity = toNum(val); a->useGravity = true; return true; }
    if (name == "gravityScale") { a->gravityScale = toNum(val); return true; }
    if (name == "mass") { a->mass = toNum(val); return true; }
    if (name == "restitution") { a->restitution = toNum(val); return true; }
    if (name == "friction") { a->friction = toNum(val); return true; }
    if (name == "name") { a->name = valToStr(val); return true; }
    if (name == "type") { a->type = valToStr(val); return true; }
    if (name == "tag") { a->tag = valToStr(val); return true; }
    if (name == "text") { a->text = valToStr(val); return true; }
    if (name == "textSize") { a->textSize = toNum(val); return true; }
    if (name == "color" || name == "fillColor") {
        if (val.t == V_ARR) {
            GArr* g = asArr(val);
            int r = g && g->v.size() > 0 ? (int)toNum(g->v[0]) : 255;
            int gg = g && g->v.size() > 1 ? (int)toNum(g->v[1]) : 255;
            int b = g && g->v.size() > 2 ? (int)toNum(g->v[2]) : 255;
            int al = g && g->v.size() > 3 ? (int)toNum(g->v[3]) : 255;
            a->fillColor = rgba(r, gg, b, al);
        } else {
            uint32_t c = (uint32_t)toNum(val);
            if ((c >> 24) == 0) c |= 0xFF000000u;
            a->fillColor = c;
        }
        return true;
    }
    if (name == "visible") { a->visible = isTruthy(val); return true; }
    if (name == "solid") { a->solid = isTruthy(val); return true; }
    if (name == "body") {
        a->body = valToStr(val);
        if (a->body == "area") a->solid = false;
        e->physDirty = true;
        return true;
    }
    if (name == "flipx" || name == "flip") { a->flipSign = isTruthy(val) ? 1 : 0; return true; }
    if (name == "fixedScreen") { a->fixedScreen = isTruthy(val); return true; }
    if (name == "alive") { if (!isTruthy(val)) e->removeNode(a->id); return true; }
    if (name == "image") {
        int idx = e->loadImageCached(valToStr(val));
        if (idx >= 0) { a->img = idx; a->w = e->images[idx]->w; a->h = e->images[idx]->h; }
        else if (err) *err = "找不到图片";
        return true;
    }
    if (err) {
        std::string m = "节点没有属性 '" + name + "'";
        *err = m.c_str();
    }
    return false;
}

static bool shapeFieldSet(Engine* e, Shape* s, const std::string& name, const Value& val, const char** err) {
    if (name == "name") { s->name = valToStr(val); return true; }
    if (name == "w") { s->w = toNum(val); return true; }
    if (name == "h") { s->h = toNum(val); return true; }
    if (name == "r") { s->r = toNum(val); return true; }
    if (name == "ox") { s->ox = toNum(val); return true; }
    if (name == "oy") { s->oy = toNum(val); return true; }
    if (name == "angle") { s->angle = toNum(val); return true; }
    if (name == "enabled") { s->enabled = isTruthy(val); e->physDirty = true; return true; }
    if (name == "solid") { s->solid = isTruthy(val); e->physDirty = true; return true; }
    if (name == "trigger") { s->trigger = isTruthy(val); e->physDirty = true; return true; }
    if (name == "layer") { s->layer = (int)toNum(val); return true; }
    if (name == "mask") { s->mask = (int)toNum(val); return true; }
    if (err) {
        std::string m = "碰撞箱没有属性 '" + name + "'";
        *err = m.c_str();
    }
    return false;
}

bool engineFieldSet(const Value& obj, const std::string& name, const Value& val, const char** err) {
    Engine* e = engineGlobal();
    if (!e) return false;
    if (obj.t == V_HANDLE && obj.ht == H_ACTOR) {
        Node* a = e->getNode(obj.h);
        if (!a) return false;
        return nodeFieldSet(e, a, name, val, err);
    }
    if (obj.t == V_HANDLE && obj.ht == H_SHAPE) {
        Shape* s = e->getShape(obj.h);
        if (!s) return false;
        return shapeFieldSet(e, s, name, val, err);
    }
    (void)err;
    return false;
}

bool engineCallMethod(VM* vm, const Value& recv, const std::string& name,
                      std::vector<Value>& args, Value& out, const char** err) {
    (void)err;
    Engine* e = engineGlobal();
    if (!e) return false;

    if (recv.t == V_HANDLE && recv.ht == H_SHAPE) {
        Shape* s = e->getShape(recv.h);
        if (!s) return false;
        if (name == "setSize") {
            s->w = argN(args, 0, s->w);
            s->h = argN(args, 1, s->h);
            s->r = argN(args, 0, s->r);
            out = vNull(); return true;
        }
        if (name == "setOffset") { s->ox = argN(args, 0); s->oy = argN(args, 1); out = vNull(); return true; }
        if (name == "enable") { s->enabled = true; e->physDirty = true; out = vNull(); return true; }
        if (name == "disable") { s->enabled = false; e->physDirty = true; out = vNull(); return true; }
        if (name == "setSolid") { s->solid = argB(args, 0, true); e->physDirty = true; out = vNull(); return true; }
        if (name == "setTrigger") { s->trigger = argB(args, 0, true); s->solid = !s->trigger; out = vNull(); return true; }
        if (name == "node") { out = vHandle(s->node, H_ACTOR); return true; }
        if (name == "remove" || name == "free") { e->removeShape(s->id); out = vNull(); return true; }
        return false;
    }

    if (recv.t == V_HANDLE && recv.ht == H_ACTOR) {
        Node* a = e->getNode(recv.h);
        if (!a) return false;
        if (name == "move") {
            a->x += argN(args, 0) * (args.size() > 2 ? argN(args, 2) : 1);
            a->y += argN(args, 1) * (args.size() > 2 ? argN(args, 2) : 1);
            out = vNull(); return true;
        }
        if (name == "setPos" || name == "pos") { a->x = argN(args, 0); a->y = argN(args, 1); out = vNull(); return true; }
        if (name == "call" || name == "callOn") {
            // 节点.call("函数名", 参数...)：等价于 callOn(节点, 函数名, 参数...)
            if (args.empty() || !vm) return false;
            std::vector<Value> aa;
            aa.push_back(vHandle(a->id, H_ACTOR));
            for (size_t i = 0; i < args.size(); i++) aa.push_back(args[i]);
            out = n_callOn(*vm, aa);
            return true;
        }
        if (name == "scriptOf") {
            std::vector<Value> aa; aa.push_back(vHandle(a->id, H_ACTOR));
            out = n_scriptOf(*vm, aa); return true;
        }
        if (name == "hasFunc") {
            std::vector<Value> aa; aa.push_back(vHandle(a->id, H_ACTOR));
            if (!args.empty()) aa.push_back(args[0]);
            out = n_hasFunc(*vm, aa); return true;
        }
        if (name == "funcsOf") {
            std::vector<Value> aa; aa.push_back(vHandle(a->id, H_ACTOR));
            out = n_funcsOf(*vm, aa); return true;
        }
        if (name == "jump" || name == "addForce") { a->vy = argN(args, 0, -300); a->useGravity = true; out = vNull(); return true; }
        if (name == "destroy" || name == "remove" || name == "free") { e->removeNode(a->id); out = vNull(); return true; }
        if (name == "setImage") {
            int idx = e->loadImageCached(argS(args, 0));
            if (idx >= 0) { a->img = idx; a->w = e->images[idx]->w; a->h = e->images[idx]->h; }
            out = vNull(); return true;
        }
        if (name == "distanceTo") {
            Node* b = args.empty() ? 0 : e->getNode(args[0].h);
            if (!b) { out = vNum(0); return true; }
            double ax, ay, bx, by;
            e->nodeWorldPos(a, ax, ay);
            e->nodeWorldPos(b, bx, by);
            double dx = ax - bx, dy = ay - by;
            out = vNum(std::sqrt(dx * dx + dy * dy)); return true;
        }
        if (name == "overlaps") {
            Node* b = args.empty() ? 0 : e->getNode(args[0].h);
            out = vBool(b && e->nodesOverlap(a->id, b->id, 0));
            return true;
        }
        if (name == "lookAt") {
            Node* b = args.empty() ? 0 : e->getNode(args[0].h);
            if (b) {
                double ax, ay, bx, by;
                e->nodeWorldPos(a, ax, ay);
                e->nodeWorldPos(b, bx, by);
                a->angle = std::atan2(by - ay, bx - ax) * 180.0 / 3.14159265 + 90;
            } else if (args.size() >= 2) {
                double ax, ay;
                e->nodeWorldPos(a, ax, ay);
                a->angle = std::atan2(argN(args, 1) - ay, argN(args, 0) - ax) * 180.0 / 3.14159265 + 90;
            }
            out = vNull(); return true;
        }
        if (name == "anim") {
            a->animCols = argI(args, 0, 1);
            a->animRows = argI(args, 1, 1);
            a->animCount = (int)(a->animCols * a->animRows);
            a->animFPS = argN(args, 2, 8);
            out = vNull(); return true;
        }
        if (name == "clampToScreen") {
            if (!e->camActive) {
                if (a->x - a->w / 2 < 0) a->x = a->w / 2;
                if (a->x + a->w / 2 > e->winW) a->x = e->winW - a->w / 2;
                if (a->y - a->h / 2 < 0) a->y = a->h / 2;
                if (a->y + a->h / 2 > e->winH) a->y = e->winH - a->h / 2;
            }
            out = vNull(); return true;
        }
        // ---- 节点树 ----
        if (name == "addChild") {
            Node* c = args.empty() ? 0 : e->getNode(args[0].h);
            if (c) e->attachNode(c->id, a->id);
            out = vNull(); return true;
        }
        if (name == "removeChild") {
            Node* c = args.empty() ? 0 : e->getNode(args[0].h);
            if (c) e->detachNode(c->id);
            out = vNull(); return true;
        }
        if (name == "getParent") { out = (a->parent >= 0 && e->getNode(a->parent)) ? vHandle(a->parent, H_ACTOR) : vNull(); return true; }
        if (name == "getChildren" || name == "children") {
            Value r = vArr();
            GArr* g = asArr(r);
            for (size_t i = 0; i < a->children.size(); i++)
                if (e->getNode(a->children[i])) g->v.push_back(vHandle(a->children[i], H_ACTOR));
            out = r; return true;
        }
        if (name == "getChild") {
            std::string want = argS(args, 0);
            for (size_t i = 0; i < a->children.size(); i++) {
                Node* c = e->getNode(a->children[i]);
                if (c && c->name == want) { out = vHandle(c->id, H_ACTOR); return true; }
            }
            out = vNull(); return true;
        }
        if (name == "find" || name == "getNode") { out = nodeVal(e->findNode(argS(args, 0), a->id)); return true; }
        if (name == "reparent") {
            Node* p = args.empty() ? 0 : e->getNode(args[0].h);
            if (p) {
                if (argB(args, 1, false)) e->setNodeParentKeepWorld(a->id, p->id);
                else e->attachNode(a->id, p->id);
            }
            out = vNull(); return true;
        }
        if (name == "clone") {
            std::vector<Value> aa;
            aa.push_back(vHandle(a->id, H_ACTOR));
            aa.push_back(vBool(argB(args, 0, true)));
            out = n_cloneNode(*vm, aa);
            return true;
        }
        if (name == "addBox") {
            Shape* s = e->addShape(a->id, SHAPE_RECT);
            if (s) {
                s->name = argS(args, 0, "body");
                s->w = argN(args, 1, a->w > 0 ? a->w : 32);
                s->h = argN(args, 2, a->h > 0 ? a->h : 32);
                s->ox = argN(args, 3, 0);
                s->oy = argN(args, 4, 0);
            }
            out = s ? vHandle(s->id, H_SHAPE) : vNull(); return true;
        }
        if (name == "addCircle") {
            Shape* s = e->addShape(a->id, SHAPE_CIRCLE);
            if (s) {
                s->name = argS(args, 0, "body");
                double def = (a->w > 0 && a->w < a->h ? a->w : a->h) / 2;
                if (def <= 0) def = 16;
                s->r = argN(args, 1, def);
                s->ox = argN(args, 2, 0);
                s->oy = argN(args, 3, 0);
            }
            out = s ? vHandle(s->id, H_SHAPE) : vNull(); return true;
        }
        if (name == "shapes") {
            Value r = vArr();
            GArr* g = asArr(r);
            for (size_t i = 0; i < a->shapes.size(); i++) g->v.push_back(vHandle(a->shapes[i], H_SHAPE));
            out = r; return true;
        }
        if (name == "moveAndSlide") {
            std::vector<Value> aa;
            aa.push_back(vHandle(a->id, H_ACTOR));
            n_moveAndSlide(*vm, aa);
            out = vNull(); return true;
        }
        if (name == "applyImpulse") {
            double m = a->mass > 0 ? a->mass : 1;
            a->vx += argN(args, 0) / m;
            a->vy += argN(args, 1) / m;
            out = vNull(); return true;
        }
        if (name == "follow") {
            e->camActive = true;
            e->camNode = a->id;
            e->heroId = 0;
            out = vNull(); return true;
        }
        if (name == "globalPos") {
            double gx, gy;
            e->nodeWorldPos(a, gx, gy);
            Value o = vObj();
            objSet(o, "x", vNum(gx));
            objSet(o, "y", vNum(gy));
            out = o; return true;
        }
        return false;
    }
    (void)vm;
    return false;
}
