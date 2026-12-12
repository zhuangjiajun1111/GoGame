#include "ggs_collision.h"
#include <cmath>
#include <algorithm>

static const double GGS_PI = 3.14159265358979323846;
static inline double deg2rad(double d) { return d * GGS_PI / 180.0; }
static inline double clampdd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }

ShapeXf shapeWorld(const Shape& s, double nx, double ny, double nangDeg, double nsx, double nsy) {
    if (nsx <= 0) nsx = 1.0;
    if (nsy <= 0) nsy = 1.0;
    ShapeXf o;
    o.kind = s.kind;
    double na = deg2rad(nangDeg);
    // 偏移先按节点缩放，再按节点角度旋转
    double ox = s.ox * nsx, oy = s.oy * nsy;
    double ca = std::cos(na), sa = std::sin(na);
    o.cx = nx + ox * ca - oy * sa;
    o.cy = ny + ox * sa + oy * ca;
    o.ang = na + deg2rad(s.angle);
    if (s.kind == SHAPE_CIRCLE) {
        // 圆取两轴缩放的较小者，避免非均匀缩放后圆心偏移过界
        o.r = s.r * (std::fabs(nsx) < std::fabs(nsy) ? std::fabs(nsx) : std::fabs(nsy));
        o.hw = o.hh = o.r;
    } else {
        o.hw = s.w * 0.5 * std::fabs(nsx);
        o.hh = s.h * 0.5 * std::fabs(nsy);
        o.r = 0;
    }
    if (o.hw < 0) o.hw = 0;
    if (o.hh < 0) o.hh = 0;
    return o;
}

static void obbAxes(const ShapeXf& s, double ax[2][2]) {
    double c = std::cos(s.ang), sn = std::sin(s.ang);
    ax[0][0] = c;  ax[0][1] = sn;   // 本地 X 轴
    ax[1][0] = -sn; ax[1][1] = c;   // 本地 Y 轴
}

// OBB 在方向 n 上的投影半径
static double obbRadius(const ShapeXf& s, double nx, double ny) {
    double ax[2][2];
    obbAxes(s, ax);
    return s.hw * std::fabs(ax[0][0] * nx + ax[0][1] * ny) +
           s.hh * std::fabs(ax[1][0] * nx + ax[1][1] * ny);
}

// circle vs OBB：把圆心换到 OBB 局部坐标，找最近点
static bool circleObb(const ShapeXf& c, const ShapeXf& b, double& nx, double& ny, double& depth,
                      int& dirSign) {
    double dx = c.cx - b.cx, dy = c.cy - b.cy;
    double ca = std::cos(-b.ang), sa = std::sin(-b.ang);
    double lx = dx * ca - dy * sa;         // 局部坐标
    double ly = dx * sa + dy * ca;
    double qx = clampdd(lx, -b.hw, b.hw);
    double qy = clampdd(ly, -b.hh, b.hh);
    double vx = lx - qx, vy = ly - qy;
    double d2 = vx * vx + vy * vy;

    double lnx, lny, pen;
    if (d2 > 1e-9) {
        double d = std::sqrt(d2);
        if (d >= c.r) return false;
        pen = c.r - d;
        lnx = vx / d; lny = vy / d;
    } else {
        // 圆心在盒子里：沿最浅的一侧推出去
        double px = b.hw - std::fabs(lx);
        double py = b.hh - std::fabs(ly);
        if (px < py) {
            pen = px + c.r;
            lnx = lx >= 0 ? 1 : -1; lny = 0;
        } else {
            pen = py + c.r;
            lnx = 0; lny = ly >= 0 ? 1 : -1;
        }
    }
    // 局部法线转回世界
    double ca2 = std::cos(b.ang), sa2 = std::sin(b.ang);
    nx = lnx * ca2 - lny * sa2;
    ny = lnx * sa2 + lny * ca2;
    depth = pen;
    dirSign = 1;   // 法线从 OBB 指向圆
    return true;
}

bool shapeOverlap(const ShapeXf& a, const ShapeXf& b, Hit& out) {
    out.hit = false;
    if (a.kind == SHAPE_CIRCLE && b.kind == SHAPE_CIRCLE) {
        double dx = b.cx - a.cx, dy = b.cy - a.cy;
        double d = std::sqrt(dx * dx + dy * dy);
        double rr = a.r + b.r;
        if (d >= rr) return false;
        if (d < 1e-9) { dx = 1; dy = 0; d = 1; }
        out.hit = true;
        out.nx = dx / d; out.ny = dy / d;
        out.depth = rr - d;
        return true;
    }
    if (a.kind == SHAPE_CIRCLE || b.kind == SHAPE_CIRCLE) {
        const bool aCircle = (a.kind == SHAPE_CIRCLE);
        const ShapeXf& c = aCircle ? a : b;   // 圆
        const ShapeXf& r = aCircle ? b : a;   // 矩形
        double nx, ny, depth;
        int unused = 0;
        if (!circleObb(c, r, nx, ny, depth, unused)) return false;
        // circleObb 的法线方向是「矩形 → 圆心」
        out.hit = true;
        out.depth = depth;
        if (aCircle) { out.nx = -nx; out.ny = -ny; }   // a 是圆：从 a 指向 b 要取反
        else { out.nx = nx; out.ny = ny; }             // a 是矩形：正好从 a 指向 b
        return true;
    }
    // OBB vs OBB：SAT
    double ax[2][2], bx[2][2];
    obbAxes(a, ax);
    obbAxes(b, bx);
    double dx = b.cx - a.cx, dy = b.cy - a.cy;
    double bestDepth = 1e30, bnx = 0, bny = 0;
    const double* axes[4] = { ax[0], ax[1], bx[0], bx[1] };
    for (int i = 0; i < 4; i++) {
        double nx = axes[i][0], ny = axes[i][1];
        double len = std::sqrt(nx * nx + ny * ny);
        if (len < 1e-9) continue;
        nx /= len; ny /= len;
        double ra = obbRadius(a, nx, ny);
        double rb = obbRadius(b, nx, ny);
        double d = dx * nx + dy * ny;
        double overlap = ra + rb - std::fabs(d);
        if (overlap <= 0) return false;          // 找到分离轴
        if (overlap < bestDepth) {
            bestDepth = overlap;
            // 法线统一朝「从 a 指向 b」
            if (d < 0) { bnx = -nx; bny = -ny; }
            else { bnx = nx; bny = ny; }
        }
    }
    out.hit = true;
    out.depth = bestDepth;
    out.nx = bnx; out.ny = bny;
    return true;
}

