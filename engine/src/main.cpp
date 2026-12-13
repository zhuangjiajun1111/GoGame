// GoGameScript 播放器 / 编译器 入口
// 用法：
//   ggplayer.exe                          内嵌游戏时直接运行（导出后的单文件 exe）
//   ggplayer.exe --run 项目目录            运行整个项目（读 project.json，多脚本）
//   ggplayer.exe --run game.ggs           运行单个脚本
//   ggplayer.exe --headless 300 项目目录   无窗口跑 300 帧（测试用）
//   ggplayer.exe --check g.ggs            只检查语法/编译
//   ggplayer.exe --ast g.ggs              输出语法树 JSON
//   ggplayer.exe --compile in.ggs out.ggb 编译成字节码
//   ggplayer.exe --runbc game.ggb         运行字节码
//   ggplayer.exe --symbols                输出内置函数表 JSON
//   ggplayer.exe --export out.exe 项目目录  导出单文件（发布版：字节码 + 加密打包）
//   ggplayer.exe --export-folder 输出目录 项目目录  导出文件夹（exe + game.pak）
//   ggplayer.exe --shot out.png 帧数 项目目录       截图
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "ggs_engine.h"
#include "ggs_json.h"
#include "ggs_native.h"
#include "ggs_parser.h"

static std::map<std::string, std::string> gBundle;
static bool gHasBundle = false;
static std::string gExeDir;
static std::string gProjDir;

// ---------------------------------------------------------------- 基础 IO
static std::string normPath(const std::string& p) {
    std::string s = p;
    for (size_t i = 0; i < s.size(); i++) if (s[i] == '\\') s[i] = '/';
    while (s.size() > 2 && s[0] == '.' && s[1] == '/') s = s.substr(2);
    return s;
}

static bool readDiskFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return false; }
    out.resize((size_t)sz);
    size_t rd = sz ? fread(&out[0], 1, (size_t)sz, f) : 0;
    fclose(f);
    return rd == (size_t)sz;
}

static bool writeDiskFile(const std::string& path, const std::string& data) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t wr = data.empty() ? 0 : fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    return wr == data.size();
}

static bool fileExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool dirExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// 资源读取：内嵌/独立包优先，其次磁盘
static bool bundleRead(const std::string& path, std::string& out) {
    std::string n = normPath(path);
    std::map<std::string, std::string>::iterator it = gBundle.find(n);
    if (it != gBundle.end()) { out = it->second; return true; }
    if (readDiskFile(n, out)) return true;
    if (!gProjDir.empty() && readDiskFile(gProjDir + "/" + n, out)) return true;
    return false;
}

static void putU32(std::string& s, unsigned v) {
    s += (char)(v & 255); s += (char)((v >> 8) & 255);
    s += (char)((v >> 16) & 255); s += (char)((v >> 24) & 255);
}
static unsigned getU32(const std::string& s, size_t p) {
    return (unsigned char)s[p] | ((unsigned char)s[p + 1] << 8) |
           ((unsigned char)s[p + 2] << 16) | ((unsigned char)s[p + 3] << 24);
}

// ---------------------------------------------------------------- 加密
// 说明：这是"防明文/防直接解包"的混淆级加密（RC4 + 内置密钥）。
// 想做到密码学强度需要每份发布单独换密钥，文档里有说明。
static const unsigned char GGS_KEY[32] = {
    0x9E, 0x3B, 0x71, 0xC4, 0x52, 0x8A, 0x1D, 0xF6, 0x44, 0xB1, 0x67, 0x2E,
    0xD9, 0x05, 0x83, 0xAC, 0x3F, 0xE2, 0x18, 0x9B, 0x74, 0x0C, 0xA5, 0x5D,
    0x21, 0xC9, 0x6B, 0xF0, 0x8D, 0x37, 0x92, 0x6A
};

static void ggsCrypt(std::string& data, unsigned nonce) {
    unsigned char key[36];
    memcpy(key, GGS_KEY, 32);
    key[32] = (unsigned char)(nonce & 255);
    key[33] = (unsigned char)((nonce >> 8) & 255);
    key[34] = (unsigned char)((nonce >> 16) & 255);
    key[35] = (unsigned char)((nonce >> 24) & 255);
    unsigned char S[256];
    for (int i = 0; i < 256; i++) S[i] = (unsigned char)i;
    int j = 0;
    for (int i = 0; i < 256; i++) {
        j = (j + S[i] + key[i % 36]) & 255;
        unsigned char t = S[i]; S[i] = S[j]; S[j] = t;
    }
    int a = 0, b = 0;
    for (size_t k = 0; k < data.size(); k++) {
        a = (a + 1) & 255;
        b = (b + S[a]) & 255;
        unsigned char t = S[a]; S[a] = S[b]; S[b] = t;
        data[k] = (char)((unsigned char)data[k] ^ S[(S[a] + S[b]) & 255]);
    }
}

