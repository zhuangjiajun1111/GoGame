#include "ggs_engine.h"
#include "ggs_json.h"
#include "ggs_native.h"
#include "ggs_parser.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <cmath>

static Engine* gEngine = 0;
Engine* engineGlobal() { return gEngine; }
void engineSetGlobal(Engine* e) { gEngine = e; }

std::string ggsVersion() { return "1.1.0"; }

static const double GGS_PI = 3.14159265358979323846;
static bool anyOfDown(const std::vector<int>& v, const bool* down);

Node::Node()
    : id(0), alive(true), type("actor"), parent(0), x(0), y(0), vx(0), vy(0), angle(0),
      sx(1), sy(1), alpha(1), visible(true), z(0), fixedScreen(false), body(""),
      accel(0), drag(0), speed(200), gravity(0), gravityScale(1), useGravity(false),
      autoMove(false), solid(false), mass(1), restitution(0), friction(0.2),
      onFloor(false), onWall(false), onCeiling(false), floorNx(0), floorNy(0),
      img(-1), w(32), h(32), animCols(1), animRows(1), animFrame(0), animCount(1),
      animFPS(8), animTime(0), animLoop(true), flipSign(0), textSize(16), textColor(0xFFFFFFFF),
      fillColor(0), shapeId(0), shapeKind("rect"), trigger(false), layer(1),
      mask(0x7FFFFFFF), shapeOn(true), animCur(-1), animPlaying(false), animOwner(0),
      tileSet(-1), tileW(32), tileH(32), tileCols(0), tileRows(0), sheetCols(1), tileShapeBase(0),
      unit(0), fromScene(false) {}

Engine::Engine()
    : winW(800), winH(600), created(false), createdNow(false), wantQuit(false), needRestart(false),
      fixedDt(-1), vTime(0), title("GoGame"), targetFPS(60), minFrameTime(1.0 / 60),
      frameCount(0), startTime(0), now(0), dt(0), timeScale(1), bgColor(0xFF101018),
      autoClear(true), activeUnit(0), callDepth(0), compiled(false), running(false), paused(false),
      nextNodeId(1), heroId(0), nextShapeId(1), physDirty(true),
      gravityX(0), gravityY(0), physicsIterations(4), physicsSubSteps(4), maxFallSpeed(3000),
      camX(0), camY(0), camActive(false), camSmooth(true), camLerpSpeed(8), camNode(0),
      shakeAmt(0), shakeTime(0), shakeDur(0), bgImage(-1), bgMode("repeat"), bgParallax(1.0),
      bgScrollX(0), bgScrollY(0), bgW(0), bgH(0), audioOn(false), musicHandle(-1), musicVolume(0.6),
      clearedThisFrame(false), autoBgDrawn(false), debugShapes(false) {
    engineSetGlobal(this);
    Node* root = new Node();
    root->id = 0;
    root->name = "root";
    root->type = "node";
    root->parent = -1;
    nodes.push_back(root);
    shapes.push_back(0);   // id 0 空着
    moveKeys[0].push_back(KEY_LEFT);  moveKeys[0].push_back('A');
    moveKeys[1].push_back(KEY_RIGHT); moveKeys[1].push_back('D');
    moveKeys[2].push_back(KEY_UP);    moveKeys[2].push_back('W');
    moveKeys[3].push_back(KEY_DOWN);  moveKeys[3].push_back('S');
}

Engine::~Engine() {
    for (size_t i = 0; i < images.size(); i++) delete images[i];
    for (size_t i = 0; i < clips.size(); i++) delete clips[i];
    for (size_t i = 0; i < nodes.size(); i++) delete nodes[i];
    for (size_t i = 0; i < shapes.size(); i++) delete shapes[i];
    for (size_t i = 0; i < units.size(); i++) delete units[i];
    if (gEngine == this) engineSetGlobal(0);
}

void Engine::setError(const std::string& e) {
    if (scriptError.empty()) scriptError = e;
    fprintf(stderr, "[错误] %s\n", e.c_str());
    fflush(stderr);
}

// ---------------------------------------------------------------- 节点树
Node* Engine::getNode(int id) {
    if (id < 0 || id >= (int)nodes.size()) return 0;
    Node* n = nodes[id];
    if (!n || !n->alive) return 0;
    return n;
}

Node* Engine::addNode(const std::string& type, const std::string& name, int parent) {
    Node* n = new Node();
    n->id = nextNodeId++;
    n->type = type.empty() ? "actor" : type;
    n->name = name;
    n->parent = -1;
    n->unit = activeUnit;
    if (type == "area") { n->body = "area"; n->solid = false; }
    if (type == "label") { n->w = 0; n->h = 0; }
    nodes.push_back(n);
    if (parent < 0) parent = 0;
    attachNode(n->id, parent);
    physDirty = true;
    return n;
}

void Engine::attachNode(int child, int parent) {
    Node* c = getNode(child);
    if (!c || child == 0) return;
    Node* p = getNode(parent);
    if (!p) p = getNode(0);
    if (!p) return;
    if (p == c) return;
    // 不能把节点挂到自己的后代下面（会形成环）
    for (Node* t = p; t && t->id != 0; ) {
        if (t->id == c->id) return;
        t = getNode(t->parent);
    }
    detachNode(child);
    c->parent = p->id;
    p->children.push_back(c->id);
    physDirty = true;
}

void Engine::detachNode(int child) {
    Node* c = getNode(child);
    if (!c) return;
    Node* p = getNode(c->parent);
    if (p) {
        for (size_t i = 0; i < p->children.size(); i++) {
            if (p->children[i] == child) { p->children.erase(p->children.begin() + i); break; }
        }
    }
    c->parent = -1;
    physDirty = true;
}

// 换父节点但保持画面位置不变
void Engine::setNodeParentKeepWorld(int child, int newParent) {
    Node* c = getNode(child);
    if (!c) return;
    double gx, gy, ga, gsx, gsy;
    nodeWorldTransform(c, gx, gy, ga, gsx, gsy);
    attachNode(child, newParent);
    Node* p = getNode(c->parent);
    double px = 0, py = 0, pa = 0, psx = 1, psy = 1;
    if (p) nodeWorldTransform(p, px, py, pa, psx, psy);
    double rad = -pa * GGS_PI / 180.0;
    double dx = gx - px, dy = gy - py;
    c->x = (dx * std::cos(rad) - dy * std::sin(rad)) / (std::fabs(psx) > 1e-6 ? psx : 1);
    c->y = (dx * std::sin(rad) + dy * std::cos(rad)) / (std::fabs(psy) > 1e-6 ? psy : 1);
}

void Engine::removeNode(int id) {
    Node* n = getNode(id);
    if (!n || id == 0) return;
    // 先递归删子节点（复制一份，避免边遍历边改）
    std::vector<int> kids = n->children;
    for (size_t i = 0; i < kids.size(); i++) removeNode(kids[i]);

    if (n->shapeId) {
        // 用节点方式建的箱子：箱子挂在祖先身上，删节点时要一起删
        removeShape(n->shapeId);
        n->shapeId = 0;
    }
    clearShapes(id);
    detachNode(id);
    n->alive = false;
    if (heroId == id) { heroId = 0; camActive = false; }
    if (camNode == id) camNode = 0;
    // 清掉指向它的监听
    for (size_t i = 0; i < collisionEvents.size(); i++)
        if (collisionEvents[i].a == id || collisionEvents[i].b == id) collisionEvents[i].alive = false;
    for (size_t i = 0; i < bodyEvents.size(); i++)
        if (bodyEvents[i].node == id || bodyEvents[i].other == id) bodyEvents[i].alive = false;
    for (size_t i = 0; i < tweens.size(); i++)
        if (tweens[i].nodeId == id) tweens[i].alive = false;
    physDirty = true;
}

void Engine::nodeWorldTransform(Node* n, double& gx, double& gy, double& ang, double& osx, double& osy) {
    if (!n) { gx = 0; gy = 0; ang = 0; osx = 1; osy = 1; return; }
    Node* p = (n->parent >= 0) ? getNode(n->parent) : 0;
    if (!p || p == n) {
        gx = n->x; gy = n->y; ang = n->angle; osx = n->sx; osy = n->sy;
        return;
    }
    double px, py, pa, psx, psy;
    nodeWorldTransform(p, px, py, pa, psx, psy);
    double rad = pa * GGS_PI / 180.0;
    double lx = n->x * psx, ly = n->y * psy;
    gx = px + lx * std::cos(rad) - ly * std::sin(rad);
    gy = py + lx * std::sin(rad) + ly * std::cos(rad);
    ang = pa + n->angle;
    osx = psx * n->sx;
    osy = psy * n->sy;
}

void Engine::nodeWorldPos(Node* n, double& gx, double& gy) {
    double a, sx, sy;
    nodeWorldTransform(n, gx, gy, a, sx, sy);
}

bool Engine::nodeInTree(Node* n) {
    int guard = 0;
    while (n && guard++ < 512) {
        if (n->id == 0) return true;
        if (n->parent < 0) return false;
        n = getNode(n->parent);
    }
    return false;
}

bool Engine::nodeVisibleInTree(Node* n) {
    int guard = 0;
    while (n && guard++ < 512) {
        if (!n->visible) return false;
        if (n->id == 0) return true;
        if (n->parent < 0) return true;
        n = getNode(n->parent);
    }
    return true;
}

Node* Engine::findNode(const std::string& path, int from) {
    if (path.empty()) return 0;
    // 绝对路径 /a/b 从根开始；相对路径从 from 开始，支持 ..
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= path.size()) {
        size_t e = path.find('/', i);
        std::string seg = path.substr(i, e == std::string::npos ? std::string::npos : e - i);
        if (!seg.empty() && seg != ".") parts.push_back(seg);
        if (e == std::string::npos) break;
        i = e + 1;
    }
    Node* cur = (path[0] == '/') ? getNode(0) : getNode(from);
    if (!cur) cur = getNode(0);
    for (size_t k = 0; k < parts.size(); k++) {
        if (parts[k] == "..") {
            cur = getNode(cur->parent);
            if (!cur) return 0;
            continue;
        }
        Node* next = 0;
        for (size_t c = 0; c < cur->children.size(); c++) {
            Node* ch = getNode(cur->children[c]);
            if (ch && ch->name == parts[k]) { next = ch; break; }
        }
        if (!next) return 0;
        cur = next;
    }
    return cur;
}

Node* Engine::getActorByName(const std::string& name) {
    for (size_t i = 0; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (n && n->alive && n->name == name) return n;
    }
    return 0;
}

Node* Engine::addActor() {
    return addNode("actor", "", 0);
}

// ---------------------------------------------------------------- 碰撞箱
Shape* Engine::getShape(int id) {
    if (id <= 0 || id >= (int)shapes.size()) return 0;
    return shapes[id];
}

Shape* Engine::addShape(int nodeId, ShapeKind kind) {
    Node* n = getNode(nodeId);
    if (!n) return 0;
    Shape* s = new Shape();
    s->id = nextShapeId++;
    s->node = nodeId;
    s->kind = kind;
    s->name = "shape";
    if (kind == SHAPE_CIRCLE) { s->r = (n->w > 0 && n->w < n->h ? n->w : n->h) / 2; if (s->r <= 0) s->r = 16; }
    else { s->w = n->w > 0 ? n->w : 32; s->h = n->h > 0 ? n->h : 32; }
    // 默认：非 area 的箱子都参与阻挡；area 一律只触发
    s->solid = (n->type != "area");
    s->trigger = (n->type == "area");
    while ((int)shapes.size() <= s->id) shapes.push_back(0);
    shapes[s->id] = s;
    n->shapes.push_back(s->id);
    physDirty = true;
    return s;
}

void Engine::removeShape(int id) {
    Shape* s = getShape(id);
    if (!s) return;
    Node* n = getNode(s->node);
    if (n) {
        for (size_t i = 0; i < n->shapes.size(); i++)
            if (n->shapes[i] == id) { n->shapes.erase(n->shapes.begin() + i); break; }
    }
    shapes[id] = 0;
    delete s;
    physDirty = true;
}

void Engine::clearShapes(int nodeId) {
    Node* n = getNode(nodeId);
    if (!n) return;
    std::vector<int> ids = n->shapes;
    for (size_t i = 0; i < ids.size(); i++) removeShape(ids[i]);
    n->shapes.clear();
}

