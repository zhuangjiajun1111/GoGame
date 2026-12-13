#include "ggs_gfx.h"
#include "ggs_hal.h"   // 平台层的文字实现（各平台只需实现 *Impl）
#include <cstring>

void fbInit(Framebuffer& fb, int w, int h) {
#ifdef GG32_MAX_FB_PIXELS
    // 内存受限平台（ESP32 等）：RGBA8888 帧缓冲 = w*h*4 字节，超出上限就等比缩小，
    // 避免 new 分配失败触发 abort。缩小后的画布由面板层（Blitter）缩放放大到屏幕。
    if (GG32_MAX_FB_PIXELS > 0) {
        long long pixels = (long long)w * (long long)h;
        if (pixels > GG32_MAX_FB_PIXELS) {
            double k = std::sqrt((double)GG32_MAX_FB_PIXELS / (double)pixels);
            int nw = (int)(w * k);
            int nh = (int)(h * k);
            if (nw < 1) nw = 1;
            if (nh < 1) nh = 1;
            nw &= ~1;   // 对齐到偶数，规避某些面板对奇数的限制
            nh &= ~1;
            if (nw < 1) nw = 1;
            if (nh < 1) nh = 1;
            w = nw;
            h = nh;
        }
    }
#endif
    fb.w = w; fb.h = h;
    fb.px.assign((size_t)w * h, 0xFF000000);
}

void fbClear(Framebuffer& fb, uint32_t c) {
    for (size_t i = 0; i < fb.px.size(); i++) fb.px[i] = c;
}

void fbPixel(Framebuffer& fb, int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= fb.w || y >= fb.h) return;
    fb.px[(size_t)y * fb.w + x] = c;
}

void fbBlend(Framebuffer& fb, int x, int y, uint32_t c, double alpha) {
    if (x < 0 || y < 0 || x >= fb.w || y >= fb.h) return;
    int a = (int)(colA(c) * alpha);
    if (a <= 0) return;
    if (a >= 255) { fb.px[(size_t)y * fb.w + x] = c; return; }
    uint32_t* p = &fb.px[(size_t)y * fb.w + x];
    uint32_t d = *p;
    int dr = colR(d), dg = colG(d), db = colB(d);
    int r = colR(c), g = colG(c), b = colB(c);
    int nr = (r * a + dr * (255 - a)) / 255;
    int ng = (g * a + dg * (255 - a)) / 255;
    int nb = (b * a + db * (255 - a)) / 255;
    *p = rgba(nr, ng, nb, 255);
}

void fbFillRect(Framebuffer& fb, double x, double y, double w, double h, uint32_t c, double alpha) {
    int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    int x1 = (int)std::ceil(x + w), y1 = (int)std::ceil(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb.w) x1 = fb.w;
    if (y1 > fb.h) y1 = fb.h;
    int a = (int)(colA(c) * alpha);
    if (a <= 0) return;
    if (a >= 255) {
        uint32_t cc = c | 0xFF000000u;
        for (int yy = y0; yy < y1; yy++) {
            uint32_t* row = &fb.px[(size_t)yy * fb.w];
            for (int xx = x0; xx < x1; xx++) row[xx] = cc;
        }
        return;
    }
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) fbBlend(fb, xx, yy, c, alpha);
}

void fbRect(Framebuffer& fb, double x, double y, double w, double h, uint32_t c, double thick, double alpha) {
    if (thick < 1) thick = 1;
    fbFillRect(fb, x, y, w, thick, c, alpha);
    fbFillRect(fb, x, y + h - thick, w, thick, c, alpha);
    fbFillRect(fb, x, y, thick, h, c, alpha);
    fbFillRect(fb, x + w - thick, y, thick, h, c, alpha);
}

void fbLine(Framebuffer& fb, double x0, double y0, double x1, double y1, uint32_t c, double thick, double alpha) {
    double dx = x1 - x0, dy = y1 - y0;
    double len = std::sqrt(dx * dx + dy * dy);
    int steps = (int)(len * 2) + 1;
    if (steps > 20000) steps = 20000;
    if (thick <= 1.2) {
        for (int i = 0; i <= steps; i++) {
            double t = (double)i / steps;
            fbBlend(fb, (int)(x0 + dx * t), (int)(y0 + dy * t), c, alpha);
        }
    } else {
        double r = thick / 2;
        int rint = (int)std::ceil(r);
        for (int i = 0; i <= steps; i++) {
            double t = (double)i / steps;
            double px = x0 + dx * t, py = y0 + dy * t;
            for (int oy = -rint; oy <= rint; oy++)
                for (int ox = -rint; ox <= rint; ox++)
                    if (ox * ox + oy * oy <= r * r) fbBlend(fb, (int)px + ox, (int)py + oy, c, alpha);
        }
    }
}