static unsigned crc32of(const std::string& d) {
    static unsigned tab[256];
    static bool init = false;
    if (!init) {
        for (unsigned i = 0; i < 256; i++) {
            unsigned c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            tab[i] = c;
        }
        init = true;
    }
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < d.size(); i++)
        c = tab[(c ^ (unsigned char)d[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// ---------------------------------------------------------------- 资源包
// GGSPK2 结构：magic(6) flags(4) count(4) { nameLen(4) name dataLen(4) nonce(4) crc(4) data }
//   flags bit0 = 条目已加密
struct PackEntry {
    std::string name;
    std::string data;
};

static bool parsePack(const std::string& blob, size_t start, size_t end, std::string& err) {
    if (end < start + 14) { err = "资源包太短"; return false; }
    if (blob.compare(start, 6, "GGSPK1") == 0) {
        // 旧格式（明文），保持兼容
        size_t q = start + 6;
        unsigned count = getU32(blob, q); q += 4;
        for (unsigned i = 0; i < count && q + 4 <= end; i++) {
            unsigned nl = getU32(blob, q); q += 4;
            if (q + nl > end) break;
            std::string name = blob.substr(q, nl); q += nl;
            if (q + 4 > end) break;
            unsigned dl = getU32(blob, q); q += 4;
            if (q + dl > end) break;
            gBundle[name] = blob.substr(q, dl);
            q += dl;
        }
        return true;
    }
    if (blob.compare(start, 6, "GGSPK2") != 0) { err = "不是 GoGame 资源包"; return false; }
    size_t q = start + 6;
    if (q + 8 > end) { err = "资源包头不完整"; return false; }
    unsigned flags = getU32(blob, q); q += 4;
    unsigned count = getU32(blob, q); q += 4;
    bool enc = (flags & 1) != 0;
    for (unsigned i = 0; i < count; i++) {
        if (q + 4 > end) break;
        unsigned nl = getU32(blob, q); q += 4;
        if (q + nl > end) break;
        std::string name = blob.substr(q, nl); q += nl;
        if (q + 12 > end) break;
        unsigned dl = getU32(blob, q); q += 4;
        unsigned nonce = getU32(blob, q); q += 4;
        unsigned crc = getU32(blob, q); q += 4;
        if (q + dl > end) break;
        std::string data = blob.substr(q, dl); q += dl;
        if (enc) {
            ggsCrypt(data, nonce);
            if (crc && crc32of(data) != crc) {
                err = "资源损坏（校验失败）：" + name;
                return false;
            }
        }
        gBundle[name] = data;
    }
    return true;
}

static bool loadBundleFromExe() {
    char buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(0, buf, sizeof(buf));
    if (!n) return false;
    std::string exe(buf, n);
    size_t sl = exe.find_last_of("/\\");
    if (sl != std::string::npos) gExeDir = exe.substr(0, sl);
    std::string data;
    if (!readDiskFile(exe, data)) return false;
    // 尾部：payload + u32 size + "GGSPKG01"/"GGSPKG02"
    if (data.size() < 16) return false;
    bool v2 = data.compare(data.size() - 8, 8, "GGSPKG02") == 0;
    bool v1 = data.compare(data.size() - 8, 8, "GGSPKG01") == 0;
    if (!v1 && !v2) return false;
    size_t p = data.size() - 12;
    unsigned sz = getU32(data, p);
    if (sz == 0 || sz > data.size() - 12) return false;
    std::string err;
    if (!parsePack(data, data.size() - 12 - sz, data.size() - 12, err)) return false;
    gHasBundle = !gBundle.empty();
    return gHasBundle;
}

// 文件夹发布版：exe 旁边放 game.pak
static bool loadBundleFromPak(const std::string& pak) {
    std::string data;
    // 先按当前目录找，找不到再按 exe 所在目录找：
    // 这样在别处敲 "游戏目录\game.exe" 也能正确读到同目录的 game.pak
    if (!readDiskFile(pak, data)) {
        if (gExeDir.empty()) return false;
        std::string alt = gExeDir + "/" + pak;
        if (!readDiskFile(alt, data)) return false;
    }
    std::string err;
    if (!parsePack(data, 0, data.size(), err)) {
        printf("资源包读取失败：%s\n", err.c_str());
        return false;
    }
    gHasBundle = !gBundle.empty();
    return gHasBundle;
}

// ---------------------------------------------------------------- 项目配置
struct ProjCfg {
    std::string dir;          // 项目目录（打包版为空）
    std::string name;
    std::string title;
    int winW, winH, fps;
    bool hasBgColor;
    int bgR, bgG, bgB;
    std::string bgImage, bgMode;
    double bgW, bgH;          // 背景绘制尺寸，0 = 用图片原始尺寸
    bool splashOn;
    std::string splashImage, splashText;
    double splashDur, splashFade;
    bool encrypt;
    bool consoleShow;         // 导出成 exe 时是否保留黑色控制台窗口
    struct F {
        std::string path, bc, actor;
        std::vector<std::string> actors;   // 一个脚本挂多个节点（每个节点一份独立实例）
    };
    std::vector<F> files;
    std::string rawJson;      // project.json 原文（节点树复用同一套解析）
    bool hasNodes;            // 用了新的 nodes 树结构
    std::string startScene;   // 启动时加载的场景文件
    struct A {
        std::string name, image, script, tag;
        double x, y, speed;
        bool solid, visible;
        int z;
        A() : x(0), y(0), speed(0), solid(false), visible(true), z(0) {}
    };
    std::vector<A> actors;
    ProjCfg() : winW(800), winH(600), fps(60), hasBgColor(false), bgR(24), bgG(28), bgB(40),
                bgMode("repeat"), bgW(0), bgH(0), splashOn(false), splashDur(1.2), splashFade(0.35), encrypt(true), consoleShow(true),
                hasNodes(false) {}
};

static bool loadProjectCfg(const std::string& dir, ProjCfg& cfg, std::string& err) {
    std::string text;
    std::string rel = dir.empty() ? "project.json" : (dir + "/project.json");
    if (!bundleRead(rel, text)) {
        // 老项目没有 project.json：只要目录里有 main.ggs 就按单脚本跑
        std::string probe;
        if (!dir.empty() && bundleRead(dir + "/main.ggs", probe)) {
            cfg.dir = dir;
            gProjDir = dir;
            size_t slash = dir.find_last_of("/\\");
            cfg.name = slash == std::string::npos ? dir : dir.substr(slash + 1);
            cfg.title = cfg.name;
            ProjCfg::F e;
            e.path = "main.ggs";
            cfg.files.push_back(e);
            return true;
        }
        err = "找不到 project.json";
        return false;
    }
    JVal root;
    if (!jsonParse(text, root, err)) return false;
    cfg.rawJson = text;
    cfg.dir = dir;
    // 脚本/资源都按项目目录解析
    if (!dir.empty()) gProjDir = dir;
    cfg.name = root.str("name", "game");
    const JVal* w = root.get("window");
    if (w) {
        cfg.winW = (int)w->num("width", cfg.winW);
        cfg.winH = (int)w->num("height", cfg.winH);
        cfg.fps = (int)w->num("fps", cfg.fps);
        cfg.title = w->str("title", cfg.title);
    }
    if (cfg.title.empty()) cfg.title = cfg.name;
    const JVal* bg = root.get("background");
    if (bg) {
        cfg.bgImage = bg->str("image");
        cfg.bgMode = bg->str("mode", "repeat");
        cfg.bgW = bg->num("width", 0);
        cfg.bgH = bg->num("height", 0);
        const JVal* c = bg->get("color");
        if (c && c->isArr() && c->size() >= 3) {
            cfg.hasBgColor = true;
            cfg.bgR = (int)c->at(0).n; cfg.bgG = (int)c->at(1).n; cfg.bgB = (int)c->at(2).n;
        }
    }
    const JVal* sp = root.get("splash");
    if (sp && !sp->isNull()) {
        cfg.splashOn = true;
        cfg.splashImage = sp->str("image");
        cfg.splashText = sp->str("text");
        cfg.splashDur = sp->num("duration", 1.2);
        cfg.splashFade = sp->num("fade", 0.35);
    }
    cfg.encrypt = root.boolean("encrypt", true);
    cfg.consoleShow = root.boolean("console", true);
    cfg.startScene = root.str("startScene");
    const JVal* nd = root.get("nodes");
    cfg.hasNodes = (nd && nd->isArr());

    const JVal* files = root.get("files");
    if (files && files->isArr()) {
        for (int i = 0; i < files->size(); i++) {
            const JVal& f = files->at(i);
            ProjCfg::F e;
            e.path = f.str("path");
            e.bc = f.str("bc");
            e.actor = f.str("actor");
            // 可选：一个脚本控制多个节点，比如 ai.ggs 挂到 npc_a/npc_b/npc_c
            const JVal* as = f.get("actors");
            if (as && as->isArr()) {
                for (int k = 0; k < as->size(); k++) {
                    std::string nm = (as->at(k).t == JVal::STR) ? as->at(k).s : "";
                    if (!nm.empty()) e.actors.push_back(nm);
                }
            }
            if (!e.path.empty() || !e.bc.empty()) cfg.files.push_back(e);
        }
    }
    if (cfg.files.empty()) {
        // 老项目：只有 main.ggs 也能跑
        ProjCfg::F e;
        e.path = root.str("main", "main.ggs");
        cfg.files.push_back(e);
    }
    const JVal* actors = root.get("actors");
    if (actors && actors->isArr()) {
        for (int i = 0; i < actors->size(); i++) {
            const JVal& a = actors->at(i);
            ProjCfg::A e;
            e.name = a.str("name");
            e.image = a.str("image");
            e.script = a.str("script");
            e.tag = a.str("tag");
            e.x = a.num("x", cfg.winW / 2.0);
            e.y = a.num("y", cfg.winH / 2.0);
            e.speed = a.num("speed", 0);
            e.solid = a.boolean("solid", false);
            e.visible = a.boolean("visible", true);
            e.z = (int)a.num("z", 0);
            if (!e.name.empty()) cfg.actors.push_back(e);
        }
    }
    return true;
}

// ---------------------------------------------------------------- 启动动画
static void showSplash(Engine& e, const ProjCfg& cfg) {
    if (halIsHeadless() || !cfg.splashOn) return;
    if (cfg.splashImage.empty() && cfg.splashText.empty()) return;
    Image* img = cfg.splashImage.empty() ? 0 : ggsLoadImageFile(cfg.splashImage);
    int w = cfg.winW, h = cfg.winH;
    if (w <= 0 || h <= 0) { w = 800; h = 600; }
    fbInit(e.fb, w, h);
    if (!halInit(w, h, cfg.title.c_str())) return;
    e.createdNow = true;
    e.created = true;
    e.winW = w;
    e.winH = h;

    double t0 = halNow();
    double dur = cfg.splashDur < 0.2 ? 0.2 : cfg.splashDur;
    double fade = cfg.splashFade < 0 ? 0 : cfg.splashFade;
    while (true) {
        if (!halPump()) break;
        double t = halNow() - t0;
        if (t >= dur) break;
        double a = 1.0;
        if (fade > 0) {
            if (t < fade) a = t / fade;
            else if (t > dur - fade) a = (dur - t) / fade;
        }
        if (a < 0) a = 0;
        if (a > 1) a = 1;
        fbClear(e.fb, rgba(cfg.hasBgColor ? cfg.bgR : 12, cfg.hasBgColor ? cfg.bgG : 14,
                           cfg.hasBgColor ? cfg.bgB : 20, 255));
        if (img && img->w > 0) {
            // 等比缩放到屏幕 60% 以内，居中
            double maxW = w * 0.6, maxH = h * 0.6;
            double k = maxW / img->w;
            if (img->h * k > maxH) k = maxH / img->h;
            double dw = img->w * k, dh = img->h * k;
            fbDrawImage(e.fb, *img, (w - dw) / 2, (h - dh) / 2 - 20, k, k, 0, a, false, false, 0, 0, 0, 0);
        }
        if (!cfg.splashText.empty()) {
            double size = h * 0.06;
            double tw = halMeasureText(cfg.splashText, size, true);
            halDrawText(e.fb, (w - tw) / 2, h * 0.72, cfg.splashText, size,
                        rgba(240, 244, 255, 255), a, true);
        }
        // 进度条：底部一条细线，按时间推进
        double pw = (w * 0.4) * (t / dur);
        fbFillRect(e.fb, (w - w * 0.4) / 2, h * 0.84, w * 0.4, 3, rgba(255, 255, 255, 40), a);
        fbFillRect(e.fb, (w - w * 0.4) / 2, h * 0.84, pw, 3, rgba(110, 170, 255, 255), a);
        halPresent(e.fb);
        halSleepMs(16);
    }
    delete img;
}

// ---------------------------------------------------------------- 运行
// 把项目里的脚本装进引擎：优先用打包好的字节码（发布版），否则现场编译源码
// 一个文件可以绑多个节点（files[].actors）：每个节点一个独立 ScriptUnit + VM，
// 它们共用同一份代码、各有自己的 me 和全局变量，相当于「脚本是类、节点是实例」。
static bool attachScripts(Engine& e, const ProjCfg& cfg, std::string& err) {
    for (size_t i = 0; i < cfg.files.size(); i++) {
        const ProjCfg::F& f = cfg.files[i];
        std::vector<std::string> names = f.actors;
        if (names.empty()) names.push_back(f.actor);   // 没绑节点也要有 1 个单元（全局脚本）
        for (size_t k = 0; k < names.size(); k++) {
            std::string data;
            ScriptUnit* u = e.addUnit(f.path.empty() ? f.bc : f.path, names[k]);
            if (!f.bc.empty() && bundleRead(f.bc, data)) {
                if (!chunkDeserialize(u->chunk, data)) {
                    err = "字节码损坏：" + f.bc;
                    return false;
                }
                u->compiled = true;
                u->scenes = u->chunk.scenes;
                e.compiled = true;
                continue;
            }
            if (!bundleRead(f.path, data)) {
                err = "找不到脚本：" + f.path;
                return false;
            }
            std::string e1;
            if (!e.compileUnit(*u, data, e1)) {
                u->error = e1;
                err = f.path + "：" + e1;
                return false;
            }
        }
    }
    return true;
}

static void applyProjectSettings(Engine& e, const ProjCfg& cfg) {
    e.winW = cfg.winW;
    e.winH = cfg.winH;
    if (!cfg.title.empty()) e.title = cfg.title;
    if (cfg.fps > 0) {
        e.targetFPS = cfg.fps;
        e.minFrameTime = 1.0 / cfg.fps;
    }
    if (cfg.hasBgColor) {
        e.bgColor = rgba(cfg.bgR, cfg.bgG, cfg.bgB, 255);
        e.bgImage = -1;
    }
    if (!cfg.bgImage.empty()) {
        int idx = e.loadImageCached(cfg.bgImage);
        if (idx >= 0) {
            e.bgImage = idx;
            e.bgMode = cfg.bgMode;
            e.bgW = cfg.bgW;
            e.bgH = cfg.bgH;
        }
    }
    // 新结构：完整的节点树（节点可以有子节点、多碰撞箱）
    if (cfg.hasNodes && !cfg.rawJson.empty()) {
        std::string nerr;
        if (!e.buildNodesFromProject(cfg.rawJson, "nodes", 0, nerr)) {
            printf("节点树解析失败：%s\n", nerr.c_str());
        }
        if (!cfg.startScene.empty()) e.pendingSceneName = cfg.startScene;
        return;
    }
    // 老结构：扁平的 actors 列表，当成根节点下的 actor 节点
    for (size_t i = 0; i < cfg.actors.size(); i++) {
        const ProjCfg::A& a = cfg.actors[i];
        Node* ac = e.addNode("actor", a.name, 0);
        ac->tag = a.tag;
        ac->x = a.x;
        ac->y = a.y;
        if (a.speed > 0) ac->speed = a.speed;
        ac->solid = a.solid;
        ac->visible = a.visible;
        ac->z = a.z;
        if (!a.image.empty()) {
            int img = e.loadImageCached(a.image);
            if (img >= 0) {
                ac->img = img;
                ac->w = e.images[img]->w;
                ac->h = e.images[img]->h;
            }
        }
        if (a.solid) {
            Shape* sh = e.addShape(ac->id, SHAPE_RECT);
            if (sh) { sh->name = "body"; sh->solid = true; }
        }
    }
    if (!cfg.startScene.empty()) e.pendingSceneName = cfg.startScene;
}

// ---------------------------------------------------------------- 运行
// 导出成 GUI 程序（无控制台）时，玩家看不到 printf 的输出，
// 所以运行期错误要补一个弹窗，不然就是「双击没反应」。
static std::wstring mbWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = (int)s.size();
    int need = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), len, 0, 0);
    UINT cp = CP_UTF8;
    if (need <= 0) { cp = CP_ACP; need = MultiByteToWideChar(CP_ACP, 0, s.c_str(), len, 0, 0); }
    if (need <= 0) return std::wstring();
    std::wstring w((size_t)need, L'\0');
    MultiByteToWideChar(cp, 0, s.c_str(), len, &w[0], need);
    return w;
}
static void reportError(const std::string& msg) {
    printf("运行错误：%s\n", msg.c_str());
    fflush(stdout);
    if (!GetConsoleWindow()) {
        std::wstring w = mbWide(msg);
        MessageBoxW(0, w.c_str(), L"GoGame 运行错误", MB_OK | MB_ICONERROR);
    }
}