bool Engine::shapeWorldOf(int shapeId, ShapeXf& out) {
    Shape* s = getShape(shapeId);
    if (!s || !s->enabled) return false;
    Node* n = getNode(s->node);
    if (!n) return false;
    double gx, gy, ga, gsx, gsy;
    nodeWorldTransform(n, gx, gy, ga, gsx, gsy);
    out = shapeWorld(*s, gx, gy, ga, gsx, gsy);
    return true;
}

void Engine::syncShapeXf(Node* n) {
    (void)n;
    physDirty = true;
}

void Engine::rebuildShapeCache() {
    shapeCache.clear();
    for (size_t i = 1; i < shapes.size(); i++) {
        Shape* s = shapes[i];
        if (!s || !s->enabled) continue;
        Node* n = getNode(s->node);
        if (!n || !n->alive) continue;
        ShapeCache c;
        c.shapeId = s->id;
        c.nodeId = n->id;
        double gx, gy, ga, gsx, gsy;
        nodeWorldTransform(n, gx, gy, ga, gsx, gsy);
        c.xf = shapeWorld(*s, gx, gy, ga, gsx, gsy);
        shapeAABB(c.xf, c.x0, c.y0, c.x1, c.y1);
        shapeCache.push_back(c);
    }
    physDirty = false;
}

// ---------------------------------------------------------------- 查询
bool Engine::nodesOverlap(int a, int b, Contact* out) {
    Node* na = getNode(a);
    Node* nb = getNode(b);
    if (!na || !nb || a == b) return false;
    // 还没有碰撞箱的节点（老项目 / 刚创建）：退回按 w/h 的矩形判断，
    // 保证 collide() 这类老函数在升级后行为不变。
    if (na->shapes.empty() || nb->shapes.empty()) {
        double ax, ay, bx, by;
        nodeWorldPos(na, ax, ay);
        nodeWorldPos(nb, bx, by);
        double aw = na->w > 0 ? na->w : 32, ah = na->h > 0 ? na->h : 32;
        double bw = nb->w > 0 ? nb->w : 32, bh = nb->h > 0 ? nb->h : 32;
        bool hit = std::fabs(ax - bx) * 2 < (aw + bw) && std::fabs(ay - by) * 2 < (ah + bh);
        if (hit && out) {
            out->a = a < b ? a : b;
            out->b = a < b ? b : a;
            out->sa = 0; out->sb = 0;
            out->depth = 0;
            // 用中心连线当法线，够用于推挤
            double dx = bx - ax, dy = by - ay;
            double l = std::sqrt(dx * dx + dy * dy);
            if (l < 1e-6) { dx = 1; dy = 0; l = 1; }
            out->nx = dx / l; out->ny = dy / l;
        }
        return hit;
    }
    for (size_t i = 0; i < na->shapes.size(); i++) {
        ShapeXf xa;
        if (!shapeWorldOf(na->shapes[i], xa)) continue;
        for (size_t j = 0; j < nb->shapes.size(); j++) {
            ShapeXf xb;
            if (!shapeWorldOf(nb->shapes[j], xb)) continue;
            Hit h;
            if (shapeOverlap(xa, xb, h)) {
                if (out) {
                    out->a = a < b ? a : b;
                    out->b = a < b ? b : a;
                    out->sa = a < b ? na->shapes[i] : nb->shapes[j];
                    out->sb = a < b ? nb->shapes[j] : na->shapes[i];
                    out->nx = a < b ? h.nx : -h.nx;
                    out->ny = a < b ? h.ny : -h.ny;
                    out->depth = h.depth;
                }
                return true;
            }
        }
    }
    return false;
}

static double nodeInvMass(Node* n) {
    if (!n) return 0;
    if (n->body == "static" || n->body == "area" || n->body.empty()) return 0;
    if (n->body == "kinematic") return 0;         // 由脚本/AI 驱动，不被推
    if (n->mass <= 0) return 1;
    return 1.0 / n->mass;
}

// 宽相位 + 窄相位：收集所有形状对之间的接触
void Engine::collectContacts(std::vector<Contact>& out) {
    out.clear();
    if (shapeCache.empty()) return;
    std::vector<int> order(shapeCache.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
    std::sort(order.begin(), order.end(), [this](int a, int b) {
        return shapeCache[a].x0 < shapeCache[b].x0;
    });
    for (size_t ii = 0; ii < order.size(); ii++) {
        ShapeCache& ca = shapeCache[order[ii]];
        Shape* sa = getShape(ca.shapeId);
        if (!sa) continue;
        for (size_t jj = ii + 1; jj < order.size(); jj++) {
            ShapeCache& cb = shapeCache[order[jj]];
            if (cb.x0 > ca.x1) break;                    // 扫描线：后面的不可能重叠
            if (ca.nodeId == cb.nodeId) continue;        // 同一节点不自我碰撞
            if (cb.y0 > ca.y1 || cb.y1 < ca.y0) continue;
            Shape* sb = getShape(cb.shapeId);
            if (!sb) continue;
            if (!maskMatch(sa->layer, sa->mask, sb->layer, sb->mask)) continue;
            Node* na = getNode(ca.nodeId);
            Node* nb = getNode(cb.nodeId);
            if (!na || !nb) continue;
            // 两边都不动、也不是触发区 → 没意义
            if (nodeInvMass(na) == 0 && nodeInvMass(nb) == 0 && !sa->trigger && !sb->trigger) continue;
            Hit h;
            if (!shapeOverlap(ca.xf, cb.xf, h)) continue;
            Contact c;
            bool swap = ca.nodeId > cb.nodeId;
            c.a = swap ? cb.nodeId : ca.nodeId;
            c.b = swap ? ca.nodeId : cb.nodeId;
            c.sa = swap ? cb.shapeId : ca.shapeId;
            c.sb = swap ? ca.shapeId : cb.shapeId;
            c.nx = swap ? -h.nx : h.nx;
            c.ny = swap ? -h.ny : h.ny;
            c.depth = h.depth;
            out.push_back(c);
            if (out.size() > 8192) return;
        }
    }
}

bool Engine::raycast(double x0, double y0, double x1, double y1,
                     int layerMask, double& hx, double& hy, double& nx, double& ny,
                     int& nodeId, int& shapeId, double& dist, int skipNode) {
    bool found = false;
    double best = 1e30;
    double dx = x1 - x0, dy = y1 - y0;
    double len = std::sqrt(dx * dx + dy * dy);
    for (size_t i = 1; i < shapes.size(); i++) {
        Shape* s = shapes[i];
        if (!s || !s->enabled) continue;
        if (s->node == skipNode) continue;
        if ((s->layer & layerMask) == 0) continue;
        Node* n = getNode(s->node);
        if (!n || !n->alive) continue;
        ShapeXf xf;
        if (!shapeWorldOf(s->id, xf)) continue;
        double t, tnx, tny;
        if (!rayShape(xf, x0, y0, x1, y1, t, tnx, tny)) continue;
        double d = t * len;
        if (d < best) {
            best = d;
            found = true;
            hx = x0 + dx * t;
            hy = y0 + dy * t;
            nx = tnx; ny = tny;
            nodeId = n->id;
            shapeId = s->id;
        }
    }
    dist = best;
    return found;
}

// ---------------------------------------------------------------- 物理
void Engine::updatePhysics() {
    if (!running) return;
    // 自动补齐：有体积、有物理体、但没手动挂碰撞箱的节点，给一个默认箱子
    for (size_t i = 1; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n || !n->alive) continue;
        if (!n->shapes.empty()) continue;
        if (n->type != "actor" && n->type != "area") continue;
        if (n->w <= 0 || n->h <= 0) continue;
        if (n->body.empty() && !n->solid) continue;
        Shape* s = addShape(n->id, SHAPE_RECT);
        if (s) {
            s->name = "body";
            if (n->type == "area") { s->solid = false; s->trigger = true; }
            else s->solid = n->solid || n->body == "static" || n->body == "dynamic" || n->body == "kinematic";
        }
    }

    double step = dt;
    if (step <= 0) return;
    // 细分：位移太大就多算几次，防止穿模
    int subs = 1;
    double maxDisp = 0;
    for (size_t i = 1; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n || !n->alive || n->body == "static") continue;
        double d = std::fabs(n->vx) > std::fabs(n->vy) ? std::fabs(n->vx) : std::fabs(n->vy);
        if (d > maxDisp) maxDisp = d;
    }
    if (maxDisp * step > 12) {
        subs = (int)(maxDisp * step / 12) + 1;
        if (subs > physicsSubSteps) subs = physicsSubSteps;
    }
    if (subs < 1) subs = 1;

    contactsPrev = contacts;
    contacts.clear();
    for (int k = 0; k < subs; k++) {
        double h = step / subs;
        // 1) 施加重力 / 加速度
        for (size_t i = 1; i < nodes.size(); i++) {
            Node* n = nodes[i];
            if (!n || !n->alive) continue;
            if (n->body == "static" || n->body == "area") continue;
            if (n->body.empty() && !n->useGravity) continue;
            if (!n->autoMove) {
                if (n->body == "dynamic" || n->useGravity) {
                    n->vy += gravityY * n->gravityScale * h;
                    n->vx += gravityX * n->gravityScale * h;
                    n->vy += n->gravity * n->gravityScale * h;
                }
                if (n->accel != 0) n->vy += n->accel * h;
                if (n->drag > 0) {
                    double d = 1.0 - n->drag * h;
                    if (d < 0) d = 0;
                    n->vx *= d; n->vy *= d;
                }
            }
            if (n->vy > maxFallSpeed) n->vy = maxFallSpeed;
            if (n->vy < -maxFallSpeed) n->vy = -maxFallSpeed;
        }
        // 2) 积分
        for (size_t i = 1; i < nodes.size(); i++) {
            Node* n = nodes[i];
            if (!n || !n->alive) continue;
            if (n->body == "static") continue;
            n->x += n->vx * h;
            n->y += n->vy * h;
        }
        rebuildShapeCache();

        // 3) 收集 + 迭代解算
        std::vector<Contact> cur;
        collectContacts(cur);
        for (int it = 0; it < physicsIterations; it++) {
            bool moved = false;
            for (size_t ci = 0; ci < cur.size(); ci++) {
                Contact& c = cur[ci];
                Shape* sa = getShape(c.sa);
                Shape* sb = getShape(c.sb);
                if (!sa || !sb) continue;
                Node* na = getNode(c.a);
                Node* nb = getNode(c.b);
                if (!na || !nb) continue;
                // 触发区只用来发事件：不推、不挡、不反弹
                if (sa->trigger || sb->trigger) continue;
                bool solidA = sa->solid;
                bool solidB = sb->solid;
                double ia = solidA ? nodeInvMass(na) : 0;
                double ib = solidB ? nodeInvMass(nb) : 0;
                double total = ia + ib;
                if (total <= 0) continue;
                // 位置修正只在第一轮做：后面的迭代只修速度。
                // 否则每一轮都按同一个 depth 再推一次，会推出一个越来越大的空隙，
                // 表现出来就是「物体在地上抖」。
                if (it == 0) {
                    double push = c.depth > 0.01 ? c.depth - 0.01 : 0;   // 留 0.01 的容差，避免来回抖
                    na->x -= c.nx * push * (ia / total);
                    na->y -= c.ny * push * (ia / total);
                    nb->x += c.nx * push * (ib / total);
                    nb->y += c.ny * push * (ib / total);
                    if (push > 0.0001) moved = true;
                }
                // 速度响应
                double rvx = nb->vx - na->vx;
                double rvy = nb->vy - na->vy;
                double vn = rvx * c.nx + rvy * c.ny;
                if (vn < 0) {
                    // 弹性取两者较大的：这样「地面默认 0 + 小球 0.6」仍然会弹，
                    // 新手不用为了弹一下去改地面的参数。
                    double e = na->restitution > nb->restitution ? na->restitution : nb->restitution;
                    if (e < 0) e = 0;
                    if (e > 1) e = 1;
                    // 轻微碰撞不给弹性，否则物体永远在地上抖
                    if (vn > -25) e = 0;
                    double j = -(1 + e) * vn / total;
                    na->vx -= j * c.nx * ia;
                    na->vy -= j * c.ny * ia;
                    nb->vx += j * c.nx * ib;
                    nb->vy += j * c.ny * ib;
                    // 摩擦
                    double tx = -c.ny, ty = c.nx;
                    double vt = (nb->vx - na->vx) * tx + (nb->vy - na->vy) * ty;
                    double mu = std::sqrt(na->friction * nb->friction);
                    double maxJt = mu * j;
                    double jt = -vt / total;
                    if (jt > maxJt) jt = maxJt;
                    if (jt < -maxJt) jt = -maxJt;
                    na->vx -= jt * tx * ia;
                    na->vy -= jt * ty * ia;
                    nb->vx += jt * tx * ib;
                    nb->vy += jt * ty * ib;
                }
                // 地面 / 墙判定（法线从 a 指向 b）
                if (c.ny > 0.7) {
                    if (solidA) { na->onFloor = true; na->floorNx = c.nx; na->floorNy = c.ny; }
                    if (solidB) nb->onCeiling = true;
                } else if (c.ny < -0.7) {
                    if (solidA) na->onCeiling = true;
                    if (solidB) nb->onFloor = true;
                } else if (std::fabs(c.nx) > 0.7) {
                    if (solidA) na->onWall = true;
                    if (solidB) nb->onWall = true;
                }
            }
            if (!moved) break;
        }
        contacts = cur;
        physDirty = false;
    }
}

