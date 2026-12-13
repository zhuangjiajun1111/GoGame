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
#include <cctype>
#include <map>
#include <string>
#include <vector>
#include "ggs_engine.h"
#include "ggs_json.h"
#include "ggs_native.h"
#include "ggs_parser.h"
#include "ggs_project.h"

std::string gExeDir;      // exe 所在目录（找同目录的 game.pak 用）

// ---------------------------------------------------------------- 基础 IO
bool readDiskFile(const std::string& path, std::string& out) {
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

bool writeDiskFile(const std::string& path, const std::string& data) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t wr = data.empty() ? 0 : fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    return wr == data.size();
}

bool fileExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool dirExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// 资源读取：内嵌/独立包优先，其次磁盘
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

// 单个 .ggp 项目包：整份数据就是 GGSPK2 资源包，外面没有 exe 壳
static bool loadBundleFromGgp(const std::string& path) {
    std::string data;
    if (!readDiskFile(path, data)) return false;
    if (data.size() < 8) return false;
    // 走和 Android / ESP32 完全相同的装载路径（从内存字节流解析）
    std::string err;
    if (!loadBundleFromBytes(data, err)) {
        printf("项目包读取失败：%s\n", err.c_str());
        return false;
    }
    return gHasBundle;
}

static bool isGgpPath(const std::string& p) {
    if (p.size() < 4) return false;
    std::string e = p.substr(p.size() - 4);
    for (size_t i = 0; i < e.size(); i++) e[i] = (char)tolower((unsigned char)e[i]);
    return e == ".ggp";
}

// ---------------------------------------------------------------- 项目配置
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
void ggReportError(const std::string& msg) {
    printf("运行错误：%s\n", msg.c_str());
    fflush(stdout);
    if (!GetConsoleWindow()) {
        std::wstring w = mbWide(msg);
        MessageBoxW(0, w.c_str(), L"GoGame 运行错误", MB_OK | MB_ICONERROR);
    }
}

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

// .ggp 项目包：一条独立的包文件（字节码 + 素材 + project.json），
// 双击 / 拖到 ggplayer.exe 上 / 命令行 ggplayer game.ggp 都能跑。
// 文件本身就是 GGSPK2 格式，没有 exe 头，所以 ESP32 之类的移植版
// 只要实现同一个解析器就能直接读这个文件。
static int doExportGgp(const std::string& outFile, const std::string& project, bool encrypt) {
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
    if (!writeDiskFile(outFile, pack)) {
        printf("错误：无法写入 %s\n", outFile.c_str());
        return 1;
    }
    printf("OK 项目包 %s（%d 个文件，%.1f KB%s）\n", outFile.c_str(),
           (int)br.entries.size(), pack.size() / 1024.0, encrypt ? "，已加密" : "");
    printf("   运行：ggplayer.exe %s\n", outFile.c_str());
    return 0;
}

// 看包里有什么：给移植（ESP32 解释器）和排查问题用
static int doInfo(const std::string& file) {
    std::string data;
    if (!readDiskFile(file, data)) { printf("错误：找不到 %s\n", file.c_str()); return 1; }
    if (data.size() < 14) { printf("错误：文件太短\n"); return 1; }
    bool v1 = data.compare(0, 6, "GGSPK1") == 0;
    bool v2 = data.compare(0, 6, "GGSPK2") == 0;
    if (!v1 && !v2) { printf("错误：不是 GoGame 项目包（开头应该是 GGSPK2）\n"); return 1; }
    unsigned flags = 0;
    if (v2) flags = getU32(data, 6);
    std::string err;
    if (!parsePack(data, 0, data.size(), err)) { printf("读取失败：%s\n", err.c_str()); return 1; }
    printf("GoGame 项目包：%s\n", file.c_str());
    printf("  格式    GGSPK%s\n", v2 ? "2" : "1");
    printf("  加密    %s\n", (v2 && (flags & 1)) ? "是" : "否（明文，可直接看内容）");
    printf("  大小    %.1f KB\n", data.size() / 1024.0);
    printf("  文件    %d 个\n", (int)gBundle.size());
    long total = 0;
    for (std::map<std::string, std::string>::iterator it = gBundle.begin(); it != gBundle.end(); ++it) {
        printf("          %-28s %8d 字节\n", it->first.c_str(), (int)it->second.size());
        total += (long)it->second.size();
    }
    printf("  合计    %ld 字节（解包后）\n", total);
    std::map<std::string, std::string>::iterator pj = gBundle.find("project.json");
    if (pj != gBundle.end()) {
        JVal root;
        std::string jerr;
        if (jsonParse(pj->second, root, jerr)) {
            std::string name = root.str("name", "");
            std::string title = root.str("title", "");
            const JVal* win = root.get("window");
            printf("  项目    %s", name.c_str());
            if (!title.empty()) printf("（%s）", title.c_str());
            printf("\n");
            if (win) printf("  窗口    %d x %d @ %d fps\n", (int)win->num("width", 0), (int)win->num("height", 0),
                            (int)win->num("fps", 60));
            std::string ss = root.str("startScene", "");
            if (!ss.empty()) printf("  起始场景 %s\n", ss.c_str());
        }
    }
    printf("  提示    用同一份 ggplayer.exe 就能运行：ggplayer.exe %s\n", file.c_str());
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
    // 参数里直接给了一个 .ggp 项目包：不需要 --run，双击/拖进来也能玩
    if (!bundled && argc >= 2 && argv[1][0] != '-' && isGgpPath(argv[1])) {
        if (loadBundleFromGgp(argv[1])) bundled = true;
    }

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
        printf("  ggplayer --export-ggp out.ggp 项目目录\n");
        printf("  ggplayer game.ggp                      直接运行项目包\n");
        printf("  ggplayer --info game.ggp               看包里有什么\n");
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
    if (mode == "--export-ggp") {
        if (argc < 4) { printf("用法：--export-ggp out.ggp 项目目录 [1=加密 0=明文]\n"); return 1; }
        bool enc = argc >= 5 ? (atoi(argv[4]) != 0) : true;
        return doExportGgp(argv[2], argv[3], enc);
    }
    if (mode == "--info") {
        if (argc < 3) { printf("用法：--info game.ggp\n"); return 1; }
        return doInfo(argv[2]);
    }
    if (mode == "--shot") {
        if (argc < 5) { printf("用法：--shot out.png 帧数 项目目录\n"); return 1; }
        std::string target = argv[4];
        ProjCfg cfg;
        std::string err;
        bool isDir = dirExists(target);
        if (isDir) {
            if (!loadProjectCfg(target, cfg, err)) { printf("项目读取失败：%s\n", err.c_str()); return 1; }
        } else if (isGgpPath(target) && loadBundleFromGgp(target)) {
            if (!loadProjectCfg("", cfg, err)) { printf("项目读取失败：%s\n", err.c_str()); return 1; }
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
        if (isGgpPath(target) && loadBundleFromGgp(target)) {
            if (!loadProjectCfg("", cfg, err)) { printf("项目读取失败：%s\n", err.c_str()); return 1; }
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
        if (isGgpPath(p) && loadBundleFromGgp(p)) {
            ProjCfg cfg;
            std::string err;
            if (loadProjectCfg("", cfg, err)) return runProject(cfg, 0, false);
            printf("项目包里没有 project.json\n");
            return 1;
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