static int runProject(const ProjCfg& cfg, int frames, bool headless) {
    Engine engine;
    std::string err;
    if (!attachScripts(engine, cfg, err)) {
        printf("编译错误：%s\n", err.c_str());
        fflush(stdout);
        return 1;
    }
    if (headless) {
        halSetHeadless(true);
        engine.fixedDt = 1.0 / 60.0;
    }
    applyProjectSettings(engine, cfg);
    if (!headless) showSplash(engine, cfg);

    engine.start();
    if (!engine.scriptError.empty()) {
        reportError(engine.scriptError);
        engine.shutdown();
        return 1;
    }
    if (headless) {
        for (int i = 0; i < frames; i++) {
            if (!halPump()) break;
            engine.frame();
            if (!engine.scriptError.empty()) {
                reportError(engine.scriptError);
                engine.shutdown();
                halShutdown();
                return 1;
            }
            if (engine.wantQuit) break;
        }
        engine.shutdown();
        halShutdown();
        printf("OK 运行了 %d 帧\n", frames);
        fflush(stdout);
        return 0;
    }
    while (halPump()) {
        if (engine.wantQuit) break;
        engine.frame();
        halPresent(engine.fb);
        if (!engine.scriptError.empty()) {
            reportError(engine.scriptError);
        }
        double remain = engine.minFrameTime - (halNow() - engine.now);
        if (remain > 0 && remain < 0.25) halSleepMs((int)(remain * 1000));
    }
    engine.shutdown();
    halShutdown();
    return 0;
}