void fbFillCircle(Framebuffer& fb, double cx, double cy, double r, uint32_t c, double alpha) {
    if (r <= 0) return;
    int y0 = (int)std::floor(cy - r), y1 = (int)std::ceil(cy + r);
    int x0 = (int)std::floor(cx - r), x1 = (int)std::ceil(cx + r);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= fb.w) x1 = fb.w - 1;
    if (y1 >= fb.h) y1 = fb.h - 1;
    double r2 = r * r;
    for (int yy = y0; yy <= y1; yy++) {
        double dy = yy + 0.5 - cy;
        double span = r2 - dy * dy;
        if (span < 0) continue;
        double sx = std::sqrt(span);
        int ax = (int)std::floor(cx - sx), bx = (int)std::ceil(cx + sx);
        if (ax < x0) ax = x0;
        if (bx > x1) bx = x1;
        for (int xx = ax; xx <= bx; xx++) fbBlend(fb, xx, yy, c, alpha);
    }
}

void fbCircle(Framebuffer& fb, double cx, double cy, double r, uint32_t c, double thick, double alpha) {
    if (r <= 0) return;
    int steps = (int)(r * 8) + 12;
    double px = cx + r, py = cy;
    for (int i = 1; i <= steps; i++) {
        double a = 6.28318530718 * i / steps;
        double x = cx + std::cos(a) * r, y = cy + std::sin(a) * r;
        fbLine(fb, px, py, x, y, c, thick, alpha);
        px = x; py = y;
    }
}

void fbFillEllipse(Framebuffer& fb, double cx, double cy, double rx, double ry, uint32_t c, double alpha) {
    if (rx <= 0 || ry <= 0) return;
    int y0 = (int)std::floor(cy - ry), y1 = (int)std::ceil(cy + ry);
    if (y0 < 0) y0 = 0;
    if (y1 >= fb.h) y1 = fb.h - 1;
    for (int yy = y0; yy <= y1; yy++) {
        double dy = (yy + 0.5 - cy) / ry;
        double s = 1 - dy * dy;
        if (s < 0) continue;
        double sx = rx * std::sqrt(s);
        int ax = (int)std::floor(cx - sx), bx = (int)std::ceil(cx + sx);
        if (ax < 0) ax = 0;
        if (bx >= fb.w) bx = fb.w - 1;
        for (int xx = ax; xx <= bx; xx++) fbBlend(fb, xx, yy, c, alpha);
    }
}

void fbTriangle(Framebuffer& fb, double x0, double y0, double x1, double y1, double x2, double y2, uint32_t c, double alpha) {
    int minY = (int)std::floor(std::min(y0, std::min(y1, y2)));
    int maxY = (int)std::ceil(std::max(y0, std::max(y1, y2)));
    if (minY < 0) minY = 0;
    if (maxY >= fb.h) maxY = fb.h - 1;
    for (int yy = minY; yy <= maxY; yy++) {
        double py = yy + 0.5;
        double xs[3]; int n = 0;
        double vx[3] = {x0, x1, x2}, vy[3] = {y0, y1, y2};
        for (int i = 0; i < 3; i++) {
            int j = (i + 1) % 3;
            if ((vy[i] <= py && vy[j] > py) || (vy[j] <= py && vy[i] > py)) {
                double t = (py - vy[i]) / (vy[j] - vy[i]);
                xs[n++] = vx[i] + (vx[j] - vx[i]) * t;
            }
        }
        if (n < 2) continue;
        double a0 = std::min(xs[0], xs[1]), a1 = std::max(xs[0], xs[1]);
        int ax = (int)std::floor(a0), bx = (int)std::ceil(a1);
        if (ax < 0) ax = 0;
        if (bx >= fb.w) bx = fb.w - 1;
        for (int xx = ax; xx <= bx; xx++) fbBlend(fb, xx, yy, c, alpha);
    }
}