// ---------------------------------------------------------------- 每帧更新
void Engine::updateNodes() {
    if (!running) return;
    // 自动移动：读键盘给速度（每个节点各自自己的速度）
    const HalInput& in = halInput();
    double dx = 0, dy = 0;
    if (anyOfDown(moveKeys[0], in.keyDown)) dx -= 1;
    if (anyOfDown(moveKeys[1], in.keyDown)) dx += 1;
    if (anyOfDown(moveKeys[2], in.keyDown)) dy -= 1;
    if (anyOfDown(moveKeys[3], in.keyDown)) dy += 1;
    if (dx != 0 && dy != 0) { double l = 1.41421356; dx /= l; dy /= l; }
    for (size_t i = 1; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n || !n->alive) continue;
        if (n->autoMove) {
            n->vx = dx * n->speed;
            n->vy = dy * n->speed;
            if (dx < 0) n->flipSign = 1;
            else if (dx > 0) n->flipSign = 0;
        }
        // 落地标志每帧清一次，由物理重新写
        n->onFloor = false;
        n->onWall = false;
        n->onCeiling = false;
    }
    for (size_t i = 1; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n || !n->alive) continue;
        // 动画（有命名动画组的节点由 syncAnimNodes 负责，这里只管老的整体帧动画）
        if (n->anims.empty() && !n->animImages.empty()) {
            n->animTime += dt;
            int cnt = (int)n->animImages.size();
            int f = n->animFPS > 0 ? (int)(n->animTime * n->animFPS) : 0;
            n->animFrame = cnt > 0 ? ((f % cnt) + cnt) % cnt : 0;
            if (n->animFrame >= 0 && n->animFrame < cnt) n->img = n->animImages[n->animFrame];
        } else if (n->anims.empty() && n->img >= 0 && n->animCount > 1 && n->animFPS > 0) {
            n->animTime += dt;
            int f = (int)(n->animTime * n->animFPS);
            if (n->animLoop) f %= n->animCount;
            else if (f >= n->animCount) f = n->animCount - 1;
            n->animFrame = f;
        }
    }
}

void Engine::updateCamera() {
    if (!camActive) return;
    Node* hero = getNode(camNode ? camNode : heroId);
    if (!hero) return;
    double gx, gy;
    nodeWorldPos(hero, gx, gy);
    double tx = gx - winW / 2.0;
    double ty = gy - winH / 2.0;
    if (camSmooth) {
        double k = clampd(dt * camLerpSpeed, 0, 1);
        camX += (tx - camX) * k;
        camY += (ty - camY) * k;
    } else { camX = tx; camY = ty; }
}

// ---------------------------------------------------------------- 绘制
void Engine::drawBackground() {
    if (bgImage < 0 || bgImage >= (int)images.size()) return;
    Image* img = images[bgImage];
    if (!img || img->w <= 0) return;
    double ox = -camX * bgParallax;
    double oy = -camY * bgParallax;
    // 背景尺寸：width/height 优先，0 表示按图片原始尺寸
    double iw = bgW > 0 ? bgW : img->w;
    double ih = bgH > 0 ? bgH : img->h;
    if (bgMode == "stretch") {
        fbDrawImageSub(fb, *img, 0, 0, img->w, img->h, 0, 0, winW, winH, 1, false);
        return;
    }
    if (bgMode == "clamp" || bgMode == "center") {
        fbDrawImageSub(fb, *img, 0, 0, img->w, img->h, ox, oy, iw, ih, 1, false);
        return;
    }
    bool repX = (bgMode == "repeat" || bgMode == "repeat-x" || bgMode == "tile");
    bool repY = (bgMode == "repeat" || bgMode == "repeat-y" || bgMode == "tile");
    double th = repY ? ih : winH;
    double tw = repX ? iw : winW;
    if (!repX && !repY) { repX = repY = true; }

    double startX = repX ? (std::fmod(ox, iw) - iw) : ox;
    double startY = repY ? (std::fmod(oy, ih) - ih) : oy;
    double endX = repX ? (double)winW : startX + tw;
    double endY = repY ? (double)winH : startY + th;
    for (double y = startY; y < endY; y += th) {
        for (double x = startX; x < endX; x += tw) {
            fbDrawImageSub(fb, *img, 0, 0, img->w, img->h, x, y, tw, th, 1, false);
        }
    }
}

static bool nodeFixedOnScreen(Node* n, Engine* e) {
    int guard = 0;
    while (n && guard++ < 512) {
        if (n->fixedScreen) return true;
        if (n->id == 0 || n->parent < 0) return false;
        n = e->getNode(n->parent);
    }
    return false;
}

void Engine::drawNode(Node* n, double shx, double shy) {
    if (!n || !n->alive) return;
    // 碰撞容器和碰撞箱本身不参与画面绘制：箱子由 debugShapes 单独画线框
    if (n->type == "collision" || n->type == "shape" || n->type == "anim") return;
    if (!nodeVisibleInTree(n)) return;
    double gx, gy, ga, gsx, gsy;
    nodeWorldTransform(n, gx, gy, ga, gsx, gsy);
    bool fixed = nodeFixedOnScreen(n, this);
    double px = gx + (fixed ? 0 : -camX) + shx;
    double py = gy + (fixed ? 0 : -camY) + shy;
    // gsx/gsy 已经含了自身 scale，不能再乘一次 n->sx
    double sxx = gsx;
    double syy = gsy;
    if (sxx == 0) sxx = 1;
    if (syy == 0) syy = 1;
    double al = n->alpha;

    if (n->type == "label") {
        if (!n->text.empty()) {
            double tw = halMeasureText(n->text, n->textSize * (std::fabs(syy) > 0 ? std::fabs(syy) : 1), false);
            halDrawText(fb, px - tw / 2, py, n->text, n->textSize * (std::fabs(syy) > 0 ? std::fabs(syy) : 1),
                        n->textColor, al, false);
        }
    } else if (n->type == "tilemap") {
        // 瓦片地图：按图集切块逐格贴。节点 x/y 是整张图中心，地图左上角在 (-w/2, -h/2)。
        if (n->tileSet >= 0 && n->tileSet < (int)images.size() && images[n->tileSet] &&
            n->tileCols > 0 && n->tileRows > 0 && n->tileW > 0 && n->tileH > 0) {
            Image* sheet = images[n->tileSet];
            int sc = n->sheetCols > 0 ? n->sheetCols : 1;
            double halfW = n->tileCols * n->tileW / 2.0;
            double halfH = n->tileRows * n->tileH / 2.0;
            double tw = n->tileW * sxx, th = n->tileH * syy;
            for (int r = 0; r < n->tileRows; r++) {
                for (int c = 0; c < n->tileCols; c++) {
                    size_t k = (size_t)r * n->tileCols + c;
                    if (k >= n->tiles.size()) continue;
                    int idx = n->tiles[k];
                    if (idx <= 0) continue;
                    int si = idx - 1;
                    int sx0 = (si % sc) * (int)n->tileW;
                    int sy0 = (si / sc) * (int)n->tileH;
                    if (sx0 + n->tileW > sheet->w || sy0 + n->tileH > sheet->h) continue;
                    double dx = px - halfW * sxx + c * tw;
                    double dy = py - halfH * syy + r * th;
                    fbDrawImageSub(fb, *sheet, sx0, sy0, (int)n->tileW, (int)n->tileH,
                                   dx, dy, tw, th, al, false);
                }
            }
        }
    } else if (!n->animImages.empty() && n->animFrame >= 0 && n->animFrame < (int)n->animImages.size() &&
               n->animImages[n->animFrame] >= 0 && n->animImages[n->animFrame] < (int)images.size() &&
               images[n->animImages[n->animFrame]]) {
        Image* im = images[n->animImages[n->animFrame]];
        double dw = im->w * sxx, dh = im->h * syy;
        if (n->w <= 0) n->w = im->w;
        if (n->h <= 0) n->h = im->h;
        fbDrawImage(fb, *im, px - dw / 2, py - dh / 2, sxx, syy, ga, al,
                    n->flipSign != 0, false, 0, 0, 0, 0);
    } else if (n->img >= 0 && n->img < (int)images.size() && images[n->img]) {
        Image* im = images[n->img];
        int cols = n->animCols > 0 ? (int)n->animCols : 1;
        int rows = n->animRows > 0 ? (int)n->animRows : 1;
        int fw = im->w / cols, fh = im->h / rows;
        int f = n->animFrame;
        if (f < 0) f = 0;
        if (f >= cols * rows) f %= (cols * rows);
        int fx = (f % cols) * fw, fy = (f / cols) * fh;
        double dw = fw * sxx, dh = fh * syy;
        if (n->w <= 0) n->w = fw;
        if (n->h <= 0) n->h = fh;
        if (ga == 0 && n->flipSign == 0) {
            fbDrawImageSub(fb, *im, fx, fy, fw, fh, px - dw / 2, py - dh / 2, dw, dh, al, false);
        } else {
            Image tmp;
            tmp.w = fw; tmp.h = fh;
            tmp.px.reserve((size_t)fw * fh);
            for (int yy = 0; yy < fh; yy++)
                for (int xx = 0; xx < fw; xx++)
                    tmp.px.push_back(im->px[(size_t)(fy + yy) * im->w + fx + xx]);
            fbDrawImage(fb, tmp, px - dw / 2, py - dh / 2, sxx, syy, ga, al,
                        n->flipSign != 0, false, 0, 0, 0, 0);
        }
    } else if (n->type == "actor" || n->type == "node" || n->type == "area") {
        // 无图节点画成色块：场景里用 color 字段配色（地板、墙、树、门…）
        uint32_t c;
        if (n->fillColor) c = n->fillColor;
        else if (n->type == "area") c = rgba(80, 220, 220, 110);
        else if (n->type == "node") c = rgba(70, 78, 100, 235);
        else c = rgba(90, 160, 240, 230);
        double bw = n->w * sxx, bh = n->h * syy;
        if (bw > 0 && bh > 0) fbFillRect(fb, px - bw / 2, py - bh / 2, bw, bh, c, al);
    }
}

// 先父后子，兄弟按 z 升序（稳定性用插入排序保证）
void Engine::drawTree() {
    if (!getNode(0)) return;
    double shx = 0, shy = 0;
    if (shakeTime > 0) {
        double k = shakeAmt * (shakeTime / (shakeDur > 0 ? shakeDur : 1));
        shx = ((rand() % 200) / 100.0 - 1.0) * k;
        shy = ((rand() % 200) / 100.0 - 1.0) * k;
    }
    struct Ctx { Engine* e; double shx, shy; };
    // 同级按 z 稳定排序（根节点也排，这样脚本里设 me.z 就能盖住场景物件）
    std::vector<int> ord;
    struct Sorter {
        Engine* e;
        void operator()(std::vector<int>& v) const {
            for (size_t i = 1; i < v.size(); i++) {
                int key = v[i];
                Node* kn = e->getNode(key);
                size_t j = i;
                while (j > 0) {
                    Node* pn = e->getNode(v[j - 1]);
                    int pz = pn ? pn->z : 0;
                    int kz = kn ? kn->z : 0;
                    if (pz <= kz) break;
                    v[j] = v[j - 1];
                    j--;
                }
                v[j] = key;
            }
        }
    } sortKids;
    sortKids.e = this;
    // 迭代式深度优先，避免深层嵌套递归爆栈
    std::vector<int> stack;
    Node* root = getNode(0);
    ord = root->children;
    sortKids(ord);
    stack.assign(ord.rbegin(), ord.rend());
    while (!stack.empty()) {
        int id = stack.back();
        stack.pop_back();
        Node* n = getNode(id);
        if (!n) continue;
        drawNode(n, shx, shy);
        // 子节点排序后入栈（倒序，保证弹出时是正的）
        ord = n->children;
        sortKids(ord);
        for (size_t i = ord.size(); i > 0; i--) stack.push_back(ord[i - 1]);
    }
}