// 单个 .ggs（老用法，也用于编辑器里“只跑这个文件”）
static int runSingle(const std::string& scriptPath, int frames, bool headless) {
    std::string src;
    if (gProjDir.empty()) {
        std::string sp = normPath(scriptPath);
        size_t sl = sp.find_last_of('/');
        if (sl != std::string::npos) gProjDir = sp.substr(0, sl);
    }
    if (!bundleRead(scriptPath, src)) {
        printf("错误：找不到脚本 %s\n", scriptPath.c_str());
        return 1;
    }
    ProjCfg cfg;
    cfg.winW = 800;
    cfg.winH = 600;
    cfg.files.push_back(ProjCfg::F());
    cfg.files[0].path = normPath(scriptPath);
    // 单文件也能用项目设置（存在 project.json 就顺手读一下）
    ProjCfg full;
    std::string err;
    if (!gProjDir.empty() && loadProjectCfg(gProjDir, full, err) && !full.actors.empty())
        cfg.actors = full.actors;

    Engine engine;
    ScriptUnit* u = engine.addUnit(cfg.files[0].path, "");
    if (!engine.compileUnit(*u, src, err)) {
        printf("编译错误：%s\n", err.c_str());
        fflush(stdout);
        return 1;
    }
    if (headless) {
        halSetHeadless(true);
        engine.fixedDt = 1.0 / 60.0;
    }
    engine.winW = cfg.winW;
    engine.winH = cfg.winH;
    for (size_t i = 0; i < cfg.actors.size(); i++) {
        const ProjCfg::A& a = cfg.actors[i];
        Node* ac = engine.addActor();
        ac->name = a.name;
        ac->x = a.x;
        ac->y = a.y;
        if (!a.image.empty()) {
            int img = engine.loadImageCached(a.image);
            if (img >= 0) { ac->img = img; ac->w = engine.images[img]->w; ac->h = engine.images[img]->h; }
        }
    }
    Engine* save = engineGlobal();
    (void)save;
    engineSetGlobal(&engine);
    engine.start();
    if (!engine.scriptError.empty()) {
        reportError(engine.scriptError);
        engine.shutdown();
        return 1;
    }
    if (headless) {
        for (int i = 0; i < frames; i++) {
            if (!halPump()) break;
            engine.frame();
            if (!engine.scriptError.empty()) {
                reportError(engine.scriptError);
                engine.shutdown();
                halShutdown();
                return 1;
            }
            if (engine.wantQuit) break;
        }
        engine.shutdown();
        halShutdown();
        printf("OK 运行了 %d 帧\n", frames);
        fflush(stdout);
        return 0;
    }
    while (halPump()) {
        if (engine.wantQuit) break;
        engine.frame();
        halPresent(engine.fb);
        double remain = engine.minFrameTime - (halNow() - engine.now);
        if (remain > 0 && remain < 0.25) halSleepMs((int)(remain * 1000));
    }
    engine.shutdown();
    halShutdown();
    return 0;
}

