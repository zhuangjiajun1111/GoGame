# 移植到 ESP32 的路线图

引擎从第一天就按“主机可以换掉”来写：**渲染、脚本、VM 全是纯 C++11，不依赖任何系统 API**，
所有和操作系统打交道的地方都收在一个很窄的接口里 —— `engine/src/ggs_hal.h`。
移植的本质就是：**用 ESP32 的实现替换 `hal_win32.cpp`**，其余文件一行都不用改。

---

## 1. 已经可以原样复用的部分

| 文件 | 作用 | 移植难度 |
| --- | --- | --- |
| `ggs_lexer.*` `ggs_parser.*` `ggs_ast*.h` | 词法、语法、语法树 | 原样用 |
| `ggs_compiler.cpp` | AST → 字节码 | 原样用（也可以完全不编进来，见 §4） |
| `ggs_vm.*` `ggs_value.h` | 栈式虚拟机、协程任务 | 原样用（注意堆内存） |
| `ggs_gfx.*` | 软件光栅化：点/线/矩形/圆/三角形/图片缩放旋转 | 原样用（只写内存） |
| `ggs_image.cpp` | PNG/BMP/TGA 解码，inflate | 原样用 |
| `ggs_engine.*` | 节点树、物理、场景文件、相机、粒子、补间、音频混音 | 原样用 |
| `ggs_collision.*` | 碰撞数学（SAT / 最近点 / 射线），无平台依赖 | 原样用 |
| `ggs_native.cpp` | 204 个内置函数 | 原样用 |
| `ggs_project.*` | **项目装载 + 启动动画 + 主循环**（平台无关，Android 版也在用） | 原样用 ★ |
| `main.cpp` | Windows 专属（GDI、PE 补丁、导出） | 不要编进来，自己写 `app_main` |

依赖只有 `<vector> <map> <string> <cmath> <cstdio>` 这些标准库，没有 STL 之外的库。

`ggs_project.cpp` 是 3.0 抽出来的关键一层：它把「包解析 → 读 project.json → 编译/装载字节码 →
挂脚本 → 启动动画 → 主循环」全做完了，**只要求平台提供 `ggs_hal.h` 和 5 个文件函数**。
Android 运行器就是只实现了这一层，`.ggp` 方案落地时 ESP32 也照抄这个结构。

---

## 2. 需要实现的 HAL（替换 `hal_win32.cpp`）

`ggs_hal.h` 一共 18 个函数 + 1 个输入结构体：

```cpp
// 生命周期
bool halInit(int w, int h, const char* title);
void halShutdown();

// 每帧
bool halPump();                  // 读输入 + 处理事件；返回 false = 用户要退出
void halPresent(Framebuffer& fb);
double halNow();                 // 秒，高精度
void halSleepMs(int ms);
void halSetTitle(const char* t);
void halSetFullscreen(bool on);

// 键盘
int halKeyFromName(const char* name);   // "space" -> 键码，0 表示无效
const char* halKeyName(int code);
HalInput& halInput();                   // keyDown/Pressed/Released、鼠标、wheel、quit

// 音频（引擎已经把 4 个缓冲混好，HAL 只负责喂给硬件）
bool halAudioStart(int rate, int ch, void (*fill)(short*, int, void*), void* ud);
void halAudioStop();
void halAudioSetVolume(double v);
void halAudioLock();
void halAudioUnlock();

// 文字（引擎不管字体，交给平台画）
void halDrawTextImpl(Framebuffer& fb, double x, double y, const std::string& utf8,
                     double size, uint32_t color, double alpha, bool bold);
double halMeasureTextImpl(const std::string& utf8, double size, bool bold);

// 存档路径：save()/load() 写哪儿（桌面 = 当前目录，Android = internalDataPath）
std::string halUserPath(const std::string& name);

// 无窗口模式（自动化测试/截图用）
void halSetHeadless(bool on);
bool halIsHeadless();
```

另外 `ggs_project.h` 要求平台提供 5 个文件函数（用 `.ggp` 方案时只有前两个会被真正调用）：

```cpp
bool readDiskFile(const std::string& path, std::string& out);
bool writeDiskFile(const std::string& path, const std::string& data);
bool fileExists(const std::string& path);
bool dirExists(const std::string& path);
void ggReportError(const std::string& msg);
```

### ESP32 上的对应实现建议