void Engine::drawDebugShapes() {
    double ox = camActive ? -camX : 0;
    double oy = camActive ? -camY : 0;
    for (size_t i = 1; i < shapes.size(); i++) {
        Shape* s = shapes[i];
        if (!s || !s->enabled) continue;
        Node* n = getNode(s->node);
        if (!n) continue;
        ShapeXf xf;
        if (!shapeWorldOf(s->id, xf)) continue;
        bool fixed = nodeFixedOnScreen(n, this);
        double dx = fixed ? 0 : ox, dy = fixed ? 0 : oy;
        uint32_t col = s->trigger ? rgba(80, 220, 220, 210)
                      : (s->solid ? rgba(255, 210, 70, 210) : rgba(160, 160, 160, 160));
        if (xf.kind == SHAPE_CIRCLE) {
            fbCircle(fb, xf.cx + dx, xf.cy + dy, xf.r, col, 1.5, 0.95);
            fbLine(fb, xf.cx + dx - 3, xf.cy + dy, xf.cx + dx + 3, xf.cy + dy, col, 1, 0.9);
            fbLine(fb, xf.cx + dx, xf.cy + dy - 3, xf.cx + dx, xf.cy + dy + 3, col, 1, 0.9);
        } else {
            double c = std::cos(xf.ang), sn = std::sin(xf.ang);
            double pts[4][2] = {
                { -xf.hw, -xf.hh }, { xf.hw, -xf.hh }, { xf.hw, xf.hh }, { -xf.hw, xf.hh }
            };
            for (int k = 0; k < 4; k++) {
                double lx = pts[k][0], ly = pts[k][1];
                double wx = xf.cx + lx * c - ly * sn + dx;
                double wy = xf.cy + lx * sn + ly * c + dy;
                pts[k][0] = wx; pts[k][1] = wy;
            }
            for (int k = 0; k < 4; k++) {
                int k2 = (k + 1) % 4;
                fbLine(fb, pts[k][0], pts[k][1], pts[k2][0], pts[k2][1], col, 1.5, 0.95);
            }
        }
    }
}

// UI 队列：所有 uiText / label / button / bar 都排到这里，最后统一画
void Engine::flushOverlay() {
    for (size_t i = 0; i < overlay.size(); i++) {
        const DrawCmd& c = overlay[i];
        switch (c.kind) {
            case 0:
                halDrawText(fb, c.a, c.b, c.text, c.size, c.color, colA(c.color) / 255.0, c.bold);
                break;
            case 1:
                fbRect(fb, c.a, c.b, c.c, c.d, c.color, c.e > 0 ? c.e : 1.0, colA(c.color) / 255.0);
                break;
            case 2:
                fbFillRect(fb, c.a, c.b, c.c, c.d, c.color, colA(c.color) / 255.0);
                break;
            case 3:
                fbCircle(fb, c.a, c.b, c.c, c.color, c.e > 0 ? c.e : 1.5, colA(c.color) / 255.0);
                break;
            case 4:
                fbLine(fb, c.a, c.b, c.c, c.d, c.color, c.e > 0 ? c.e : 1.5, colA(c.color) / 255.0);
                break;
            default:
                break;
        }
    }
    overlay.clear();
}

void Engine::drawParticles() {
    double ox = -camX, oy = -camY;
    for (size_t i = 0; i < particles.size(); i++) {
        Particle& p = particles[i];
        if (!p.alive) continue;
        double k = p.maxLife > 0 ? p.life / p.maxLife : 0;
        double al = p.fade > 0 ? k : 1.0;
        fbFillCircle(fb, p.x + ox, p.y + oy, p.size * (0.4 + 0.6 * k), p.color, al);
    }
}

void Engine::drawAuto() {
    drawTree();
}

// ---------------------------------------------------------------- 事件
void Engine::runCollisionEvents() {
    for (size_t i = 0; i < collisionEvents.size(); i++) {
        CollisionEv& ev = collisionEvents[i];
        if (!ev.alive) continue;
        Node* a = getNode(ev.a);
        Node* b = getNode(ev.b);
        bool hit = false;
        if (a && b) hit = nodesOverlap(ev.a, ev.b, 0);
        if (hit && !ev.prev && ev.fn.t == V_FUNC) {
            std::vector<Value> args;
            args.push_back(vHandle(ev.a, H_ACTOR));
            args.push_back(vHandle(ev.b, H_ACTOR));
            spawnTaskIn(ev.unit, (int)ev.fn.n, args);
        }
        ev.prev = hit;
    }
}

struct CKey {
    int a, b, sa, sb;
    bool operator<(const CKey& o) const {
        if (a != o.a) return a < o.a;
        if (b != o.b) return b < o.b;
        if (sa != o.sa) return sa < o.sa;
        return sb < o.sb;
    }
};

void Engine::dispatchBodyEvents() {
    if (bodyEvents.empty()) return;
    std::set<CKey> now, before;
    for (size_t i = 0; i < contacts.size(); i++) {
        CKey k = { contacts[i].a, contacts[i].b, contacts[i].sa, contacts[i].sb };
        now.insert(k);
    }
    for (size_t i = 0; i < contactsPrev.size(); i++) {
        CKey k = { contactsPrev[i].a, contactsPrev[i].b, contactsPrev[i].sa, contactsPrev[i].sb };
        before.insert(k);
    }
    // 收集「进入」与「离开」的节点对
    for (size_t e = 0; e < bodyEvents.size(); e++) {
        BodyEv& ev = bodyEvents[e];
        if (!ev.alive || ev.fn.t != V_FUNC) continue;
        if (!getNode(ev.node)) { ev.alive = false; continue; }
        // 进入
        if (ev.enter) {
            for (size_t i = 0; i < contacts.size(); i++) {
                const Contact& c = contacts[i];
                int other = (c.a == ev.node) ? c.b : ((c.b == ev.node) ? c.a : 0);
                if (!other) continue;
                if (ev.other && other != ev.other) continue;
                CKey k = { c.a, c.b, c.sa, c.sb };
                if (before.count(k)) continue;
                Shape* so = getShape((c.a == ev.node) ? c.sa : c.sb);
                Shape* st = getShape((c.a == ev.node) ? c.sb : c.sa);
                if (ev.areaOnly && !(so && so->trigger) && !(st && st->trigger)) continue;
                std::vector<Value> args;
                args.push_back(vHandle(ev.node, H_ACTOR));
                args.push_back(vHandle(other, H_ACTOR));
                args.push_back(so ? vHandle(so->id, H_SHAPE) : vNull());
                args.push_back(st ? vHandle(st->id, H_SHAPE) : vNull());
                spawnTaskIn(ev.unit, (int)ev.fn.n, args);
            }
        } else {
            for (size_t i = 0; i < contactsPrev.size(); i++) {
                const Contact& c = contactsPrev[i];
                int other = (c.a == ev.node) ? c.b : ((c.b == ev.node) ? c.a : 0);
                if (!other) continue;
                if (ev.other && other != ev.other) continue;
                CKey k = { c.a, c.b, c.sa, c.sb };
                if (now.count(k)) continue;
                Shape* so = getShape((c.a == ev.node) ? c.sa : c.sb);
                Shape* st = getShape((c.a == ev.node) ? c.sb : c.sa);
                std::vector<Value> args;
                args.push_back(vHandle(ev.node, H_ACTOR));
                args.push_back(vHandle(other, H_ACTOR));
                args.push_back(so ? vHandle(so->id, H_SHAPE) : vNull());
                args.push_back(st ? vHandle(st->id, H_SHAPE) : vNull());
                spawnTaskIn(ev.unit, (int)ev.fn.n, args);
            }
        }
    }
    // 清掉已失效的监听
    for (size_t i = 0; i < bodyEvents.size();) {
        if (!bodyEvents[i].alive) bodyEvents.erase(bodyEvents.begin() + i);
        else i++;
    }
}

void Engine::processInputEvents() {
    HalInput& in = halInput();
    for (size_t i = 0; i < keyEvents.size(); i++) {
        KeyEv& k = keyEvents[i];
        bool down = (k.code > 0 && k.code < 256) ? in.keyDown[k.code] : false;
        bool edge = k.mode ? (!down && k.prev) : (down && !k.prev);
        if (edge && k.fn.t == V_FUNC) { std::vector<Value> a; spawnTaskIn(k.unit, (int)k.fn.n, a); }
        k.prev = down;
    }
    for (size_t i = 0; i < clickEvents.size(); i++) {
        ClickEv& c = clickEvents[i];
        bool down = c.button >= 0 && c.button < 3 ? in.mouseDown[c.button] != 0 : false;
        if (down && !c.prev && c.fn.t == V_FUNC) { std::vector<Value> a; spawnTaskIn(c.unit, (int)c.fn.n, a); }
        c.prev = down;
    }
}

// ---------------------------------------------------------------- 脚本单元
ScriptUnit* Engine::addUnit(const std::string& path, const std::string& actorName) {
    ScriptUnit* u = new ScriptUnit();
    u->path = path;
    u->actorName = actorName;
    u->vm = new VM();
    u->vm->engine = this;
    units.push_back(u);
    return u;
}

bool Engine::compileUnit(ScriptUnit& u, const std::string& src, std::string& err) {
    Parser ps;
    AstProgram prog;
    if (!ps.parse(src, prog)) { err = ps.error; return false; }
    Compiler c;
    if (!c.compile(prog, u.chunk)) {
        char buf[512];
        snprintf(buf, sizeof(buf), "第 %d 行：%s", c.errLine, c.error.c_str());
        err = buf;
        return false;
    }
    u.compiled = true;
    u.scenes = u.chunk.scenes;
    compiled = true;
    return true;
}

bool Engine::compileSource(const std::string& src, std::string& err) {
    for (size_t i = 0; i < units.size(); i++) delete units[i];
    units.clear();
    activeUnit = 0;
    ScriptUnit* u = addUnit("main.ggs", "");
    if (!compileUnit(*u, src, err)) { u->error = err; return false; }
    u->error.clear();
    return true;
}

void Engine::setChunk(const Chunk& c) {
    for (size_t i = 0; i < units.size(); i++) delete units[i];
    units.clear();
    activeUnit = 0;
    ScriptUnit* u = addUnit("main.ggb", "");
    u->chunk = c;
    u->compiled = true;
    u->scenes = c.scenes;
    compiled = true;
}

void Engine::initVMs() {
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (!u->compiled || !u->vm) continue;
        u->vm->reset(&u->chunk);
        u->vm->engine = this;
        u->curScene = -1;
        u->sceneTime = 0;
        u->loopTaskId = 0;
    }
}

// 把脚本单元和它负责的节点对上。切换场景后节点会被重建，id 变了，
// 所以这个函数要能反复调用：按名字重新查，查不到就把 actorId 清 0
// （表示当前场景里没有这个节点，它的 loop 会跳过）。
void Engine::bindUnitActors() {
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (u->actorName.empty() || !u->vm) { u->actorId = 0; continue; }
        Node* a = getActorByName(u->actorName);
        if (a) {
            u->actorId = a->id;
            if (a->script.empty()) a->script = u->path;
            if ((int)u->vm->globals.size() > GGS_ME_SLOT)
                u->vm->globals[GGS_ME_SLOT] = vHandle(u->actorId, H_ACTOR);
        } else {
            u->actorId = 0;
            if ((int)u->vm->globals.size() > GGS_ME_SLOT)
                u->vm->globals[GGS_ME_SLOT] = vNull();
        }
    }
}

// 节点 -> 脚本单元。一个脚本文件可以挂多个节点（files[].actors），
// 每个实例是一个独立 VM，所以这里按 actorId 反查，不能按文件名找。
int Engine::unitIndexOfNode(int nodeId) const {
    if (nodeId <= 0) return -1;
    for (size_t i = 0; i < units.size(); i++) {
        if (units[i] && units[i]->actorId == nodeId) return (int)i;
    }
    return -1;
}