// ---------------------------------------------------------------- 导出
static void gatherFiles(const std::string& dir, const std::string& rel,
                        std::vector<std::pair<std::string, std::string> >& out) {
    std::string pattern = dir + "/*";
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string name = fd.cFileName;
        if (name == "." || name == "..") continue;
        if (name.size() && name[0] == '.') continue;
        std::string full = dir + "/" + name;
        std::string r = rel.empty() ? name : rel + "/" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (name == "build" || name == "dist" || name == "node_modules" || name == ".git") continue;
            gatherFiles(full, r, out);
        } else {
            if (fd.nFileSizeHigh != 0) continue;
            if (fd.nFileSizeLow > 32 * 1024 * 1024) continue;
            std::string lower = name;
            for (size_t i = 0; i < lower.size(); i++) if (lower[i] >= 'A' && lower[i] <= 'Z') lower[i] += 32;
            if (lower == "ggsave.txt") continue;
            if (lower.size() > 4 && (lower.substr(lower.size() - 4) == ".exe" || lower.substr(lower.size() - 4) == ".ggb")) continue;
            // 发布版不放源码，只放编译后的字节码
            if (lower.size() > 4 && lower.substr(lower.size() - 4) == ".ggs") continue;
            out.push_back(std::make_pair(r, full));
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

// 从 JSON 原文里按顶层键取出对应的值片段，原样保留（节点树嵌套很深，
// 引擎里没有 JSON 写出器，这里直接把原文那段搬过去最省事、也不会丢字段）
static std::string extractJsonValue(const std::string& src, const char* key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = src.find(pat);
    while (p != std::string::npos) {
        size_t q = p + pat.size();
        // 键后面必须紧跟冒号，避免匹配到字符串里的同名内容
        while (q < src.size() && (src[q] == ' ' || src[q] == '\t' || src[q] == '\n' || src[q] == '\r')) q++;
        if (q < src.size() && src[q] == ':') {
            q++;
            while (q < src.size() && (src[q] == ' ' || src[q] == '\t' || src[q] == '\n' || src[q] == '\r')) q++;
            size_t start = q;
            int depth = 0;
            bool instr = false;
            for (; q < src.size(); q++) {
                char c = src[q];
                if (instr) {
                    if (c == '\\') { q++; continue; }
                    if (c == '"') instr = false;
                    continue;
                }
                if (c == '"') { instr = true; continue; }
                if (c == '{' || c == '[') { depth++; continue; }
                if (c == '}' || c == ']') {
                    if (depth == 0) return src.substr(start, q - start);
                    depth--;
                    if (depth == 0) return src.substr(start, q - start + 1);
                    continue;
                }
                if (c == ',' && depth == 0) return src.substr(start, q - start);
            }
            return src.substr(start);
        }
        p = src.find(pat, p + 1);
    }
    return std::string();
}

static std::string manifestJson(const ProjCfg& cfg, const std::vector<std::string>& bcNames) {
    std::string s = "{\n";
    s += "  \"name\": \"" + jsonEscape(cfg.name) + "\",\n";
    s += "  \"engine\": \"1.0.0\",\n";
    char buf[256];
    snprintf(buf, sizeof(buf), "  \"window\": { \"width\": %d, \"height\": %d, \"title\": \"%s\", \"fps\": %d },\n",
             cfg.winW, cfg.winH, jsonEscape(cfg.title).c_str(), cfg.fps);
    s += buf;
    if (!cfg.bgImage.empty()) {
        if (cfg.bgW > 0 || cfg.bgH > 0)
            snprintf(buf, sizeof(buf), "  \"background\": { \"image\": \"%s\", \"mode\": \"%s\", \"width\": %.0f, \"height\": %.0f },\n",
                     jsonEscape(cfg.bgImage).c_str(), jsonEscape(cfg.bgMode).c_str(), cfg.bgW, cfg.bgH);
        else
            snprintf(buf, sizeof(buf), "  \"background\": { \"image\": \"%s\", \"mode\": \"%s\" },\n",
                     jsonEscape(cfg.bgImage).c_str(), jsonEscape(cfg.bgMode).c_str());
        s += buf;
    }
    if (cfg.splashOn) {
        snprintf(buf, sizeof(buf),
                 "  \"splash\": { \"image\": \"%s\", \"text\": \"%s\", \"duration\": %.2f, \"fade\": %.2f },\n",
                 jsonEscape(cfg.splashImage).c_str(), jsonEscape(cfg.splashText).c_str(),
                 cfg.splashDur, cfg.splashFade);
        s += buf;
    }
    s += cfg.encrypt ? "  \"encrypt\": true,\n" : "  \"encrypt\": false,\n";
    s += cfg.consoleShow ? "  \"console\": true,\n" : "  \"console\": false,\n";
    s += "  \"files\": [\n";
    for (size_t i = 0; i < cfg.files.size(); i++) {
        const ProjCfg::F& f = cfg.files[i];
        snprintf(buf, sizeof(buf), "    { \"path\": \"%s\", \"bc\": \"%s\", \"actor\": \"%s\"",
                 jsonEscape(f.path).c_str(), jsonEscape(f.bc).c_str(),
                 jsonEscape(f.actor).c_str());
        s += buf;
        if (!f.actors.empty()) {
            s += ", \"actors\": [";
            for (size_t k = 0; k < f.actors.size(); k++) {
                s += "\"" + jsonEscape(f.actors[k]) + "\"";
                if (k + 1 < f.actors.size()) s += ", ";
            }
            s += "]";
        }
        s += (i + 1 < cfg.files.size()) ? " },\n" : " }\n";
    }
    s += "  ],\n";
    if (cfg.hasNodes) {
        // 新结构：节点树原样搬过来，附上启动场景
        std::string nodes = extractJsonValue(cfg.rawJson, "nodes");
        if (nodes.empty()) nodes = "[]";
        s += "  \"nodes\": " + nodes + ",\n";
        s += "  \"startScene\": \"" + jsonEscape(cfg.startScene) + "\"\n";
    } else if (!cfg.actors.empty()) {
        s += "  \"actors\": [\n";
        for (size_t i = 0; i < cfg.actors.size(); i++) {
            const ProjCfg::A& a = cfg.actors[i];
            snprintf(buf, sizeof(buf),
                     "    { \"name\": \"%s\", \"image\": \"%s\", \"script\": \"%s\", \"tag\": \"%s\", "
                     "\"x\": %.1f, \"y\": %.1f, \"speed\": %.1f, \"solid\": %s, \"visible\": %s, \"z\": %d }%s\n",
                     jsonEscape(a.name).c_str(), jsonEscape(a.image).c_str(), jsonEscape(a.script).c_str(),
                     jsonEscape(a.tag).c_str(), a.x, a.y, a.speed,
                     a.solid ? "true" : "false", a.visible ? "true" : "false", a.z,
                     i + 1 < cfg.actors.size() ? "," : "");
            s += buf;
        }
        s += "  ]\n";
    } else {
        s += "  \"actors\": []\n";
    }
    s += "}\n";
    (void)bcNames;
    return s;
}

// 把 .ggs 编译成字节码（返回是否成功），输出写进 entries
static bool compileToBytecode(const std::string& src, std::string& bc, std::string& err) {
    Parser ps;
    AstProgram prog;
    if (!ps.parse(src, prog)) { err = ps.error; return false; }
    Compiler c;
    Chunk ch;
    if (!c.compile(prog, ch)) {
        char b[512];
        snprintf(b, sizeof(b), "第 %d 行：%s", c.errLine, c.error.c_str());
        err = b;
        return false;
    }
    return chunkSerialize(ch, bc);
}

struct BuildResult {
    std::map<std::string, std::string> entries;   // 包内文件名 -> 内容
    ProjCfg cfg;
};

// 准备发布用的包内容（已编译 + 待加密）
static bool prepareRelease(const std::string& projectDir, BuildResult& br, std::string& err) {
    ProjCfg cfg;
    if (!loadProjectCfg(projectDir, cfg, err)) return false;
    cfg.dir = projectDir;
    if (cfg.title.empty()) cfg.title = cfg.name;

    std::vector<std::pair<std::string, std::string> > files;
    gatherFiles(projectDir, "", files);

    for (size_t i = 0; i < cfg.files.size(); i++) {
        ProjCfg::F& f = cfg.files[i];
        if (f.path.empty()) continue;
        std::string src;
        if (!readDiskFile(projectDir + "/" + f.path, src)) {
            err = "找不到脚本 " + f.path;
            return false;
        }
        std::string bc;
        std::string e1;
        if (!compileToBytecode(src, bc, e1)) {
            err = f.path + "：" + e1;
            return false;
        }
        std::string bcName = f.path;
        size_t dot = bcName.rfind('.');
        if (dot != std::string::npos) bcName = bcName.substr(0, dot);
        bcName += ".ggb";
        f.bc = bcName;
        br.entries[bcName] = bc;
    }
    // 资源（图片/音频/数据），源码与 exe 已在 gatherFiles 里过滤掉
    for (size_t i = 0; i < files.size(); i++) {
        std::string data;
        if (!readDiskFile(files[i].second, data)) continue;
        br.entries[files[i].first] = data;
    }
    br.entries["project.json"] = manifestJson(cfg, std::vector<std::string>());
    br.cfg = cfg;
    return true;
}

static std::string buildPackBlob(const BuildResult& br, bool encrypt) {
    std::string blob = "GGSPK2";
    putU32(blob, encrypt ? 1u : 0u);
    putU32(blob, (unsigned)br.entries.size());
    unsigned nonce = 0x5A17C3E9u;
    for (std::map<std::string, std::string>::const_iterator it = br.entries.begin();
         it != br.entries.end(); ++it) {
        std::string data = it->second;
        unsigned crc = crc32of(data);
        nonce = nonce * 1103515245u + 12345u;
        unsigned n = nonce ^ crc;
        if (encrypt) ggsCrypt(data, n);
        putU32(blob, (unsigned)it->first.size());
        blob += it->first;
        putU32(blob, (unsigned)data.size());
        putU32(blob, n);
        putU32(blob, crc);
        blob += data;
    }
    return blob;
}


// 把 exe 的 PE 头 Subsystem 改成 GUI(2) 或 CONSOLE(3)。
// 这样同一个 ggplayer.exe 导出的成品可以不带黑色控制台窗口。
// PE32 / PE32+ 的 Subsystem 字段都在 OptionalHeader 偏移 +68 处（2 字节）。
static bool patchExeSubsystem(std::string& exe, bool gui) {
    if (exe.size() < 0x40) return false;
    unsigned char* b = (unsigned char*)&exe[0];
    if (b[0] != 'M' || b[1] != 'Z') return false;
    unsigned peOff = (unsigned)b[0x3C] | ((unsigned)b[0x3D] << 8) |
                     ((unsigned)b[0x3E] << 16) | ((unsigned)b[0x3F] << 24);
    if (peOff + 24 + 70 > exe.size()) return false;
    if (b[peOff] != 'P' || b[peOff + 1] != 'E' || b[peOff + 2] != 0 || b[peOff + 3] != 0) return false;
    unsigned opt = peOff + 24;
    unsigned short magic = (unsigned short)(b[opt] | (b[opt + 1] << 8));
    if (magic != 0x010B && magic != 0x020B) return false;   // PE32 / PE32+
    size_t sub = (size_t)opt + 68;
    unsigned short want = gui ? 2u : 3u;                    // 2=WINDOWS_GUI 3=CONSOLE
    b[sub] = (unsigned char)(want & 0xFF);
    b[sub + 1] = (unsigned char)(want >> 8);
    return true;
}

static int doExport(const std::string& outExe, const std::string& project, bool encrypt, bool console) {
    std::string dir = project;
    if (fileExists(dir)) {
        size_t sl = dir.find_last_of("/\\");
        dir = sl != std::string::npos ? dir.substr(0, sl) : ".";
    }
    BuildResult br;
    std::string err;
    if (!prepareRelease(dir, br, err)) {
        printf("错误：%s\n", err.c_str());
        return 1;
    }
    std::string pack = buildPackBlob(br, encrypt);

    char me[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(0, me, sizeof(me));
    std::string self;
    if (!readDiskFile(std::string(me, n), self)) { printf("错误：读不到自身\n"); return 1; }
    std::string out = self;
    out += pack;
    putU32(out, (unsigned)pack.size());
    out += "GGSPKG02";
    // 只改 exe 本体那一小段的 PE 头，包内容不受影响
    if (!console) patchExeSubsystem(out, true);
    if (!writeDiskFile(outExe, out)) {
        printf("错误：无法写入 %s\n", outExe.c_str());
        return 1;
    }
    printf("OK 单文件 %s（%d 个文件，%.1f MB%s，%s）\n", outExe.c_str(),
           (int)br.entries.size(), out.size() / 1048576.0, encrypt ? "，已加密" : "",
           console ? "带控制台" : "无控制台");
    return 0;
}

// 逐级创建目录：Windows 的 CreateDirectoryA 不会自动补父目录
static void ensureDirs(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); i++) {
        char c = path[i];
        if (c == '/' || c == '\\') {
            if (cur.size() > 2) CreateDirectoryA(cur.c_str(), 0);
        }
        cur += c;
    }
    if (cur.size() > 1) CreateDirectoryA(cur.c_str(), 0);
}