bool shapeContains(const ShapeXf& s, double x, double y) {
    if (s.kind == SHAPE_CIRCLE) {
        double dx = x - s.cx, dy = y - s.cy;
        return dx * dx + dy * dy <= s.r * s.r;
    }
    double dx = x - s.cx, dy = y - s.cy;
    double ca = std::cos(-s.ang), sa = std::sin(-s.ang);
    double lx = dx * ca - dy * sa;
    double ly = dx * sa + dy * ca;
    return std::fabs(lx) <= s.hw && std::fabs(ly) <= s.hh;
}

void shapeAABB(const ShapeXf& s, double& x0, double& y0, double& x1, double& y1) {
    if (s.kind == SHAPE_CIRCLE) {
        x0 = s.cx - s.r; y0 = s.cy - s.r;
        x1 = s.cx + s.r; y1 = s.cy + s.r;
        return;
    }
    double ax[2][2];
    obbAxes(s, ax);
    double ex = s.hw * std::fabs(ax[0][0]) + s.hh * std::fabs(ax[1][0]);
    double ey = s.hw * std::fabs(ax[0][1]) + s.hh * std::fabs(ax[1][1]);
    x0 = s.cx - ex; y0 = s.cy - ey;
    x1 = s.cx + ex; y1 = s.cy + ey;
}

bool rayShape(const ShapeXf& s, double x0, double y0, double x1, double y1,
              double& t, double& nx, double& ny) {
    double dx = x1 - x0, dy = y1 - y0;
    if (s.kind == SHAPE_CIRCLE) {
        // |o + t*d - c|^2 = r^2
        double fx = x0 - s.cx, fy = y0 - s.cy;
        double A = dx * dx + dy * dy;
        double B = 2 * (fx * dx + fy * dy);
        double C = fx * fx + fy * fy - s.r * s.r;
        if (A < 1e-12) return false;
        double disc = B * B - 4 * A * C;
        if (disc < 0) return false;
        double sq = std::sqrt(disc);
        double t0 = (-B - sq) / (2 * A);
        double t1 = (-B + sq) / (2 * A);
        double tt = -1;
        if (t0 >= 0 && t0 <= 1) tt = t0;
        else if (t1 >= 0 && t1 <= 1) tt = t1;
        if (tt < 0) {
            // 起点在圆内：从 0 开始算命中
            if (C <= 0) { tt = 0; } else return false;
        }
        double px = x0 + dx * tt, py = y0 + dy * tt;
        t = tt;
        double mx = px - s.cx, my = py - s.cy;
        double l = std::sqrt(mx * mx + my * my);
        if (l < 1e-9) { nx = -dx; ny = -dy; double d = std::sqrt(nx * nx + ny * ny); if (d > 0) { nx /= d; ny /= d; } }
        else { nx = mx / l; ny = my / l; }
        return true;
    }
    // OBB：转到局部坐标做 slab 测试
    double ca = std::cos(-s.ang), sa = std::sin(-s.ang);
    double lx0 = (x0 - s.cx) * ca - (y0 - s.cy) * sa;
    double ly0 = (x0 - s.cx) * sa + (y0 - s.cy) * ca;
    double ldx = dx * ca - dy * sa;
    double ldy = dx * sa + dy * ca;
    double tmin = 0, tmax = 1;
    double hnx = 0, hny = 0;
    // X 轴
    if (std::fabs(ldx) < 1e-12) {
        if (lx0 < -s.hw || lx0 > s.hw) return false;
    } else {
        double t1 = (-s.hw - lx0) / ldx;
        double t2 = (s.hw - lx0) / ldx;
        double n1 = -1, n2 = 1;
        if (t1 > t2) { std::swap(t1, t2); double tmp = n1; n1 = n2; n2 = tmp; }
        if (t1 > tmin) { tmin = t1; hnx = n1; hny = 0; }
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return false;
    }
    // Y 轴
    if (std::fabs(ldy) < 1e-12) {
        if (ly0 < -s.hh || ly0 > s.hh) return false;
    } else {
        double t1 = (-s.hh - ly0) / ldy;
        double t2 = (s.hh - ly0) / ldy;
        double n1 = -1, n2 = 1;
        if (t1 > t2) { std::swap(t1, t2); double tmp = n1; n1 = n2; n2 = tmp; }
        if (t1 > tmin) { tmin = t1; hnx = 0; hny = n1; }
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return false;
    }
    t = tmin;
    // 局部法线转回世界
    double c2 = std::cos(s.ang), s2 = std::sin(s.ang);
    nx = hnx * c2 - hny * s2;
    ny = hnx * s2 + hny * c2;
    return true;
}