// ---------------------------------------------------------------- 碰撞节点
// 「碰撞节点化」：type=="collision" 是个纯容器，它自己不改物理；
// 它下面的 type=="shape" 子节点才是真正的碰撞箱，挂到最近的祖先实体上。
// 好处是每个箱子在节点树里有名字、能单独选中拖动，命中时能精确说撞到哪一部分。
int Engine::shapeBodyOwner(int shapeNodeId) {
    Node* n = getNode(shapeNodeId);
    if (!n) return 0;
    int guard = 0;
    Node* p = getNode(n->parent);
    while (p && guard++ < 512) {
        if (p->type != "collision" && p->type != "shape") return p->id;
        if (p->id == 0) return 0;
        p = getNode(p->parent);
    }
    return 0;
}

// 把一个节点相对另一个节点的位置换算成「父空间坐标」（和 reparent 用的是同一套反算）
static void localInOwner(Engine& e, Node* n, Node* owner, double& lx, double& ly, double& la) {
    lx = n->x; ly = n->y; la = n->angle;
    if (!owner) return;
    double gx, gy, ga, gsx, gsy;
    e.nodeWorldTransform(n, gx, gy, ga, gsx, gsy);
    double px, py, pa, psx, psy;
    e.nodeWorldTransform(owner, px, py, pa, psx, psy);
    double rad = -pa * GGS_PI / 180.0;
    double dx = gx - px, dy = gy - py;
    lx = (dx * std::cos(rad) - dy * std::sin(rad)) / (std::fabs(psx) > 1e-6 ? psx : 1);
    ly = (dx * std::sin(rad) + dy * std::cos(rad)) / (std::fabs(psy) > 1e-6 ? psy : 1);
    la = ga - pa;
}

void Engine::resolveShapeNodes() {
    for (size_t i = 0; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n->alive || n->type != "shape" || n->shapeId) continue;
        int owner = shapeBodyOwner(n->id);
        if (owner <= 0) continue;                       // 没挂到实体下面，先不管
        ShapeKind k = (n->shapeKind == "circle") ? SHAPE_CIRCLE : SHAPE_RECT;
        Shape* sp = addShape(owner, k);
        if (!sp) continue;
        sp->shapeNode = n->id;
        sp->name = n->name.empty() ? "shape" : n->name;
        n->shapeId = sp->id;
    }
    syncShapeNodes();
}

void Engine::syncShapeNodes() {
    for (size_t i = 0; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n->alive || n->type != "shape") continue;
        if (!n->shapeId) continue;
        Shape* sp = getShape(n->shapeId);
        Node* owner = sp ? getNode(sp->node) : 0;
        if (!sp || !owner) { n->shapeId = 0; continue; }
        double lx, ly, la;
        localInOwner(*this, n, owner, lx, ly, la);
        sp->ox = lx;
        sp->oy = ly;
        sp->angle = la;
        sp->kind = (n->shapeKind == "circle") ? SHAPE_CIRCLE : SHAPE_RECT;
        if (sp->kind == SHAPE_CIRCLE) {
            double d = n->w > 0 ? n->w : (n->h > 0 ? n->h : 32);
            sp->r = d / 2;
            sp->w = d; sp->h = d;
        } else {
            sp->w = n->w > 0 ? n->w : 32;
            sp->h = n->h > 0 ? n->h : 32;
        }
        // area 类型的父节点：所有箱子一律只做触发
        bool parentIsArea = (owner->type == "area");
        sp->trigger = n->trigger || parentIsArea;
        sp->solid = parentIsArea ? false : (n->solid && !sp->trigger);
        sp->enabled = n->shapeOn;
        sp->layer = n->layer;
        sp->mask = n->mask;
        sp->name = n->name.empty() ? "shape" : n->name;
    }
    physDirty = true;
}


// ---------------------------------------------------------------- 动画节点
// type=="anim" 挂在某个节点下面，负责驱动那个节点的帧动画。
// 配置搬过去之后，父节点就像自己带了动画一样，脚本里 playAnim(角色, "run_up") 直接可用。
int Engine::playAnimOn(int nodeId, const std::string& name, bool restart) {
    Node* n = getNode(nodeId);
    if (!n) return -1;
    for (size_t i = 0; i < n->anims.size(); i++) {
        if (n->anims[i].name != name) continue;
        if ((int)i == n->animCur && !restart) return (int)i;
        n->animCur = (int)i;
        n->animPlaying = true;
        n->animTime = 0;
        n->animFrame = n->anims[i].from;
        n->animFPS = n->anims[i].fps;
        n->animLoop = n->anims[i].loop;
        return (int)i;
    }
    // 没有这个组：名字当成单帧动画处理（方便临时切一张图）
    return -1;
}

std::string Engine::animNameOf(int nodeId) const {
    Node* n = const_cast<Engine*>(this)->getNode(nodeId);
    if (!n || n->animCur < 0 || n->animCur >= (int)n->anims.size()) return "";
    return n->anims[n->animCur].name;
}

void Engine::resolveAnimNodes() {
    for (size_t i = 0; i < nodes.size(); i++) {
        Node* a = nodes[i];
        if (!a->alive || a->type != "anim") continue;
        Node* owner = getNode(a->parent);
        if (!owner || owner->id == 0) continue;
        a->animOwner = owner->id;
        // 图像与帧网格
        if (a->img >= 0) owner->img = a->img;
        if (a->animCols > 0) owner->animCols = a->animCols;
        if (a->animRows > 0) owner->animRows = a->animRows;
        // 「一串图片」模式
        if (!a->animImages.empty()) {
            owner->animImages = a->animImages;
            owner->img = a->animImages[0];
            owner->animCols = 1;
            owner->animRows = 1;
        }
        // 动画组
        if (!a->anims.empty()) {
            owner->anims = a->anims;
            int start = 0;
            for (size_t k = 0; k < owner->anims.size(); k++) {
                if (owner->anims[k].name == a->animAuto) { start = (int)k; break; }
            }
            owner->animCur = start;
            owner->animPlaying = true;
            owner->animTime = 0;
            owner->animFrame = owner->anims[start].from;
            owner->animFPS = owner->anims[start].fps;
            owner->animLoop = owner->anims[start].loop;
        }
        if (!a->animAuto.empty()) owner->animAuto = a->animAuto;
    }
}

// 每帧：帧区间推进 + autoAnim 按速度方向自动选组
void Engine::syncAnimNodes() {
    for (size_t i = 0; i < nodes.size(); i++) {
        Node* a = nodes[i];
        if (!a->alive || a->type != "anim") continue;
        Node* o = getNode(a->animOwner);
        if (!o) { a->animOwner = 0; continue; }
        // anim 节点上改了配置，实时同步到父节点（编辑器里拖就能看到效果）
        if (!a->anims.empty() && a->anims.size() != o->anims.size()) o->anims = a->anims;
        if (a->img >= 0 && o->img != a->img && a->animImages.empty()) o->img = a->img;
    }

    for (size_t i = 1; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n->alive || n->anims.empty()) continue;
        // 自动按移动方向选动画：run_right / run_left / run_up / run_down / run_idle
        if (!n->animAuto.empty()) {
            std::string p = n->animAuto;
            std::string want;
            double ax = std::fabs(n->vx), ay = std::fabs(n->vy);
            if (ax < 1 && ay < 1) want = p + "_idle";
            else if (ax >= ay) want = p + (n->vx > 0 ? "_right" : "_left");
            else want = p + (n->vy > 0 ? "_down" : "_up");
            bool ok = false;
            for (size_t k = 0; k < n->anims.size(); k++) if (n->anims[k].name == want) { ok = true; break; }
            if (ok && animNameOf(n->id) != want) playAnimOn(n->id, want, true);
        }
        if (!n->animPlaying) continue;
        if (n->animCur < 0 || n->animCur >= (int)n->anims.size()) continue;
        AnimClip& c = n->anims[n->animCur];
        int count = c.to - c.from + 1;
        if (count <= 0) continue;
        n->animFPS = c.fps;
        n->animLoop = c.loop;
        n->animTime += dt;
        int f = c.from + (int)(n->animTime * (c.fps > 0 ? c.fps : 8));
        if (c.loop) {
            f = c.from + ((f - c.from) % count + count) % count;
        } else {
            if (f > c.to) { f = c.to; n->animPlaying = false; }
        }
        n->animFrame = f;
    }
}


// ---------------------------------------------------------------- 瓦片地图
// 数据是行优先的一维数组，0 表示空。渲染按图集切块贴；碰撞按「实心图块」生成，
// 同一行相邻的实心块会合并成一个长方体，避免一张地图几百个碰撞箱。
int Engine::tileIndexOf(int mapNodeId, int col, int row) const {
    Node* n = const_cast<Engine*>(this)->getNode(mapNodeId);
    if (!n || n->tileCols <= 0 || n->tileRows <= 0) return 0;
    if (col < 0 || row < 0 || col >= n->tileCols || row >= n->tileRows) return 0;
    size_t k = (size_t)row * n->tileCols + col;
    if (k >= n->tiles.size()) return 0;
    return n->tiles[k];
}

void Engine::rebuildTileShapes(int mapNodeId) {
    Node* n = getNode(mapNodeId);
    if (!n || n->type != "tilemap") return;
    // 先摘掉上一次生成的箱子（只删自己生成的，别动用户手加的）
    for (size_t i = n->shapes.size(); i > 0; i--) {
        int sid = n->shapes[i - 1];
        Shape* sp = getShape(sid);
        if (sp && sp->shapeNode == -1) {          // -1 = 瓦片自动生成的标记
            removeShape(sid);
        }
    }
    if (n->solidTiles.empty() || n->tileCols <= 0 || n->tileRows <= 0) return;

    double halfW = n->tileCols * n->tileW / 2.0;
    double halfH = n->tileRows * n->tileH / 2.0;
    for (int r = 0; r < n->tileRows; r++) {
        int c = 0;
        while (c < n->tileCols) {
            int idx = tileIndexOf(mapNodeId, c, r);
            bool solid = false;
            for (size_t k = 0; k < n->solidTiles.size(); k++)
                if (n->solidTiles[k] == idx && idx > 0) { solid = true; break; }
            if (!solid) { c++; continue; }
            int start = c;
            while (c + 1 < n->tileCols) {
                int nx = tileIndexOf(mapNodeId, c + 1, r);
                bool ns = false;
                for (size_t k = 0; k < n->solidTiles.size(); k++)
                    if (n->solidTiles[k] == nx && nx > 0) { ns = true; break; }
                if (!ns) break;
                c++;
            }
            int len = c - start + 1;
            Shape* sp = addShape(n->id, SHAPE_RECT);
            if (sp) {
                sp->name = "tile_" + std::to_string(r) + "_" + std::to_string(start);
                sp->shapeNode = -1;                // 标记：瓦片自动生成
                sp->w = len * n->tileW;
                sp->h = n->tileH;
                sp->ox = -halfW + (start * n->tileW) + sp->w / 2;
                sp->oy = -halfH + (r * n->tileH) + sp->h / 2;
                sp->solid = true;
                sp->trigger = false;
                sp->layer = 1;
                sp->mask = 0x7FFFFFFF;
            }
            c++;
        }
    }
    physDirty = true;
}

void Engine::resolveTilemapNodes() {
    for (size_t i = 0; i < nodes.size(); i++) {
        Node* n = nodes[i];
        if (!n->alive || n->type != "tilemap") continue;
        if (n->tileSet >= 0 && n->tileSet < (int)images.size() && images[n->tileSet]) {
            Image* im = images[n->tileSet];
            if (n->tileW > 0) n->sheetCols = im->w / (int)n->tileW;
            if (n->sheetCols < 1) n->sheetCols = 1;
        }
        if (n->tileCols > 0 && n->tileRows > 0) {
            n->w = n->tileCols * n->tileW;
            n->h = n->tileRows * n->tileH;
            size_t want = (size_t)n->tileCols * n->tileRows;
            if (n->tiles.size() < want) n->tiles.resize(want, 0);
        }
        rebuildTileShapes(n->id);
    }
}

ScriptUnit* Engine::unitOfNode(int nodeId) {
    int i = unitIndexOfNode(nodeId);
    return i < 0 ? 0 : units[i];
}

