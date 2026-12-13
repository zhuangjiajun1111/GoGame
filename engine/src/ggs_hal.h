// 平台抽象层（HAL）：窗口、输入、音频、文字、时间
// 移植到新平台只需实现本文件的函数（例如 ESP32 -> LCD + I2S）
#ifndef GGS_HAL_H
#define GGS_HAL_H

#include "ggs_gfx.h"

struct HalInput {
    bool keyDown[256];
    bool keyPressed[256];
    bool keyReleased[256];
    int mouseX;
    int mouseY;
    int mouseDown[3];
    int mousePressed[3];
    int mouseReleased[3];
    double wheel;
    bool quit;
    bool focus;
    HalInput() {
        memset(keyDown, 0, sizeof(keyDown));
        memset(keyPressed, 0, sizeof(keyPressed));
        memset(keyReleased, 0, sizeof(keyReleased));
        memset(mouseDown, 0, sizeof(mouseDown));
        memset(mousePressed, 0, sizeof(mousePressed));
        memset(mouseReleased, 0, sizeof(mouseReleased));
        mouseX = mouseY = 0; wheel = 0; quit = false; focus = true;
    }
};

bool halInit(int w, int h, const char* title);
void halShutdown();
bool halPump();                       // 处理事件；返回 false 表示窗口被关闭
void halPresent(Framebuffer& fb);
double halNow();                      // 高精度秒
void halSleepMs(int ms);
void halSetTitle(const char* t);
void halSetFullscreen(bool on);
int halKeyFromName(const char* name); // 名字 -> 键码（0 表示无效）
const char* halKeyName(int code);
// 音频
bool halAudioStart(int rate, int channels, void (*fill)(short* buf, int frames, void* ud), void* ud);
void halAudioStop();
void halAudioSetVolume(double v);
// 文字（UTF-8）
void halDrawTextImpl(Framebuffer& fb, double x, double y, const std::string& utf8, double size, uint32_t color, double alpha, bool bold);
double halMeasureTextImpl(const std::string& utf8, double size, bool bold);
// 音频线程锁
void halAudioLock();
void halAudioUnlock();
HalInput& halInput();
// 存档路径：把脚本里的逻辑文件名（"ggsave.txt"）换成真实可写路径。
// 桌面平台直接返回原名；Android 返回 internalDataPath 下的绝对路径（cwd 不可写）。
std::string halUserPath(const std::string& name);
// 设置：无窗口（自动化测试/服务器）
void halSetHeadless(bool on);
bool halIsHeadless();

#endif