static int doExportFolder(const std::string& outDir, const std::string& project, bool encrypt, bool console) {
    BuildResult br;
    std::string err;
    if (!prepareRelease(project, br, err)) {
        printf("错误：%s\n", err.c_str());
        return 1;
    }
    ensureDirs(outDir);
    std::string pack = buildPackBlob(br, encrypt);
    std::string pak = outDir + "/game.pak";
    if (!writeDiskFile(pak, pack)) { printf("错误：无法写入 %s\n", pak.c_str()); return 1; }
    // 复制播放器
    char me[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(0, me, sizeof(me));
    std::string self;
    if (!readDiskFile(std::string(me, n), self)) { printf("错误：读不到自身\n"); return 1; }
    std::string exeName = br.cfg.name.empty() ? "game" : br.cfg.name;
    std::string exe = outDir + "/" + exeName + ".exe";
    if (!console) patchExeSubsystem(self, true);
    if (!writeDiskFile(exe, self)) { printf("错误：无法写入 %s\n", exe.c_str()); return 1; }
    // 文件名用 ASCII：Windows 的 fopen 按 ANSI 代码页解释路径，
    // 中文文件名在不同语言系统上会变成乱码
    std::string readme =
        "GoGame 导出包\r\n"
        "===============\r\n"
        "双击 " + exeName + ".exe 开始游戏。\r\n"
        "game.pak 是加密后的游戏数据，请不要修改或删除。\r\n"
        "两个文件放在同一目录即可运行，可以整个文件夹拷给别人。\r\n";
    writeDiskFile(outDir + "/readme.txt", readme);
    printf("OK 文件夹 %s（%s.exe + game.pak，%d 个文件%s，%s）\n",
           outDir.c_str(), exeName.c_str(), (int)br.entries.size(), encrypt ? "，已加密" : "",
           console ? "带控制台" : "无控制台");
    return 0;
}

// ---------------------------------------------------------------- 参数
static int checkOrAst(const std::string& mode, const std::string& file) {
    std::string src;
    if (!bundleRead(file, src)) {
        printf("错误：找不到文件 %s\n", file.c_str());
        return 1;
    }
    Parser ps;
    AstProgram prog;
    if (!ps.parse(src, prog)) {
        printf("%s\n", ps.error.c_str());
        return 1;
    }
    if (mode == "--ast") {
        std::string js;
        astToJson(prog.root, js);
        printf("%s\n", js.c_str());
        return 0;
    }
    Compiler c;
    Chunk ch;
    if (!c.compile(prog, ch)) {
        char buf[512];
        snprintf(buf, sizeof(buf), "第 %d 行：%s", c.errLine, c.error.c_str());
        printf("%s\n", buf);
        return 1;
    }
    printf("OK\n");
    return 0;
}

int main(int argc, char** argv) {
    // 输出到管道/文件时不做全缓冲，否则编辑器控制台要等进程结束才看到日志
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    SetConsoleOutputCP(65001);

    bool bundled = loadBundleFromExe();
    if (!bundled) bundled = loadBundleFromPak("game.pak");

    if (!bundled) ggsFileReader = bundleRead;
    else ggsFileReader = bundleRead;

    if (argc < 2) {
        if (bundled) {
            gProjDir = gExeDir;
            ProjCfg cfg;
            std::string err;
            if (loadProjectCfg("", cfg, err)) return runProject(cfg, 0, false);
            return runSingle("main.ggs", 0, false);
        }
        printf("GoGameScript %s\n", ggsVersion().c_str());
        printf("用法：\n");
        printf("  ggplayer --run 项目目录\n");
        printf("  ggplayer --run game.ggs\n");
        printf("  ggplayer --headless 300 项目目录\n");
        printf("  ggplayer --check game.ggs\n");
        printf("  ggplayer --ast game.ggs\n");
        printf("  ggplayer --compile game.ggs game.ggb\n");
        printf("  ggplayer --runbc game.ggb\n");
        printf("  ggplayer --symbols\n");
        printf("  ggplayer --export out.exe 项目目录\n");
        printf("  ggplayer --export-folder 输出目录 项目目录\n");
        return 0;
    }
    std::string mode = argv[1];

    if (mode == "--symbols") {
        printf("%s\n", ggsNativesJson().c_str());
        return 0;
    }
    if (mode == "--check" || mode == "--ast") {
        if (argc < 3) { printf("缺少文件参数\n"); return 1; }
        std::string f = argv[2];
        if (dirExists(f)) f += "/main.ggs";
        return checkOrAst(mode, f);
    }
    if (mode == "--compile") {
        if (argc < 3) { printf("缺少文件参数\n"); return 1; }
        std::string src;
        if (!bundleRead(argv[2], src)) { printf("错误：找不到文件 %s\n", argv[2]); return 1; }
        Parser ps;
        AstProgram prog;
        if (!ps.parse(src, prog)) { printf("%s\n", ps.error.c_str()); return 1; }
        Compiler c;
        Chunk ch;
        if (!c.compile(prog, ch)) {
            char buf[512];
            snprintf(buf, sizeof(buf), "第 %d 行：%s", c.errLine, c.error.c_str());
            printf("%s\n", buf);
            return 1;
        }
        std::string out = argc > 3 ? argv[3] : "game.ggb";
        if (!chunkSave(ch, out)) { printf("写入失败\n"); return 1; }
        printf("OK -> %s\n", out.c_str());
        return 0;
    }
    if (mode == "--runbc") {
        if (argc < 3) return 1;
        Chunk ch;
        if (!chunkLoad(ch, argv[2])) { printf("字节码读取失败\n"); return 1; }
        Engine engine;
        engine.setChunk(ch);
        engine.start();
        while (halPump()) {
            if (engine.wantQuit) break;
            engine.frame();
            halPresent(engine.fb);
            double remain = engine.minFrameTime - (halNow() - engine.now);
            if (remain > 0 && remain < 0.25) halSleepMs((int)(remain * 1000));
        }
        engine.shutdown();
        halShutdown();
        return 0;
    }
    if (mode == "--export") {
        if (argc < 4) { printf("用法：--export out.exe 项目目录 [1=带控制台 0=不带]\n"); return 1; }
        bool csl = argc >= 5 ? (atoi(argv[4]) != 0) : true;
        return doExport(argv[2], argv[3], true, csl);
    }
    if (mode == "--export-folder") {
        if (argc < 4) { printf("用法：--export-folder 输出目录 项目目录 [1=带控制台 0=不带]\n"); return 1; }
        bool csl = argc >= 5 ? (atoi(argv[4]) != 0) : true;
        return doExportFolder(argv[2], argv[3], true, csl);
    }
    if (mode == "--shot") {
        if (argc < 5) { printf("用法：--shot out.png 帧数 项目目录\n"); return 1; }
        std::string target = argv[4];
        ProjCfg cfg;
        std::string err;
        bool isDir = dirExists(target);
        if (isDir) {
            if (!loadProjectCfg(target, cfg, err)) { printf("项目读取失败：%s\n", err.c_str()); return 1; }
        } else {
            cfg.files.push_back(ProjCfg::F());
            cfg.files[0].path = normPath(target);
            std::string sp = normPath(target);
            size_t sl2 = sp.find_last_of('/');
            if (sl2 != std::string::npos) gProjDir = sp.substr(0, sl2);
        }
        halSetHeadless(true);
        Engine engine;
        engine.fixedDt = 1.0 / 60.0;
        if (!attachScripts(engine, cfg, err)) { printf("编译错误：%s\n", err.c_str()); return 1; }
        applyProjectSettings(engine, cfg);
        engine.start();
        int n = atoi(argv[3]);
        // 也要走 halPump：这样 GGS_TEST_KEYS 的按键回放在截图模式下同样生效，
        // 可以截到「走了一段路之后」的画面
        for (int i = 0; i < n; i++) { halPump(); engine.frame(); }
        if (!engine.scriptError.empty()) {
            // 截图是自动化流程，不能弹窗卡住
            printf("运行错误：%s\n", engine.scriptError.c_str());
        }
        bool ok = ggsPngEncodeFile(argv[2], engine.fb);
        engine.shutdown();
        halShutdown();
        printf(ok ? "OK -> %s (%dx%d)\n" : "写入失败\n", argv[2], engine.fb.w, engine.fb.h);
        return ok ? 0 : 1;
    }
    if (mode == "--headless") {
        if (argc < 3) { printf("用法：--headless 帧数 项目目录\n"); return 1; }
        // 打包后的 exe：--headless 帧数 直接跑内置游戏（自动化测试用）
        if (argc < 4) {
            if (bundled) {
                gProjDir = gExeDir;
                ProjCfg cfg;
                std::string err;
                if (loadProjectCfg("", cfg, err)) return runProject(cfg, atoi(argv[2]), true);
                return runSingle("main.ggs", atoi(argv[2]), true);
            }
            printf("用法：--headless 帧数 项目目录\n");
            return 1;
        }
        std::string target = argv[3];
        ProjCfg cfg;
        std::string err;
        if (dirExists(target)) {
            if (!loadProjectCfg(target, cfg, err)) { printf("项目读取失败：%s\n", err.c_str()); return 1; }
            return runProject(cfg, atoi(argv[2]), true);
        }
        return runSingle(target, atoi(argv[2]), true);
    }
    if (mode == "--run") {
        if (argc < 3) return 1;
        std::string p = argv[2];
        if (dirExists(p)) {
            gProjDir = p;
            SetCurrentDirectoryA(p.c_str());
            ProjCfg cfg;
            std::string err;
            if (loadProjectCfg(p, cfg, err)) return runProject(cfg, 0, false);
            // 没有 project.json：退回老的 main.ggs
            return runSingle("main.ggs", 0, false);
        }
        return runSingle(p, 0, false);
    }
    // 打包后的单文件 exe：忽略外部参数，直接跑内置游戏
    if (bundled) {
        ProjCfg cfg;
        std::string err;
        if (loadProjectCfg("", cfg, err)) return runProject(cfg, 0, false);
        return runSingle("main.ggs", 0, false);
    }
    // 默认：当成脚本文件
    return runSingle(argv[1], 0, false);
}