void Engine::spawnTaskIn(int uidx, int fidx, std::vector<Value>& args) {
    if (uidx < 0 || uidx >= (int)units.size()) return;
    ScriptUnit* u = units[uidx];
    if (!u->vm) return;
    int save = activeUnit;
    activeUnit = uidx;
    u->vm->spawnFunc(fidx, args, false);
    activeUnit = save;
}

int Engine::findSceneFunc(const std::string& fnName) {
    ScriptUnit& u = unit();
    if (u.curScene >= 0 && u.curScene < (int)u.scenes.size()) {
        int i = u.chunk.findFunc("scene$" + u.scenes[u.curScene] + "$" + fnName);
        if (i >= 0) return i;
    }
    return u.chunk.findFunc(fnName);
}

// 切换场景：优先场景文件，找不到再走脚本里的 scene 块
void Engine::goScene(const std::string& name) {
    if (name.empty()) return;
    std::string err;
    if (loadScene(name, err)) {
        sceneName = name;
        return;
    }
    ScriptUnit& u = unit();
    int idx = -1;
    for (size_t i = 0; i < u.scenes.size(); i++) if (u.scenes[i] == name) { idx = (int)i; break; }
    if (idx < 0) { setError("找不到场景 '" + name + "'（既没有 " + name + ".scene，脚本里也没有这个 scene 块）"); return; }
    u.vm->killAll();
    u.loopTaskId = 0;
    u.curScene = idx;
    u.sceneTime = 0;
    sceneName = name;
    int fi = u.chunk.findFunc("scene$" + name + "$setup");
    if (fi >= 0) { std::vector<Value> a; spawnTask(fi, a); }
}

void Engine::applyPendingScene() {
    bool any = false;
    for (size_t i = 0; i < units.size(); i++)
        if (units[i] && !units[i]->pendingScene.empty()) any = true;
    if (!any) return;
    // 换场景会重建节点，旧任务里存的节点句柄会失效，先统一清掉所有任务，
    // 让每个脚本从新场景的 loop 重新开始（全局数据用 setShared 保留）。
    for (size_t i = 0; i < units.size(); i++) {
        if (!units[i] || !units[i]->vm) continue;
        units[i]->vm->killAll();
        units[i]->loopTaskId = 0;
        units[i]->sceneTime = 0;
    }
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (u->pendingScene.empty()) continue;
        std::string nm = u->pendingScene;
        u->pendingScene.clear();
        int save = activeUnit;
        activeUnit = (int)i;
        goScene(nm);
        activeUnit = save;
    }
    // 新场景里的节点是重建的，挂在它们身上的脚本要重新 setup
    // （重新注册碰撞回调、重新读 tag/初始坐标），相当于节点的「重新就绪」。
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (!u->compiled || !u->vm || u->actorId == 0) continue;
        Node* a = getNode(u->actorId);
        if (!a || !a->fromScene) continue;
        int si = u->chunk.findFunc("setup");
        if (si < 0) continue;
        int save = activeUnit;
        activeUnit = (int)i;
        std::vector<Value> noargs;
        spawnTask(si, noargs);
        u->vm->runFrame();
        activeUnit = save;
    }
}

void Engine::spawnTask(int fidx, std::vector<Value>& args) {
    if (!units.empty()) curVM().spawnFunc(fidx, args, false);
}

int Engine::callFunc(const std::string& name) {
    int fi = findSceneFunc(name);
    if (fi < 0) return -1;
    std::vector<Value> a;
    spawnTask(fi, a);
    return fi;
}

void Engine::start() {
    if (!compiled || units.empty()) return;
    initVMs();
    running = true;
    if (fb.w <= 0) {
        fbInit(fb, winW > 0 ? winW : 800, winH > 0 ? winH : 600);
        // 内存受限平台（ESP32）fbInit 可能等比缩小画布，逻辑坐标需跟随，否则画面错位
        winW = fb.w;
        winH = fb.h;
    }
    if (!createdNow) {
        if (halInit(fb.w, fb.h, title.c_str())) {
            createdNow = true;
            created = !halIsHeadless();
        }
    }
    startTime = fixedDt >= 0 ? 0 : halNow();
    now = startTime;
    vTime = startTime;

    bindUnitActors();

    // 启动场景：在脚本跑起来之前把节点树搭好，脚本里就能直接 findNode
    if (!pendingSceneName.empty()) {
        std::string serr;
        if (!loadScene(pendingSceneName, serr)) setError("启动场景加载失败：" + serr);
        pendingSceneName.clear();
    }

    // 第一轮：只跑各单元的 __init（全局变量初始化）。
    // 放在所有 setup 之前，这样任何一个 setup 里 callOn 别的节点时，
    // 对方的状态已经就绪，不会读到还没初始化的全局变量。
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (!u->compiled || !u->vm) continue;
        activeUnit = (int)i;
        if (!u->actorName.empty() && u->actorId) {
            if ((int)u->vm->globals.size() > GGS_ME_SLOT)
                u->vm->globals[GGS_ME_SLOT] = vHandle(u->actorId, H_ACTOR);
        }
        u->curScene = u->scenes.empty() ? -1 : 0;
        u->vm->now = 0;
        int ii = u->chunk.findFunc("__init");
        if (ii >= 0) { std::vector<Value> a; spawnTask(ii, a); u->vm->runFrame(); }
    }

    // 第二轮：setup / 场景 setup
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (!u->compiled || !u->vm) continue;
        // 绑的节点不在当前场景（比如野外的史莱姆，启动场景是城镇）：不跑它的 setup
        if (!u->actorName.empty() && u->actorId == 0) continue;
        activeUnit = (int)i;

        int si = u->chunk.findFunc("setup");
        if (si >= 0) { std::vector<Value> a; spawnTask(si, a); u->vm->runFrame(); }

        if (!u->pendingScene.empty()) {
            std::string nm = u->pendingScene;
            u->pendingScene.clear();
            goScene(nm);
            u->vm->runFrame();
        } else if (u->curScene >= 0) {
            int fi = u->chunk.findFunc("scene$" + u->scenes[u->curScene] + "$setup");
            if (fi >= 0) { std::vector<Value> a; spawnTask(fi, a); u->vm->runFrame(); }
        }
        if (!u->vm->err.empty()) {
            u->error = u->vm->err;
            if (scriptError.empty()) {
                std::string msg = u->path.empty() ? u->vm->err : (u->path + "：" + u->vm->err);
                setError(msg);
            }
        }
    }
    activeUnit = 0;

    if (!halIsHeadless()) {
        if (halAudioStart(44100, 2, audioFillStatic, this)) audioOn = true;
    }
    created = !halIsHeadless();
}

int Engine::addImage(Image* img, const std::string& path) {
    images.push_back(img);
    int idx = (int)images.size() - 1;
    if (!path.empty()) imageCache[path] = idx;
    return idx;
}

int Engine::loadImageCached(const std::string& path) {
    std::map<std::string, int>::iterator it = imageCache.find(path);
    if (it != imageCache.end()) return it->second;
    Image* img = ggsLoadImageFile(path);
    if (!img) return -1;
    return addImage(img, path);
}

int Engine::loadClipCached(const std::string& path) {
    std::map<std::string, int>::iterator it = clipCache.find(path);
    if (it != clipCache.end()) return it->second;
    AudioClip* c = ggsLoadWav(path);
    if (!c) return -1;
    clips.push_back(c);
    int idx = (int)clips.size() - 1;
    clipCache[path] = idx;
    return idx;
}

int Engine::addTimer(double interval, bool repeat, Value fn) {
    TimerEv t;
    t.interval = interval < 0.001 ? 0.001 : interval;
    t.next = now + t.interval;
    t.repeat = repeat;
    t.fn = fn;
    t.unit = activeUnit;
    timers.push_back(t);
    return (int)timers.size() - 1;
}

void Engine::updateTimers() {
    for (size_t i = 0; i < timers.size(); i++) {
        TimerEv& t = timers[i];
        if (!t.alive) continue;
        if (now < t.next) continue;
        if (t.repeat) t.next = now + t.interval;
        else t.alive = false;
        if (t.fn.t == V_FUNC) {
            std::vector<Value> a;
            spawnTaskIn(t.unit, (int)t.fn.n, a);
        }
    }
    for (size_t i = 0; i < timers.size();) {
        if (!timers[i].alive) timers.erase(timers.begin() + i);
        else i++;
    }
}

void Engine::updateTweens() {
    for (size_t i = 0; i < tweens.size(); i++) {
        TweenEv& tw = tweens[i];
        if (!tw.alive) continue;
        Node* a = getNode(tw.nodeId);
        if (!a) { tw.alive = false; continue; }
        tw.t += dt;
        double k = tw.dur <= 0 ? 1.0 : clampd(tw.t / tw.dur, 0, 1);
        double e = k;
        switch (tw.ease) {
            case 1: e = k * k; break;
            case 2: e = k * (2 - k); break;
            case 3: e = k < 0.5 ? 2 * k * k : -1 + (4 - 2 * k) * k; break;
            case 4: { double inv = 1 - k; e = 1 - inv * inv * inv; break; }
            default: break;
        }
        double v = tw.from + (tw.to - tw.from) * e;
        switch (tw.field) {
            case 0: a->x = v; break;
            case 1: a->y = v; break;
            case 2: a->angle = v; break;
            case 3: a->alpha = v; break;
            case 4: a->sx = v; a->sy = v; break;
            case 5: a->w = v; break;
            case 6: a->h = v; break;
        }
        if (k >= 1) {
            tw.alive = false;
            if (tw.onDone.t == V_FUNC) { std::vector<Value> aa; spawnTaskIn(tw.unit, (int)tw.onDone.n, aa); }
        }
    }
    for (size_t i = 0; i < tweens.size();) {
        if (!tweens[i].alive) tweens.erase(tweens.begin() + i);
        else i++;
    }
}

void Engine::updateParticles() {
    for (size_t i = 0; i < particles.size(); i++) {
        Particle& p = particles[i];
        if (!p.alive) continue;
        p.life -= dt;
        if (p.life <= 0) { p.alive = false; continue; }
        p.vy += p.gravity * dt;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
    }
    for (size_t i = 0; i < particles.size();) {
        if (!particles[i].alive) particles.erase(particles.begin() + i);
        else i++;
    }
}

// ---------------------------------------------------------------- 主循环
void Engine::frame() {
    double t;
    if (fixedDt >= 0) {
        vTime += fixedDt;
        t = vTime;
        dt = fixedDt;
    } else {
        t = halNow();
        dt = t - now;
    }
    if (dt < 0) dt = 0;
    if (dt > 0.1) dt = 0.1;
    now = t;
    if (paused) return;
    double sdt = dt * timeScale;
    if (sdt > 0.1) sdt = 0.1;
    dt = sdt;

    if (!running) { now = t; return; }

    applyPendingScene();

    processInputEvents();
    updateTimers();
    updateNodes();
    syncShapeNodes();          // shape 节点动了，碰撞箱跟着动
    syncAnimNodes();           // anim 节点推进父节点帧动画
    updatePhysics();
    updateTweens();
    updateParticles();
    updateCamera();
    if (shakeTime > 0) shakeTime -= dt;

    clearedThisFrame = false;
    if (autoClear) {
        fbClear(fb, bgColor);
        clearedThisFrame = true;
    }
    if (bgImage >= 0) drawBackground();

    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (!u->compiled || !u->vm) continue;
        // 绑了节点但当前场景里没有它（比如城里的大门，在野外场景不存在）：这一帧不跑
        if (!u->actorName.empty() && u->actorId == 0) continue;
        activeUnit = (int)i;
        u->sceneTime += dt;
        u->vm->now = now;
        u->vm->dt = dt;
        Task* lt = u->loopTaskId ? u->vm->findTask(u->loopTaskId) : 0;
        if (!lt || lt->state == TS_DONE || lt->state == TS_ERROR) {
            int fi = findSceneFunc("loop");
            if (fi >= 0) {
                std::vector<Value> a;
                Task* nt = u->vm->spawnFunc(fi, a, false);
                u->loopTaskId = nt ? nt->id : 0;
            } else u->loopTaskId = 0;
        }
        u->vm->runFrame();
        if (!u->vm->err.empty()) {
            if (u->error.empty()) {
                u->error = u->vm->err;
                if (scriptError.empty()) {
                    std::string msg = u->path.empty() ? u->vm->err : (u->path + "：" + u->vm->err);
                    setError(msg);
                }
            }
        }
    }
    activeUnit = 0;

    drawTree();
    if (debugShapes) drawDebugShapes();
    drawParticles();
    flushOverlay();
    dispatchBodyEvents();
    runCollisionEvents();

    frameCount++;
}

