// GoGameScript 图形层：纯软件光栅化，输出 32 位 ARGB 帧缓冲
// 与平台无关，ESP32 只需把 fb.px 交给 LCD 驱动
#ifndef GGS_GFX_H
#define GGS_GFX_H

#include "ggs_value.h"

struct Image {
    int w, h;
    std::vector<uint32_t> px;   // 0xAARRGGBB
    std::string path;
    Image() : w(0), h(0) {}
};

struct Framebuffer {
    int w, h;
    std::vector<uint32_t> px;
    Framebuffer() : w(0), h(0) {}
};

inline uint32_t rgba(int r, int g, int b, int a = 255) {
    return ((uint32_t)(a & 255) << 24) | ((uint32_t)(r & 255) << 16) | ((uint32_t)(g & 255) << 8) | (uint32_t)(b & 255);
}
inline int colA(uint32_t c) { return (int)((c >> 24) & 255); }
inline int colR(uint32_t c) { return (int)((c >> 16) & 255); }
inline int colG(uint32_t c) { return (int)((c >> 8) & 255); }
inline int colB(uint32_t c) { return (int)(c & 255); }

void fbInit(Framebuffer& fb, int w, int h);
void fbClear(Framebuffer& fb, uint32_t c);
void fbPixel(Framebuffer& fb, int x, int y, uint32_t c);
void fbBlend(Framebuffer& fb, int x, int y, uint32_t c, double alpha);
void fbFillRect(Framebuffer& fb, double x, double y, double w, double h, uint32_t c, double alpha = 1.0);
void fbRect(Framebuffer& fb, double x, double y, double w, double h, uint32_t c, double thick = 1.0, double alpha = 1.0);
void fbLine(Framebuffer& fb, double x0, double y0, double x1, double y1, uint32_t c, double thick = 1.0, double alpha = 1.0);
void fbFillCircle(Framebuffer& fb, double cx, double cy, double r, uint32_t c, double alpha = 1.0);
void fbCircle(Framebuffer& fb, double cx, double cy, double r, uint32_t c, double thick = 1.0, double alpha = 1.0);
void fbFillEllipse(Framebuffer& fb, double cx, double cy, double rx, double ry, uint32_t c, double alpha = 1.0);
void fbTriangle(Framebuffer& fb, double x0, double y0, double x1, double y1, double x2, double y2, uint32_t c, double alpha = 1.0);

// 绘制图片（支持缩放 / 旋转 / 翻转 / 透明度）
void fbDrawImage(Framebuffer& fb, const Image& img,
                 double x, double y,
                 double sx, double sy,
                 double angleDeg, double alpha,
                 bool flipX, bool flipY,
                 int tintR, int tintG, int tintB, double tintAmt);
void fbDrawImageSub(Framebuffer& fb, const Image& img,
                    int srcX, int srcY, int srcW, int srcH,
                    double x, double y, double w, double h,
                    double alpha, bool flipX);

// 图片加载（PNG / BMP / TGA）
// 文件读取钩子：由引擎注入（支持从打包文件里读资源）
extern bool (*ggsFileReader)(const std::string& path, std::string& out);
Image* ggsLoadImageFile(const std::string& path);
bool ggsPngDecode(const unsigned char* data, size_t n, Image& out);
bool ggsPngEncodeFile(const std::string& path, const Framebuffer& fb);

// 文字（具体实现由 HAL 提供；没有文字能力的平台会退化为方块）
void halDrawText(Framebuffer& fb, double x, double y, const std::string& utf8,
                 double size, uint32_t color, double alpha, bool bold);
double halMeasureText(const std::string& utf8, double size, bool bold);

#endif
