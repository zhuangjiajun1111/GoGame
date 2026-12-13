// GoGameScript 碰撞系统：形状 / 检测 / 射线
//
// 设计参考 Godot 的 CollisionShape2D：
//   * 一个节点可以挂任意多个形状（碰撞箱），每个形状有自己的名字和开关；
//   * 形状有 layer / mask 两层掩码（位与），和 Godot 的 collision_layer / mask 同义；
//   * 检测结果带「是哪个形状撞了哪个形状」，不是只回答两个节点相撞。
//
// 形状只有两种，但够用且好理解：
//   SHAPE_RECT   —— 可以旋转的矩形（OBB）
//   SHAPE_CIRCLE —— 圆
// 两者之间的检测用 SAT（分离轴）+ 最近点，能给出穿透深度和分离法线。
#ifndef GGS_COLLISION_H
#define GGS_COLLISION_H

#include <string>
#include <vector>

enum ShapeKind {
    SHAPE_RECT = 0,
    SHAPE_CIRCLE = 1
};

// 挂在节点上的碰撞箱
struct Shape {
    int id;              // 全局唯一 id（1 起）
    int node;            // 所属节点 id（真正参与物理的那个）
    int shapeNode;       // 用「shape 节点」建的箱子，记下那个节点 id；0 = 传统写法
    std::string name;    // 名字，回调里用它区分是哪个箱（"body" / "head" / "sword"）
    ShapeKind kind;
    double ox, oy;       // 中心相对节点原点的偏移（会跟着节点角度一起转）
    double w, h;         // RECT：全宽 / 全高
    double r;            // CIRCLE：半径
    double angle;        // 自身额外旋转（度），叠加节点角度
    bool enabled;        // 关掉就不参与任何检测
    bool solid;          // true = 参与物理阻挡；false = 只触发事件
    bool trigger;        // 只报告事件，不推开（Godot 的 Area2D 语义）
    int layer;           // 自己属于哪些层
    int mask;            // 想检测哪些层

    Shape()
        : id(0), node(0), shapeNode(0), kind(SHAPE_RECT), ox(0), oy(0), w(32), h(32), r(16), angle(0),
          enabled(true), solid(true), trigger(false), layer(1), mask(0x7FFFFFFF) {}
};

// 形状在世界空间里的朝向（检测时临时算出来，不存）
struct ShapeXf {
    ShapeKind kind;
    double cx, cy;     // 中心
    double hw, hh;     // 半宽 / 半高
    double r;
    double ang;        // 弧度
    ShapeXf() : kind(SHAPE_RECT), cx(0), cy(0), hw(16), hh(16), r(16), ang(0) {}
};

// 一次相交的结果
struct Hit {
    bool hit;
    int a, b;          // 两个形状的 id
    double nx, ny;     // 分离法线：从 a 指向 b（已归一化）
    double depth;      // 穿透深度（>0 表示重叠）
    Hit() : hit(false), a(0), b(0), nx(0), ny(0), depth(0) {}
};

// 把形状从节点局部坐标换算到世界坐标
//   nx,ny     节点世界位置
//   nangDeg   节点角度（度）
//   nsx,nsy   节点缩放
ShapeXf shapeWorld(const Shape& s, double nx, double ny, double nangDeg, double nsx, double nsy);

// 两个世界空间形状是否相交；相交时给出 MTV（最短分离向量）
bool shapeOverlap(const ShapeXf& a, const ShapeXf& b, Hit& out);

// 点是否在形状内
bool shapeContains(const ShapeXf& s, double x, double y);

// 形状的世界 AABB（宽相位用）
void shapeAABB(const ShapeXf& s, double& x0, double& y0, double& x1, double& y1);

// 线段与形状求交；命中返回 true，t = 命中处的参数（0..1），n = 表面法线（指向线段起点那侧）
bool rayShape(const ShapeXf& s, double x0, double y0, double x1, double y1,
              double& t, double& nx, double& ny);

// 两个掩码是否互相感兴趣
inline bool maskMatch(int layerA, int maskA, int layerB, int maskB) {
    return ((layerA & maskB) != 0) && ((layerB & maskA) != 0);
}

#endif
