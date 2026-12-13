// 项目包（GGSPK1/GGSPK2）解析 + 项目装载 + 主循环
// 这里不碰 Win32：Windows 播放器、Android 运行器、以后的 ESP32 解释器共用同一份。
// 平台相关的只有 readDiskFile / writeDiskFile / fileExists / dirExists / ggReportError。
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
#include "ggs_project.h"

std::map<std::string, std::string> gBundle;
bool gHasBundle = false;
std::string gProjDir;

std::string normPath(const std::string& p) {
    std::string s = p;
    for (size_t i = 0; i < s.size(); i++) if (s[i] == '\\') s[i] = '/';
    while (s.size() > 2 && s[0] == '.' && s[1] == '/') s = s.substr(2);
    return s;
}

bool bundleRead(const std::string& path, std::string& out) {
    std::string n = normPath(path);
    std::map<std::string, std::string>::iterator it = gBundle.find(n);
    if (it != gBundle.end()) { out = it->second; return true; }
    if (readDiskFile(n, out)) return true;
    if (!gProjDir.empty() && readDiskFile(gProjDir + "/" + n, out)) return true;
    return false;
}

void putU32(std::string& s, unsigned v) {
    s += (char)(v & 255); s += (char)((v >> 8) & 255);
    s += (char)((v >> 16) & 255); s += (char)((v >> 24) & 255);
}
unsigned getU32(const std::string& s, size_t p) {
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

void ggsCrypt(std::string& data, unsigned nonce) {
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

unsigned crc32of(const std::string& d) {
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

bool parsePack(const std::string& blob, size_t start, size_t end, std::string& err) {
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

ProjCfg::ProjCfg() : winW(800), winH(600), fps(60), hasBgColor(false), bgR(24), bgG(28), bgB(40),
                     bgMode("repeat"), bgW(0), bgH(0), splashOn(false), splashDur(1.2), splashFade(0.35),
                     encrypt(true), consoleShow(true), hasNodes(false) {}


bool loadProjectCfg(const std::string& dir, ProjCfg& cfg, std::string& err) {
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
void showSplash(Engine& e, const ProjCfg& cfg) {
    if (halIsHeadless() || !cfg.splashOn) return;
    if (cfg.splashImage.empty() && cfg.splashText.empty()) return;
    Image* img = cfg.splashImage.empty() ? 0 : ggsLoadImageFile(cfg.splashImage);
    int w = cfg.winW, h = cfg.winH;
    if (w <= 0 || h <= 0) { w = 800; h = 600; }
    fbInit(e.fb, w, h);
    // 内存受限平台（ESP32）fbInit 可能缩小画布，局部变量与逻辑坐标都跟随
    w = e.fb.w;
    h = e.fb.h;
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
bool attachScripts(Engine& e, const ProjCfg& cfg, std::string& err) {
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

void applyProjectSettings(Engine& e, const ProjCfg& cfg) {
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
int runProject(const ProjCfg& cfg, int frames, bool headless) {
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
        ggReportError(engine.scriptError);
        engine.shutdown();
        return 1;
    }
    if (headless) {
        for (int i = 0; i < frames; i++) {
            if (!halPump()) break;
            engine.frame();
            if (!engine.scriptError.empty()) {
                ggReportError(engine.scriptError);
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
            ggReportError(engine.scriptError);
        }
        double remain = engine.minFrameTime - (halNow() - engine.now);
        if (remain > 0 && remain < 0.25) halSleepMs((int)(remain * 1000));
    }
    engine.shutdown();
    halShutdown();
    return 0;
}

// 单个 .ggs（老用法，也用于编辑器里“只跑这个文件”）
int runSingle(const std::string& scriptPath, int frames, bool headless) {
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
        ggReportError(engine.scriptError);
        engine.shutdown();
        return 1;
    }
    if (headless) {
        for (int i = 0; i < frames; i++) {
            if (!halPump()) break;
            engine.frame();
            if (!engine.scriptError.empty()) {
                ggReportError(engine.scriptError);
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

// 从内存里的整包数据装载（Android 从 assets 读、ESP32 从 flash 读都走这条）
bool loadBundleFromBytes(const std::string& blob, std::string& err) {
    if (!parsePack(blob, 0, blob.size(), err)) return false;
    gHasBundle = !gBundle.empty();
    return gHasBundle;
}