| HAL | ESP32 实现思路 |
| --- | --- |
| `halInit` | 初始化 LCD（SPI/I80/RGB）、触摸、按键；创建 FreeRTOS 任务 |
| `halPump` | 读按键/触摸 → 填 `HalInput`；`vTaskDelay` 控制帧率 |
| `halPresent` | 把 `Framebuffer` 的 ARGB 转成 RGB565，整屏或分块刷到 LCD（DMA） |
| `halNow` | `esp_timer_get_time() / 1e6` |
| `halSleepMs` | `vTaskDelay(pdMS_TO_TICKS(ms))` |
| 音频 | I2S + 一个播放任务，从环形缓冲取数据；`fill` 回调由引擎提供 |
| `halDrawTextImpl` | 用现成的点阵/矢量字库（如 `esp_lcd` + LVGL 字体），把字形位图混合进 `Framebuffer`；中文按 UTF-8 逐字取模 |
| `halKeyFromName` | 把 `"left"` `"space"` 等映射到自己的按键枚举 |

`Framebuffer` 就是一块 `uint32_t*`（0xAARRGGBB）加宽高，直接改内存，所以刷屏可以完全自己控制。

---

## 3. 内存与性能的现实约束

| 项目 | 数值 | 说明 |
| --- | --- | --- |
| 800×600 帧缓冲 | 1.9 MB | ESP32 内部 RAM 放不下，必须用 PSRAM（ESP32-S3 常见 8 MB） |
| 320×240 帧缓冲 | 307 KB | S3 的 PSRAM 或大 RAM 型号可放 |
| 240×135 帧缓冲 | 130 KB | 小屏 / 低内存首选 |
| VM 每帧预算 | 可配置 | `vm.runFrame()` 内部有指令条数上限，超了就留到下一帧 |

实用建议：

1. **先降分辨率**：`createWindow(240, 160, "小游戏")` 这类尺寸在 S3 + ILI9341 上比较流畅；
2. 图片尽量小、少透明、少旋转（旋转走的是逐像素采样）；
3. 音频用 22050 Hz 单声道，能显著降低 I2S 压力；
4. 中文字体只打包用到的字（点阵字库按 GB2312 或按需子集）；
5. 关掉 `setFPS(60)`，30 帧对多数小游戏足够。

---

## 4. 移植步骤（建议顺序）

1. **先跑通无显示版本**：新建 ESP-IDF 组件，把 `ggs_*` 源码加进去，实现一个“假 HAL”
   （`halPresent` 空实现、`halNow` 用 esp_timer），用 `--headless` 的等价逻辑跑 100 帧，
   看串口有没有报错。这一步验证 VM 和脚本没问题。
2. **接 LCD**：实现 `halInit/halPresent`，先画纯色/矩形，确认颜色字节序（ARGB→RGB565 的 R/B 顺序最容易搞反）。
3. **接按键**：实现 `halPump` + `halKeyFromName`，跑 `automove` 示例。
4. **接文字**：实现 `halDrawTextImpl`，先只画 ASCII，再加中文。
5. **接音频**：I2S 输出，先放一个音效，再放背景音乐（引擎会自动循环和混音）。
6. **打包资源：直接用 `.ggp`（推荐）**。桌面导出一个小数据文件，ESP32 上把它整个读进内存就行：

```cpp
// 烧到 flash 分区 / LittleFS 里的 game.ggp，读出来 -> 引擎自己解析
std::string blob;
if (!readDiskFile("/spiffs/game.ggp", blob)) { /* 没烧进去 */ }
std::string err;
if (!loadBundleFromBytes(blob, err)) {
    printf("包解析失败：%s\n", err.c_str());
    return;
}
ProjCfg cfg;
if (!loadProjectCfg("", cfg, err)) { ... }   // 目录传空 = 只靠内存里的包
runProject(cfg, 0, false);                   // 0 = 一直跑
```

好处：**不需要 LittleFS、不需要源码、不需要编译器**。
`.ggp` 里已经是 `.ggb` 字节码 + 素材，解析格式见 §7；
桌面上用 `ggplayer --headless 120 game.ggp` 就能验证「嵌入式那条路径」跑不跑得通。

如果坚持用目录方案（开发期更方便），则让 `ggsFileReader` 指向文件系统：

```cpp
// 引擎通过这个钩子读文件，主机版读磁盘，ESP32 版读 LittleFS
bool fsRead(const char* name, std::string& out) {
    FILE* f = fopen((std::string("/spiffs/") + name).c_str(), "rb");
    if (!f) return false;
    // ... 读进 out ...
    fclose(f);
    return true;
}

ggsFileReader = fsRead;   // 在 app_main 里挂上
```

7. **可选的字节码预编译**：主机上用 `--compile main.ggs main.ggb` 生成字节码，
   ESP32 上 `chunkLoad()` 直接读，省掉词法/语法/编译的 RAM 和时间。
   桌面版和 ESP32 版共用同一套字节码格式（含版本号校验）。
   `.ggp` 导出时已经自动做了这一步。

