// 项目包 + 项目装载的公共接口
// Windows 播放器 / Android 运行器 / ESP32 解释器都用这一套：
//   平台层实现 readDiskFile / writeDiskFile / fileExists / dirExists / ggReportError
//   剩下的解析、装载、主循环都在 ggs_project.cpp 里，不含任何平台头文件。
#ifndef GGS_PROJECT_H
#define GGS_PROJECT_H

#include <map>
#include <string>
#include <vector>
#include "ggs_engine.h"

// ---- 平台层必须实现 ----
bool readDiskFile(const std::string& path, std::string& out);
bool writeDiskFile(const std::string& path, const std::string& data);
bool fileExists(const std::string& p);
bool dirExists(const std::string& p);
void ggReportError(const std::string& msg);      // 运行期错误：有控制台打印，没有就弹窗/日志

// ---- 资源包 ----
extern std::map<std::string, std::string> gBundle;   // 打进 exe / .ggp / game.pak 的内容
extern bool gHasBundle;
extern std::string gProjDir;                          // 项目目录（打包版为空）

std::string normPath(const std::string& p);
bool bundleRead(const std::string& path, std::string& out);
void putU32(std::string& s, unsigned v);
unsigned getU32(const std::string& s, size_t p);
void ggsCrypt(std::string& data, unsigned nonce);
unsigned crc32of(const std::string& d);
bool parsePack(const std::string& blob, size_t start, size_t end, std::string& err);
bool loadBundleFromBytes(const std::string& blob, std::string& err);

// ---- 项目配置 ----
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
    ProjCfg();
};

bool loadProjectCfg(const std::string& dir, ProjCfg& cfg, std::string& err);
void showSplash(Engine& e, const ProjCfg& cfg);
bool attachScripts(Engine& e, const ProjCfg& cfg, std::string& err);
void applyProjectSettings(Engine& e, const ProjCfg& cfg);

// frames <= 0 表示一直跑到关窗口
int runProject(const ProjCfg& cfg, int frames, bool headless);
int runSingle(const std::string& scriptPath, int frames, bool headless);

#endif