void fbDrawImage(Framebuffer& fb, const Image& img,
                 double x, double y, double sx, double sy,
                 double angleDeg, double alpha,
                 bool flipX, bool flipY,
                 int tintR, int tintG, int tintB, double tintAmt) {
    if (img.w <= 0 || img.h <= 0 || alpha <= 0) return;
    double dw = img.w * sx, dh = img.h * sy;
    if (dw == 0 || dh == 0) return;
    double cx = x + dw / 2, cy = y + dh / 2;
    double rad = angleDeg * 3.14159265358979 / 180.0;
    double cs = std::cos(rad), sn = std::sin(rad);

    double ex = 0, ey = 0;
    if (angleDeg != 0) {
        ex = std::fabs(dw * cs) + std::fabs(dh * sn);
        ey = std::fabs(dw * sn) + std::fabs(dh * cs);
    } else { ex = dw; ey = dh; }
    int x0 = (int)std::floor(std::min(x, cx - ex / 2));
    int y0 = (int)std::floor(std::min(y, cy - ey / 2));
    int x1 = (int)std::ceil(std::max(x + dw, cx + ex / 2));
    int y1 = (int)std::ceil(std::max(y + dh, cy + ey / 2));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb.w) x1 = fb.w;
    if (y1 > fb.h) y1 = fb.h;

    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            double u, v;
            double lx = px + 0.5 - cx, ly = py + 0.5 - cy;
            if (angleDeg != 0) {
                u = lx * cs + ly * sn;
                v = -lx * sn + ly * cs;
            } else { u = lx; v = ly; }
            u += dw / 2; v += dh / 2;
            if (u < 0 || v < 0 || u >= dw || v >= dh) continue;
            int tx = (int)(u / sx);
            int ty = (int)(v / sy);
            if (flipX) tx = img.w - 1 - tx;
            if (flipY) ty = img.h - 1 - ty;
            if (tx < 0 || ty < 0 || tx >= img.w || ty >= img.h) continue;
            uint32_t c = img.px[(size_t)ty * img.w + tx];
            int a = colA(c);
            if (a == 0) continue;
            int r = colR(c), g = colG(c), b = colB(c);
            if (tintAmt > 0) {
                r = (int)(r * (1 - tintAmt) + tintR * tintAmt);
                g = (int)(g * (1 - tintAmt) + tintG * tintAmt);
                b = (int)(b * (1 - tintAmt) + tintB * tintAmt);
            }
            if (alpha < 1.0) a = (int)(a * alpha);
            if (a >= 255) fb.px[(size_t)py * fb.w + px] = rgba(r, g, b, 255);
            else fbBlend(fb, px, py, rgba(r, g, b, a), 1.0);
        }
    }
}

void fbDrawImageSub(Framebuffer& fb, const Image& img,
                    int srcX, int srcY, int srcW, int srcH,
                    double x, double y, double w, double h,
                    double alpha, bool flipX) {
    if (srcW <= 0 || srcH <= 0 || w <= 0 || h <= 0) return;
    int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    int x1 = (int)std::ceil(x + w), y1 = (int)std::ceil(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb.w) x1 = fb.w;
    if (y1 > fb.h) y1 = fb.h;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            double u = (px + 0.5 - x) / w;
            double v = (py + 0.5 - y) / h;
            if (u < 0 || v < 0 || u >= 1 || v >= 1) continue;
            int tx = srcX + (int)(u * srcW);
            int ty = srcY + (int)(v * srcH);
            if (flipX) tx = srcX + srcW - 1 - (tx - srcX);
            if (tx < 0 || ty < 0 || tx >= img.w || ty >= img.h) continue;
            uint32_t c = img.px[(size_t)ty * img.w + tx];
            int a = colA(c);
            if (a == 0) continue;
            if (alpha < 1.0) a = (int)(a * alpha);
            fbBlend(fb, px, py, rgba(colR(c), colG(c), colB(c), a), 1.0);
        }
    }
}

// ---------------------------------------------------------------- 文字接口
// gfx 对外只暴露 halDrawText/halMeasureText，
// 真正的字形光栅化由各平台实现 *Impl（Win32 用 GDI，Android 用 stb_truetype）
void halDrawText(Framebuffer& fb, double x, double y, const std::string& utf8,
                 double size, uint32_t color, double alpha, bool bold) {
    halDrawTextImpl(fb, x, y, utf8, size, color, alpha, bold);
}

double halMeasureText(const std::string& utf8, double size, bool bold) {
    return halMeasureTextImpl(utf8, size, bold);
}