void Engine::shutdown() {
    for (size_t i = 0; i < units.size(); i++)
        if (units[i]->vm) units[i]->vm->killAll();
    halAudioStop();
    audioOn = false;
}

// ---------------------------------------------------------------- 场景文件
void Engine::clearSceneNodes() {
    Node* root = getNode(0);
    if (!root) return;
    std::vector<int> kids = root->children;
    for (size_t i = 0; i < kids.size(); i++) {
        Node* n = getNode(kids[i]);
        if (n && n->fromScene) removeNode(kids[i]);
    }
    contacts.clear();
    contactsPrev.clear();
}

void Engine::callSceneHook(const std::string& hook) {
    for (size_t i = 0; i < units.size(); i++) {
        ScriptUnit* u = units[i];
        if (!u->compiled || !u->vm) continue;
        std::string fn = "scene$" + sceneName + "$" + hook;
        int fi = u->chunk.findFunc(fn);
        if (fi < 0) continue;
        int save = activeUnit;
        activeUnit = (int)i;
        std::vector<Value> a;
        spawnTask(fi, a);
        activeUnit = save;
    }
}

// 从 JSON 递归建节点
static bool buildNodesFromJson(Engine& e, const JVal& arr, int parent, std::string& err, int depth, bool fromScene) {
    if (!arr.isArr()) return true;
    if (depth > 8) { err = "场景嵌套太深（最多 8 层）"; return false; }
    for (int i = 0; i < arr.size(); i++) {
        const JVal& o = arr.at(i);
        if (!o.isObj()) continue;
        std::string type = o.str("type", "actor");
        std::string name = o.str("name", "");
        Node* n = e.addNode(type, name, parent);
        if (!n) continue;
        n->fromScene = fromScene;
        n->x = o.num("x", 0);
        n->y = o.num("y", 0);
        n->angle = o.num("angle", 0);
        n->z = (int)o.num("z", 0);
        n->alpha = o.num("alpha", 1);
        n->visible = o.boolean("visible", true);
        n->tag = o.str("tag");
        n->body = o.str("body");
        n->speed = o.num("speed", n->speed);
        n->mass = o.num("mass", 1);
        n->restitution = o.num("restitution", 0);
        n->friction = o.num("friction", 0.2);
        n->gravityScale = o.num("gravityScale", 1);
        n->fixedScreen = o.boolean("fixedScreen", false);
        n->script = o.str("script");
        // ---- 瓦片地图（type=="tilemap"）----
        if (type == "tilemap") {
            std::string ts = o.str("tileset");
            if (!ts.empty()) {
                n->tileSet = e.loadImageCached(ts);
                if (n->tileSet < 0) { err = "找不到图集：" + ts; return false; }
            }
            n->tileW = o.num("tileW", 32);
            n->tileH = o.num("tileH", 32);
            n->tileCols = (int)o.num("cols", 0);
            n->tileRows = (int)o.num("rows", 0);
            const JVal* st = o.get("solidTiles");
            if (st && st->isArr()) for (int k = 0; k < st->size(); k++) n->solidTiles.push_back((int)st->at(k).n);
            const JVal* dd = o.get("data");
            if (dd && dd->isArr()) for (int k = 0; k < dd->size(); k++) n->tiles.push_back((int)dd->at(k).n);
            if (n->tileCols > 0 && n->tileRows > 0) {
                n->w = n->tileCols * n->tileW;
                n->h = n->tileRows * n->tileH;
            }
        }
        // ---- 动画节点（type=="anim"）----
        if (type == "anim") {
            n->animCols = o.num("cols", 1);
            n->animRows = o.num("rows", 1);
            n->animFPS = o.num("fps", 8);
            n->animAuto = o.str("auto");
            const JVal* fr = o.get("frames");
            if (fr && fr->isArr()) n->animCount = fr->size();
            const JVal* list = o.get("images");      // 一串图片模式
            if (list && list->isArr()) {
                for (int k = 0; k < list->size(); k++) {
                    if (list->at(k).t != JVal::STR) continue;
                    int id = e.loadImageCached(list->at(k).s);
                    if (id >= 0) n->animImages.push_back(id);
                }
                if (!n->animImages.empty()) { n->img = n->animImages[0]; n->animCount = (int)n->animImages.size(); }
            }
            const JVal* an = o.get("anims");
            if (an && an->isArr()) {
                for (int k = 0; k < an->size(); k++) {
                    const JVal& c = an->at(k);
                    if (!c.isObj()) continue;
                    AnimClip cp;
                    cp.name = c.str("name", "idle");
                    cp.from = (int)c.num("from", 0);
                    cp.to = (int)c.num("to", cp.from);
                    cp.fps = c.num("fps", n->animFPS);
                    cp.loop = c.boolean("loop", true);
                    n->anims.push_back(cp);
                }
                if (!n->anims.empty()) n->animCount = n->anims[n->anims.size() - 1].to + 1;
                if (n->animAuto.empty()) n->animAuto = "";
            }
            if (!n->anims.empty() && n->animAuto.empty()) {
                // 没写 auto 时，默认播第一组
                n->animCur = 0;
            }
        }
        // ---- 碰撞箱节点（type=="shape"）----
        if (type == "shape") {
            n->shapeKind = o.str("kind", "rect");
            n->trigger = o.boolean("trigger", false);
            n->solid = o.boolean("solid", true);
            n->layer = (int)o.num("layer", 1);
            n->mask = (int)o.num("mask", 0x7FFFFFFF);
            n->shapeOn = o.boolean("enabled", true);
            if (n->w <= 0) n->w = 32;
            if (n->h <= 0) n->h = n->w;
            const JVal* rv = o.get("r");
            if (rv && rv->isNum() && rv->n > 0) { n->w = rv->n * 2; n->h = n->w; }
        }
        const JVal* sc = o.get("scale");
        if (sc && sc->isNum()) { n->sx = sc->n; n->sy = sc->n; }
        const JVal* wv = o.get("w");
        if (wv && wv->isNum()) n->w = wv->n;
        const JVal* hv = o.get("h");
        if (hv && hv->isNum()) n->h = hv->n;
        std::string imgp = o.str("image");
        if (!imgp.empty()) {
            int img = e.loadImageCached(imgp);
            if (img >= 0) {
                n->img = img;
                if (!wv) n->w = e.images[img]->w;
                if (!hv) n->h = e.images[img]->h;
            } else {
                err = "找不到图片：" + imgp;
                return false;
            }
        }
        if (type == "label") {
            n->text = o.str("text");
            n->textSize = o.num("textSize", 16);
            const JVal* tc = o.get("textColor");
            if (tc && tc->isArr() && tc->size() >= 3) {
                n->textColor = rgba((int)tc->at(0).n, (int)tc->at(1).n, (int)tc->at(2).n, 255);
            } else if (tc && tc->isNum()) {
                n->textColor = (uint32_t)tc->n;
            } else if (tc && tc->t == JVal::STR) {
                // 编辑器里填的是 "#rrggbb" / "0xrrggbb" / "r,g,b"
                std::string cs = tc->s;
                uint32_t v = 0;
                if (cs.size() > 1 && cs[0] == '#') v = (uint32_t)strtoul(cs.c_str() + 1, 0, 16);
                else if (cs.size() > 2 && cs[0] == '0' && (cs[1] == 'x' || cs[1] == 'X'))
                    v = (uint32_t)strtoul(cs.c_str() + 2, 0, 16);
                else if (cs.find(',') != std::string::npos) {
                    int r = 255, g = 255, b = 255;
                    if (sscanf(cs.c_str(), "%d,%d,%d", &r, &g, &b) >= 3)
                        v = rgba(r, g, b, 255);
                    else v = 0xFFFFFFFF;
                } else v = (uint32_t)strtoul(cs.c_str(), 0, 0);
                n->textColor = rgba((v >> 16) & 255, (v >> 8) & 255, v & 255, 255);
            }
        }
        // 色块颜色：场景里的地板/墙/树/门都用它上色
        const JVal* fc = o.get("color");
        if (fc) {
            uint32_t c = 0;
            if (fc->isArr() && fc->size() >= 3) {
                int ca = fc->size() >= 4 ? (int)fc->at(3).n : 255;
                c = rgba((int)fc->at(0).n, (int)fc->at(1).n, (int)fc->at(2).n, ca);
            } else if (fc->isNum()) {
                c = (uint32_t)fc->n;
                if ((c >> 24) == 0) c |= 0xFF000000u;
            } else if (fc->t == JVal::STR) {
                std::string cs = fc->s;
                uint32_t v = 0;
                if (!cs.empty() && cs[0] == '#') v = (uint32_t)strtoul(cs.c_str() + 1, 0, 16);
                else if (cs.size() > 2 && cs[0] == '0' && (cs[1] == 'x' || cs[1] == 'X'))
                    v = (uint32_t)strtoul(cs.c_str() + 2, 0, 16);
                else v = (uint32_t)strtoul(cs.c_str(), 0, 0);
                c = rgba((v >> 16) & 255, (v >> 8) & 255, v & 255, 255);
            }
            n->fillColor = c;
        }
        int layer = (int)o.num("layer", 1);
        // 形状
        const JVal* shp = o.get("shapes");
        if (shp && shp->isArr()) {
            for (int k = 0; k < shp->size(); k++) {
                const JVal& s = shp->at(k);
                std::string kind = s.str("kind", "rect");
                Shape* sp = e.addShape(n->id, kind == "circle" ? SHAPE_CIRCLE : SHAPE_RECT);
                if (!sp) continue;
                sp->name = s.str("name", "shape");
                sp->ox = s.num("ox", 0);
                sp->oy = s.num("oy", 0);
                sp->w = s.num("w", n->w > 0 ? n->w : 32);
                sp->h = s.num("h", n->h > 0 ? n->h : 32);
                sp->r = s.num("r", (n->w > 0 ? n->w : 32) / 2);
                sp->angle = s.num("angle", 0);
                sp->enabled = s.boolean("enabled", true);
                sp->trigger = s.boolean("trigger", type == "area");
                sp->solid = s.boolean("solid", !sp->trigger);
                sp->layer = (int)s.num("layer", layer);
                sp->mask = (int)s.num("mask", 0x7FFFFFFF);
            }
        }
        // 内嵌另一个场景文件
        std::string sub = o.str("scene");
        if (!sub.empty()) {
            std::string text;
            std::string p1 = "scenes/" + sub + ".scene";
            std::string p2 = sub + ".scene";
            if (e.readFile(p1, text) || e.readFile(p2, text)) {
                JVal subRoot;
                std::string e2;
                if (jsonParse(text, subRoot, e2)) {
                    const JVal* sarr = subRoot.get("nodes");
                    if (sarr) buildNodesFromJson(e, *sarr, n->id, e2, depth + 1, true);
                }
            }
        }
        const JVal* ch = o.get("children");
        if (ch && ch->isArr()) {
            if (!buildNodesFromJson(e, *ch, n->id, err, depth + 1, fromScene)) return false;
        }
    }
    return true;
}

bool Engine::instantiateSceneJson(const std::string& text, int parent, std::string& err, int* outRoot) {
    JVal root;
    if (!jsonParse(text, root, err)) return false;
    const JVal* arr = root.get("nodes");
    if (!arr) { err = "场景文件里没有 nodes"; return false; }
    if (!buildNodesFromJson(*this, *arr, parent, err, 0, true)) return false;
    resolveShapeNodes();
    resolveAnimNodes();
    resolveTilemapNodes();
    if (outRoot) *outRoot = parent;
    return true;
}

bool Engine::buildNodesFromProject(const std::string& jsonText, const char* key, int parent, std::string& err) {
    JVal root;
    if (!jsonParse(jsonText, root, err)) return false;
    const JVal* arr = root.get(key);
    if (!arr || !arr->isArr()) return true;   // 没有这个键就当没节点
    if (!buildNodesFromJson(*this, *arr, parent, err, 0, false)) return false;
    resolveShapeNodes();
    resolveAnimNodes();
    resolveTilemapNodes();
    return true;
}