---

## 5. 已知需要留意的点

- `ggs_value.h` 里的 `Value` 是 32/64 位混合结构，`sizeof(Value)` 在 32 位与 64 位下不同，
  **字节码里不含 Value 的二进制布局**，所以两端可以不一样，但 `chunkSave/chunkLoad` 的格式要保持一致；
- 虚拟机用 `std::vector` 做栈，任务切换不涉及真实线程，**无线程安全问题**（音频回调除外，那里有 `halAudioLock`）；
- 引擎的 `frame()` 已经把逻辑和绘制分开，`halPresent` 可以在另一个任务里做 DMA 刷屏，
  但 `Framebuffer` 需要双缓冲时自己再开一块（内存换流畅度）；
- 桌面版的 `hal_win32.cpp` 里有 GDI 字体缓存和 `waveOut` 混音，这两块是**平台专属**，ESP32 上不要照搬。

---

## 6. 一个最小的 ESP32 HAL 骨架

```cpp
#include "ggs_hal.h"
#include "ggs_project.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static HalInput gIn;
static bool gHeadless = false;
static int64_t gStart = 0;

bool halInit(int w, int h, const char* title) {
    gStart = esp_timer_get_time();
    lcd_init(w, h);              // 自己的 LCD 初始化
    keys_init();                 // 按键 / 触摸
    return true;
}

bool halPump() {
    // 自己把按键/触摸读进全局 HalInput（keyDown / keyPressed / mouseX ...）
    keys_update(gIn);
    vTaskDelay(pdMS_TO_TICKS(1));
    return !gIn.quit;
}

void halPresent(Framebuffer& fb) {
    // fb.px 是 std::vector<uint32_t>（0xAARRGGBB），转 RGB565 后刷屏
    lcd_blit_rgb565(fb.px.data(), fb.w, fb.h);
}

double halNow() { return (esp_timer_get_time() - gStart) / 1e6; }
void halSleepMs(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
void halSetTitle(const char*) {}
void halSetFullscreen(bool) {}
HalInput& halInput() { return gIn; }
void halSetHeadless(bool on) { gHeadless = on; }
bool halIsHeadless() { return gHeadless; }
std::string halUserPath(const std::string& name) { return "/spiffs/" + name; }

// ---- ggs_project 要求的 5 个文件函数 ----
bool readDiskFile(const std::string& p, std::string& out) { return fsRead(p.c_str(), out); }
bool writeDiskFile(const std::string& p, const std::string& d) { /* fsWrite */ return true; }
bool fileExists(const std::string& p) { return fsExists(p.c_str()); }
bool dirExists(const std::string&) { return false; }
void ggReportError(const std::string& m) { printf("[运行错误] %s\n", m.c_str()); }

// ---- 启动：烧在 flash 里的一个 .ggp 就是整个游戏 ----
extern "C" void app_main() {
    std::string blob;
    if (!readDiskFile("/spiffs/game.ggp", blob)) {
        printf("找不到 game.ggp（用编辑器「导出 → 项目包 .ggp」生成）\n");
        return;
    }
    std::string err;
    if (!loadBundleFromBytes(blob, err)) { printf("包坏了：%s\n", err.c_str()); return; }
    ProjCfg cfg;
    if (!loadProjectCfg("", cfg, err)) { printf("清单有问题：%s\n", err.c_str()); return; }
    runProject(cfg, 0, false);
}
```

其余的（音频、文字、键名映射）按上一节的建议补上即可。

---

## 7. `.ggp` 格式（写解析器就照这个）

```
偏移 0  "GGSPK2"        6 字节 magic
+6      flags           4 字节   bit0 = 条目已加密
+10     count           4 字节   条目数
之后重复 count 次：
        nameLen         4 字节
        name            nameLen 字节
        dataLen         4 字节
        nonce           4 字节   RC4 的 IV
        crc             4 字节   明文 CRC32
        data            dataLen 字节（加密时先 RC4 解）
```

加密是 RC4 变体：密钥固定 32 字节（`ggs_project.cpp` 里的 `GGS_KEY`），
每条用 `nonce` 当 IV 起手，解出来的明文用 CRC32 校验。

条目里 `project.json` 是清单，`*.ggb` 是字节码，其余是素材。
如果自己写解析器，最省事的做法是**照抄 `ggs_project.cpp` 的 `parsePack()`**——
它只用 `std::string` 和偏移量，没有平台依赖。

> 结论：**引擎核心不需要改**。移植工作量集中在 LCD 刷屏、字体、音频这三件事上，
> 都是常见的 ESP32 外设编程，不需要理解脚本语言和虚拟机。