bool Engine::loadScene(const std::string& name, std::string& err) {
    if (name.empty()) { err = "场景名为空"; return false; }
    std::string text;
    std::string p1 = "scenes/" + name + ".scene";
    std::string p2 = name + ".scene";
    std::string used;
    if (readFile(p1, text)) used = p1;
    else if (readFile(p2, text)) used = p2;
    else return false;

    clearSceneNodes();
    sceneName = name;
    sceneFile = used;
    if (!instantiateSceneJson(text, 0, err, 0)) return false;
    // 场景里的节点是新建的，重新把脚本单元绑到同名节点上（me 跟着更新）
    bindUnitActors();
    callSceneHook("enter");
    callSceneHook("setup");
    return true;
}

bool Engine::readFile(const std::string& path, std::string& out) {
    if (ggsFileReader) return ggsFileReader(path, out);
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[8192];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

void Engine::autoSpawnName(const std::string& fn) {
    int fi = findSceneFunc(fn);
    if (fi >= 0) { std::vector<Value> a; spawnTask(fi, a); }
}

void Engine::triggerCollision(int a, int b, Value fn) {
    CollisionEv ev;
    ev.a = a; ev.b = b; ev.fn = fn; ev.prev = false; ev.unit = activeUnit;
    collisionEvents.push_back(ev);
}

// ---------------------------------------------------------------- 键位解析
static bool isAllDigits(const std::string& s) {
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

static bool anyOfDown(const std::vector<int>& v, const bool* down) {
    for (size_t i = 0; i < v.size(); i++) {
        int c = v[i];
        if (c > 0 && c < 256 && down[c]) return true;
    }
    return false;
}

const KeyBind* Engine::findBind(const std::string& action) const {
    for (size_t i = 0; i < keyBinds.size(); i++)
        if (keyBinds[i].action == action) return &keyBinds[i];
    return 0;
}

int Engine::keyResolveAll(const std::string& name, std::vector<int>& out) {
    out.clear();
    if (isAllDigits(name)) {
        int c = atoi(name.c_str());
        if (c > 0 && c < 256) { out.push_back(c); return 1; }
        return 0;
    }
    const KeyBind* b = findBind(name);
    if (b) {
        for (size_t i = 0; i < b->codes.size(); i++)
            if (b->codes[i] > 0 && b->codes[i] < 256) out.push_back(b->codes[i]);
        return (int)out.size();
    }
    int c = halKeyFromName(name.c_str());
    if (c > 0) { out.push_back(c); return 1; }
    return 0;
}

int Engine::keyResolve(const std::string& name) {
    std::vector<int> v;
    keyResolveAll(name, v);
    return v.empty() ? 0 : v[0];
}

bool Engine::keyIsDown(const std::string& name) {
    std::vector<int> codes;
    if (!keyResolveAll(name, codes)) return false;
    return anyOfDown(codes, halInput().keyDown);
}

bool Engine::keyWasPressed(const std::string& name) {
    std::vector<int> codes;
    if (!keyResolveAll(name, codes)) return false;
    return anyOfDown(codes, halInput().keyPressed);
}

void Engine::setBind(const std::string& action, const std::vector<int>& codes) {
    for (size_t i = 0; i < keyBinds.size(); i++) {
        if (keyBinds[i].action == action) { keyBinds[i].codes = codes; return; }
    }
    KeyBind b;
    b.action = action;
    b.codes = codes;
    keyBinds.push_back(b);
}

bool Engine::removeBind(const std::string& action) {
    for (size_t i = 0; i < keyBinds.size(); i++) {
        if (keyBinds[i].action == action) { keyBinds.erase(keyBinds.begin() + i); return true; }
    }
    return false;
}

bool Engine::saveKeyMap(const std::string& path, std::string& err) {
    std::string p = halUserPath(path);
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) { err = "无法写入键位文件：" + path; return false; }
    for (size_t i = 0; i < keyBinds.size(); i++) {
        fprintf(f, "%s=", keyBinds[i].action.c_str());
        for (size_t j = 0; j < keyBinds[i].codes.size(); j++) {
            if (j) fprintf(f, ",");
            const char* nm = halKeyName(keyBinds[i].codes[j]);
            if (nm && *nm) fprintf(f, "%s", nm);
            else fprintf(f, "%d", keyBinds[i].codes[j]);
        }
        fprintf(f, "\n");
    }
    fclose(f);
    return true;
}

bool Engine::loadKeyMap(const std::string& path, std::string& err) {
    std::string src;
    FILE* f = fopen(halUserPath(path).c_str(), "rb");
    if (f) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) src.append(buf, n);
        fclose(f);
    } else if (ggsFileReader) {
        if (!ggsFileReader(path, src)) { err = "找不到键位文件：" + path; return false; }
    } else {
        err = "找不到键位文件：" + path;
        return false;
    }

    keyBinds.clear();
    size_t pos = 0;
    while (pos < src.size()) {
        size_t e = src.find('\n', pos);
        std::string line = src.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
        pos = (e == std::string::npos) ? src.size() : e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string action = line.substr(0, eq);
        std::string list = line.substr(eq + 1);
        std::vector<int> codes;
        size_t p = 0;
        while (true) {
            size_t c = list.find(',', p);
            std::string one = list.substr(p, c == std::string::npos ? std::string::npos : c - p);
            while (!one.empty() && (one[0] == ' ' || one[0] == '\t')) one.erase(0, 1);
            while (!one.empty() && (one[one.size() - 1] == ' ' || one[one.size() - 1] == '\t')) one.erase(one.size() - 1);
            if (!one.empty()) {
                int code = isAllDigits(one) ? atoi(one.c_str()) : halKeyFromName(one.c_str());
                if (code > 0 && code < 256) codes.push_back(code);
            }
            if (c == std::string::npos) break;
            p = c + 1;
        }
        if (!codes.empty()) setBind(action, codes);
    }
    return true;
}

// ---------------------------------------------------------------- 音频
bool ggsLoadWavFile(const std::string& path, AudioClip& out) {
    std::string data;
    if (ggsFileReader) { if (!ggsFileReader(path, data)) return false; }
    else {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        char buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);
        fclose(f);
    }
    if (data.size() < 44) return false;
    if (memcmp(data.data(), "RIFF", 4) != 0 || memcmp(data.data() + 8, "WAVE", 4) != 0) return false;
    size_t p = 12;
    int fmt = 0, ch = 2, rate = 44100, bits = 16;
    const unsigned char* pcm = 0;
    size_t pcmLen = 0;
    while (p + 8 <= data.size()) {
        char id[5] = {0};
        memcpy(id, data.data() + p, 4);
        unsigned sz = (unsigned char)data[p + 4] | ((unsigned char)data[p + 5] << 8) |
                      ((unsigned char)data[p + 6] << 16) | ((unsigned char)data[p + 7] << 24);
        size_t dpos = p + 8;
        if (dpos + sz > data.size()) break;
        if (strcmp(id, "fmt ") == 0 && sz >= 16) {
            const unsigned char* d = (const unsigned char*)data.data() + dpos;
            fmt = d[0] | (d[1] << 8);
            ch = d[2] | (d[3] << 8);
            rate = d[4] | (d[5] << 8) | (d[6] << 16) | (d[7] << 24);
            bits = d[14] | (d[15] << 8);
        } else if (strcmp(id, "data") == 0) {
            pcm = (const unsigned char*)data.data() + dpos;
            pcmLen = sz;
        }
        p += 8 + sz + (sz & 1);
    }
    if (!pcm || fmt != 1 || ch < 1 || bits < 8) return false;
    int bytes = bits / 8;
    size_t frames = pcmLen / (bytes * ch);
    out.srcChannels = ch;
    out.srcRate = rate;
    out.pcm.resize(frames * 2);
    for (size_t i = 0; i < frames; i++) {
        short s[2] = {0, 0};
        for (int c = 0; c < ch && c < 2; c++) {
            const unsigned char* q = pcm + (i * ch + c) * bytes;
            if (bits == 8) s[c] = (short)(((int)q[0] - 128) * 256);
            else if (bits == 16) s[c] = (short)(q[0] | (q[1] << 8));
            else if (bits == 24) s[c] = (short)((q[1] | (q[2] << 8)));
            else s[c] = (short)(q[2] | (q[3] << 8));
        }
        if (ch == 1) s[1] = s[0];
        out.pcm[i * 2] = s[0];
        out.pcm[i * 2 + 1] = s[1];
    }
    out.length = (double)frames / (double)rate;
    out.path = path;
    return true;
}

AudioClip* ggsLoadWav(const std::string& path) {
    AudioClip* c = new AudioClip();
    if (!ggsLoadWavFile(path, *c)) { delete c; return 0; }
    return c;
}

static double gMusicPos = 0;
static std::vector<int> gSfxIdx;
static std::vector<double> gSfxPos, gSfxVol;

void Engine::audioFillStatic(short* buf, int frames, void* ud) {
    Engine* e = (Engine*)ud;
    e->audioFill(buf, frames);
}

void Engine::audioFill(short* buf, int frames) {
    halAudioLock();
    memset(buf, 0, sizeof(short) * frames * 2);
    if (musicHandle >= 0 && musicHandle < (int)clips.size() && clips[musicHandle]) {
        AudioClip* c = clips[musicHandle];
        size_t n = c->pcm.size() / 2;
        if (n > 0) {
            for (int i = 0; i < frames; i++) {
                size_t idx = (size_t)gMusicPos;
                if (idx >= n) { gMusicPos = 0; idx = 0; }
                double frac = gMusicPos - idx;
                size_t idx2 = (idx + 1) % n;
                double l = c->pcm[idx * 2] * (1 - frac) + c->pcm[idx2 * 2] * frac;
                double r = c->pcm[idx * 2 + 1] * (1 - frac) + c->pcm[idx2 * 2 + 1] * frac;
                gMusicPos += (double)c->srcRate / 44100.0;
                double v = musicVolume;
                int vl = (int)(buf[i * 2] + l * v);
                int vr = (int)(buf[i * 2 + 1] + r * v);
                if (vl > 32767) vl = 32767;
                if (vl < -32768) vl = -32768;
                if (vr > 32767) vr = 32767;
                if (vr < -32768) vr = -32768;
                buf[i * 2] = (short)vl;
                buf[i * 2 + 1] = (short)vr;
            }
        }
    }
    for (size_t k = 0; k < gSfxIdx.size(); k++) {
        int ci = gSfxIdx[k];
        if (ci < 0 || ci >= (int)clips.size() || !clips[ci]) continue;
        AudioClip* c = clips[ci];
        size_t n = c->pcm.size() / 2;
        double pos = gSfxPos[k];
        double vol = gSfxVol[k];
        for (int i = 0; i < frames; i++) {
            size_t idx = (size_t)pos;
            if (idx >= n) break;
            double frac = pos - idx;
            size_t idx2 = idx + 1 < n ? idx + 1 : idx;
            double l = c->pcm[idx * 2] * (1 - frac) + c->pcm[idx2 * 2] * frac;
            double r = c->pcm[idx * 2 + 1] * (1 - frac) + c->pcm[idx2 * 2 + 1] * frac;
            pos += (double)c->srcRate / 44100.0;
            int vl = (int)(buf[i * 2] + l * vol);
            int vr = (int)(buf[i * 2 + 1] + r * vol);
            if (vl > 32767) vl = 32767;
            if (vl < -32768) vl = -32768;
            if (vr > 32767) vr = 32767;
            if (vr < -32768) vr = -32768;
            buf[i * 2] = (short)vl;
            buf[i * 2 + 1] = (short)vr;
        }
        gSfxPos[k] = pos;
    }
    for (size_t k = 0; k < gSfxIdx.size();) {
        int ci = gSfxIdx[k];
        bool done = true;
        if (ci >= 0 && ci < (int)clips.size() && clips[ci]) {
            size_t n = clips[ci]->pcm.size() / 2;
            done = gSfxPos[k] >= (double)n;
        }
        if (done) {
            gSfxIdx.erase(gSfxIdx.begin() + k);
            gSfxPos.erase(gSfxPos.begin() + k);
            gSfxVol.erase(gSfxVol.begin() + k);
        } else k++;
    }
    halAudioUnlock();
}

void Engine::playSound(int clip, double vol) {
    if (!audioOn || clip < 0) return;
    halAudioLock();
    if (gSfxIdx.size() > 12) {
        gSfxIdx.erase(gSfxIdx.begin());
        gSfxPos.erase(gSfxPos.begin());
        gSfxVol.erase(gSfxVol.begin());
    }
    gSfxIdx.push_back(clip);
    gSfxPos.push_back(0);
    gSfxVol.push_back(vol);
    halAudioUnlock();
}
