// GoGameScript 引擎：节点树、碰撞箱、物理、摄像机、音频、定时器、场景
//
// 核心模型参考 Godot：
//   * 世界是一棵节点树，根节点 id = 0（永远存在，不可删）；
//   * 任何节点都可以有子节点，子节点跟着父节点移动 / 隐藏 / 删除；
//   * 角色（actor）只是节点的一个type，不是特殊物种；
//   * 碰撞箱挂在节点上，一个节点可以挂多个，各自有名字 / 开关 / 层掩码。
#ifndef GGS_ENGINE_H
#define GGS_ENGINE_H

#include "ggs_collision.h"
#include "ggs_gfx.h"
#include "ggs_hal.h"
#include "ggs_vm.h"
#include <map>
#include <set>
#include <string>
#include <vector>

// 节点类型（只影响默认行为和编辑器里的图标，不影响它能不能挂子节点）
enum NodeType {
    NT_NODE = 0,    // 纯容器：没有画面、没有碰撞，用来分组
    NT_ACTOR,       // 会画图的节点（原来的角色）
    NT_AREA,        // 只做触发检测的区域
    NT_LABEL,       // 文字节点
    NT_CAMERA       // 摄像机
};

// 一组命名动画（idle / run_up / run_right …）
struct AnimClip {
    std::string name;
    int from, to;        // 帧区间（含两端）
    double fps;
    bool loop;
    AnimClip() : from(0), to(0), fps(8), loop(true) {}
};

struct Node {
    int id;
    bool alive;
    std::string name;
    std::string type;        // "node" / "actor" / "area" / "label" / "camera"
    std::string tag;         // 自定义标签，脚本里用 n.tag 判断类型

    // ---- 树 ----
    int parent;              // 0 = 根节点（世界）
    std::vector<int> children;

    // ---- 变换（相对父节点）----
    double x, y;
    double vx, vy;
    double angle;            // 度
    double sx, sy;
    double alpha;
    bool visible;
    int z;
    bool fixedScreen;        // 不受摄像机影响（HUD 用）

    // ---- 物理 ----
    std::string body;        // "" / "static" / "kinematic" / "dynamic" / "area"
    double accel, drag, speed, gravity;
    double gravityScale;
    bool useGravity;
    bool autoMove;           // 由 automove 接管（读键盘）
    bool solid;              // 兼容旧字段，等价于「能挡住别人」
    double mass;
    double restitution;      // 弹性 0~1
    double friction;         // 摩擦 0~1
    bool onFloor, onWall, onCeiling;
    double floorNx, floorNy;

    // ---- 渲染 ----
    int img;                 // -1 无图
    double w, h;             // 无图时画方块用；有图时由图片决定
    double animCols, animRows;
    int animFrame, animCount;
    double animFPS, animTime;
    bool animLoop;
    int flipSign;            // 0 正常 / 1 水平翻转
    std::string text;
    double textSize;
    uint32_t textColor;
    uint32_t fillColor;      // 无图时画方块的颜色；0 = 按类型取默认色

    // ---- 关系 ----
    std::vector<int> shapes; // 挂在这个节点上的碰撞箱 id
    int shapeId;             // type=="shape" 时：它驱动的那个碰撞箱 id（0 = 还没建）
    // ---- 碰撞箱节点（type=="shape" 专用）----
    std::string shapeKind;   // "rect" / "circle"
    bool trigger;            // 只报事件、不推挤
    int layer, mask;         // 层掩码
    bool shapeOn;            // 参与检测（关掉就完全忽略）
    // ---- 动画节点（type=="anim" 驱动父节点）----
    std::vector<AnimClip> anims;     // 命名动画组
    int animCur;                     // 当前播的组下标（-1 = 没有）
    bool animPlaying;
    std::vector<int> animImages;     // 「一串图片」模式：每帧一张，非空时优先于 img
    std::string animAuto;            // autoAnim 的前缀（"run"），空 = 不自动
    int animOwner;                   // 这个 anim 节点驱动的父节点 id（0 = 无）
    // ---- 瓦片地图（type=="tilemap"）----
    int tileSet;                     // 图集图片 id
    double tileW, tileH;             // 单块像素尺寸
    int tileCols, tileRows;          // 地图几列几行
    int sheetCols;                   // 图集一行能切几块
    std::vector<int> tiles;          // 行优先；0 = 空，>0 = 图块序号（1 起）
    std::vector<int> solidTiles;     // 哪些图块序号算实体（会生成静态碰撞箱）
    int tileShapeBase;               // 本节点第一个瓦片碰撞箱的 id（重建时用）
    int unit;                // 创建它的脚本单元（回调回到这里）
    std::string script;      // 绑定的脚本文件
    bool fromScene;          // 由场景文件实例化（切换场景时会被清掉）

    Node();
};

struct AudioClip {
    std::vector<short> pcm;   // 立体声 44100
    int srcChannels;
    int srcRate;
    std::string path;
    double length;
    AudioClip() : srcChannels(2), srcRate(44100), length(0) {}
};

struct TweenEv {
    bool alive;
    int nodeId;
    int unit;
    int field;        // 0=x 1=y 2=angle 3=alpha 4=scale 5=w 6=h
    double from, to, dur, t;
    int ease;
    Value onDone;
    TweenEv() : alive(true), nodeId(0), unit(0), field(0), from(0), to(0), dur(1), t(0), ease(0) {}
};

struct TimerEv {
    bool alive;
    bool repeat;
    int unit;
    double interval;
    double next;
    Value fn;
    TimerEv() : alive(true), repeat(false), unit(0), interval(0), next(0) {}
};

struct KeyEv {
    bool alive;
    int code;
    int unit;
    bool mode;      // false=按下 true=松开
    Value fn;
    bool prev;
    KeyEv() : alive(true), code(0), unit(0), mode(false), prev(false) {}
};

// 自定义动作键：一个动作可以绑多个物理键
struct KeyBind {
    std::string action;
    std::vector<int> codes;
};

struct ClickEv {
    bool alive;
    int button;
    int unit;
    Value fn;
    bool prev;
    ClickEv() : alive(true), button(0), unit(0), prev(false) {}
};

// 旧接口 onCollision(a, b, fn) 用；新的形状级事件见 BodyEv
struct CollisionEv {
    bool alive;
    int a, b;
    int unit;
    Value fn;
    bool prev;
    CollisionEv() : alive(true), a(0), b(0), unit(0), prev(false) {}
};

// 形状级碰撞事件（Godot 的 body_entered / area_entered）
//   fn(self, other, selfShape, otherShape)
struct BodyEv {
    bool alive;
    int node;         // 监听者节点
    int other;        // 0 = 任何节点
    int unit;
    Value fn;
    bool enter;       // true = 进入，false = 离开
    bool areaOnly;    // 只管 area 类接触（trigger 形状）
    BodyEv() : alive(true), node(0), other(0), unit(0), enter(true), areaOnly(false) {}
};

// UI 层（延迟到场景节点之后绘制，保证 HUD 永远在最上面）
//   kind: 0=文字 1=描边矩形 2=填充矩形 3=圆 4=线
struct DrawCmd {
    int kind;
    double a, b, c, d, e;
    uint32_t color;
    double size;
    bool bold;
    std::string text;
    DrawCmd() : kind(0), a(0), b(0), c(0), d(0), e(0), color(0xFFFFFFFF), size(16), bold(false) {}
};

struct Particle {
    double x, y, vx, vy, life, maxLife, size, gravity;
    uint32_t color;
    double fade;
    bool alive;
};

struct SceneState {
    std::string name;
    bool entered;
    bool startCalled;
    SceneState() : entered(false), startCalled(false) {}
};

// 一次接触（两个形状之间）
struct Contact {
    int a, b;        // 节点 id（a < b）
    int sa, sb;      // 形状 id
    double nx, ny;   // 从 a 指向 b
    double depth;
    Contact() : a(0), b(0), sa(0), sb(0), nx(0), ny(0), depth(0) {}
};

// 形状的世界空间缓存（每帧算一次，检测/查询都复用它）
struct ShapeCache {
    int shapeId;
    int nodeId;
    ShapeXf xf;
    double x0, y0, x1, y1;   // AABB
    ShapeCache() : shapeId(0), nodeId(0), x0(0), y0(0), x1(0), y1(0) {}
};

// 一个脚本文件 = 一个执行单元（多文件项目）
struct ScriptUnit {
    std::string path;
    std::string actorName;
    int actorId;
    Chunk chunk;
    VM* vm;
    bool compiled;
    std::string error;
    std::vector<std::string> scenes;
    int curScene;
    double sceneTime;
    std::string pendingScene;
    int loopTaskId;
    ScriptUnit() : actorId(0), vm(0), compiled(false), curScene(-1), sceneTime(0), loopTaskId(0) {}
    ~ScriptUnit() { delete vm; }
};

struct Engine {
    Framebuffer fb;
    int winW, winH;
    bool created;
    bool createdNow;
    bool wantQuit;
    bool needRestart;
    double fixedDt;
    double vTime;
    std::string title;
    double targetFPS;
    double minFrameTime;
    uint64_t frameCount;
    double startTime;
    double now;
    double dt;
    double timeScale;
    uint32_t bgColor;
    bool autoClear;

    // 脚本单元
    std::vector<ScriptUnit*> units;
    int activeUnit;
    int callDepth;                 // callOn 嵌套深度（防递归调用炸栈）
    bool compiled;
    bool running;
    bool paused;
    std::string scriptError;

    // 资源
    std::vector<Image*> images;
    std::vector<AudioClip*> clips;
    std::map<std::string, int> imageCache;
    std::map<std::string, int> clipCache;

    // ---------------- 节点树 ----------------
    std::vector<Node*> nodes;      // 下标 = id；id 0 是根
    int nextNodeId;
    int heroId;                    // 兼容：被 automove 的节点

    // ---------------- 碰撞 ----------------
    std::vector<Shape*> shapes;    // 下标 = id；id 0 空着
    int nextShapeId;
    std::vector<ShapeCache> shapeCache;
    std::vector<Contact> contacts;      // 本帧接触
    std::vector<Contact> contactsPrev;  // 上帧接触（判进入/离开）
    std::vector<BodyEv> bodyEvents;
    bool physDirty;                     // 形状/节点变了，缓存要重算

    // ---------------- 物理参数 ----------------
    double gravityX, gravityY;
    int physicsIterations;         // 解算迭代次数
    int physicsSubSteps;           // 每帧最多细分数
    double maxFallSpeed;

    // 摄像机
    double camX, camY;
    bool camActive;
    bool camSmooth;
    double camLerpSpeed;
    int camNode;                   // 跟随的节点（0 = 用 heroId）
    double shakeAmt, shakeTime, shakeDur;

    // 背景
    int bgImage;
    std::string bgMode;
    double bgParallax;
    double bgScrollX, bgScrollY;
    double bgW, bgH;               // 背景绘制尺寸；0 = 用图片原始尺寸

    // 音频
    bool audioOn;
    int musicHandle;
    double musicVolume;
    std::vector<int> sfxVoices;
    std::vector<double> sfxPos, sfxVol;
    std::vector<short> mixBuf;

    // 事件
    std::vector<TimerEv> timers;
    std::vector<TweenEv> tweens;
    std::vector<KeyEv> keyEvents;
    std::vector<ClickEv> clickEvents;
    std::vector<CollisionEv> collisionEvents;
    std::vector<Particle> particles;
    std::vector<DrawCmd> overlay;      // UI 绘制队列

    // 键位
    std::vector<KeyBind> keyBinds;
    std::vector<int> moveKeys[4];

    // 跨脚本共享
    std::map<std::string, Value> shared;

    // 场景
    std::string sceneName;         // 当前场景名（场景文件或脚本场景）
    std::string pendingSceneName;  // 启动时要加载的场景文件
    std::string sceneFile;         // 当前场景文件路径

    // 帧内标志
    bool clearedThisFrame;
    bool autoBgDrawn;
    bool debugShapes;              // 画出所有碰撞箱（调试用）

    Engine();
    ~Engine();

    // ---------------- 脚本单元 ----------------
    ScriptUnit& unit() { return *units[activeUnit]; }
    ScriptUnit& unitAt(int i) { return *units[i]; }
    Chunk& curChunk() { return units[activeUnit]->chunk; }
    VM& curVM() { return *units[activeUnit]->vm; }
    ScriptUnit* addUnit(const std::string& path, const std::string& actorName = "");
    bool compileUnit(ScriptUnit& u, const std::string& src, std::string& err);
    void setChunk(const Chunk& c);
    void spawnTaskIn(int uidx, int fidx, std::vector<Value>& args);
    void bindUnitActors();
    // 这个节点由哪个脚本单元控制（找不到返回 -1）。一个脚本可挂多个节点，
    // 所以按节点 id 反查，而不是按脚本文件名。
    int unitIndexOfNode(int nodeId) const;
    // 碰撞节点化：把 type=="shape" 的节点变成挂到祖先上的真实碰撞箱
    void resolveShapeNodes();
    void syncShapeNodes();
    // 动画节点：把 type=="anim" 的子节点配置搬到父节点上
    void resolveAnimNodes();
    void syncAnimNodes();
    int playAnimOn(int nodeId, const std::string& name, bool restart);
    // 瓦片地图
    void resolveTilemapNodes();
    void rebuildTileShapes(int mapNodeId);
    int tileIndexOf(int mapNodeId, int col, int row) const;
    std::string animNameOf(int nodeId) const;
    int shapeBodyOwner(int shapeNodeId);
    ScriptUnit* unitOfNode(int nodeId);

    void initVMs();
    bool compileSource(const std::string& src, std::string& err);
    void start();
    void shutdown();
    void frame();
    void updateNodes();
    void updatePhysics();
    void updateCamera();
    void updateTimers();
    void updateTweens();
    void updateParticles();
    void drawAuto();
    void drawBackground();
    void drawTree();
    void drawNode(Node* n, double ox, double oy);
    void drawParticles();
    void drawDebugShapes();
    void flushOverlay();
    void runCollisionEvents();
    void dispatchBodyEvents();
    void processInputEvents();

    // ---------------- 节点树 ----------------
    Node* getNode(int id);                       // id 0 = 根；非法 → 0
    Node* addNode(const std::string& type, const std::string& name, int parent);
    void removeNode(int id);                     // 连同子树
    void attachNode(int child, int parent);      // 从原父摘下再挂过去
    void detachNode(int child);
    Node* findNode(const std::string& path, int from = 0);  // "player/hitbox"
    void nodeWorldPos(Node* n, double& gx, double& gy);
    void nodeWorldTransform(Node* n, double& gx, double& gy, double& ang, double& sx, double& sy);
    bool nodeInTree(Node* n);
    bool nodeVisibleInTree(Node* n);
    void removeUnitNodes(int unit);
    void clearSceneNodes();
    void setNodeParentKeepWorld(int child, int newParent);

    // ---------------- 碰撞箱 ----------------
    Shape* getShape(int id);
    Shape* addShape(int nodeId, ShapeKind kind);
    void removeShape(int id);
    void clearShapes(int nodeId);
    void syncShapeXf(Node* n);
    void rebuildShapeCache();
    bool shapeWorldOf(int shapeId, ShapeXf& out);

    // ---------------- 查询 ----------------
    bool nodesOverlap(int a, int b, Contact* out = 0);
    void collectContacts(std::vector<Contact>& out);
    bool raycast(double x0, double y0, double x1, double y1,
                 int layerMask, double& hx, double& hy, double& nx, double& ny,
                 int& nodeId, int& shapeId, double& dist, int skipNode = 0);

    // ---------------- 场景 ----------------
    bool loadScene(const std::string& name, std::string& err);   // 场景文件优先
    bool instantiateSceneJson(const std::string& text, int parent, std::string& err, int* outRoot);
    bool buildNodesFromProject(const std::string& jsonText, const char* key, int parent, std::string& err);
    void callSceneHook(const std::string& hook);                 // setup / leave

    // 兼容旧接口（老脚本/老代码仍然用「角色」这个词）
    Node* getActor(int id) { return getNode(id); }
    Node* getActorByName(const std::string& name);
    Node* addActor();
    void removeActor(int id) { removeNode(id); }

    int addImage(Image* img, const std::string& path);
    int loadImageCached(const std::string& path);
    int loadClipCached(const std::string& path);
    int addTimer(double interval, bool repeat, Value fn);
    int callFunc(const std::string& name);
    int findSceneFunc(const std::string& fnName);
    void goScene(const std::string& name);
    void applyPendingScene();
    void spawnTask(int fidx, std::vector<Value>& args);
    void autoSpawnName(const std::string& fn);
    void setError(const std::string& e);
    bool readFile(const std::string& path, std::string& out);
    void playSound(int clip, double vol);
    void audioFill(short* buf, int frames);
    static void audioFillStatic(short* buf, int frames, void* ud);
    void triggerCollision(int a, int b, Value fn);

    // 键位
    int keyResolve(const std::string& name);
    int keyResolveAll(const std::string& name, std::vector<int>& out);
    bool keyIsDown(const std::string& name);
    bool keyWasPressed(const std::string& name);
    const KeyBind* findBind(const std::string& action) const;
    void setBind(const std::string& action, const std::vector<int>& codes);
    bool removeBind(const std::string& action);
    bool saveKeyMap(const std::string& path, std::string& err);
    bool loadKeyMap(const std::string& path, std::string& err);
};

// 引擎与运行时对接
bool engineFieldGet(VM* vm, const Value& obj, const std::string& name, Value& out);
bool engineFieldSet(const Value& obj, const std::string& name, const Value& val, const char** err);
bool engineCallMethod(VM* vm, const Value& recv, const std::string& name,
                      std::vector<Value>& args, Value& out, const char** err);
Engine* engineGlobal();
void engineSetGlobal(Engine* e);

std::string ggsVersion();

// 方向键键码（与 Win32 VK 保持一致）
enum {
    KEY_LEFT = 0x25, KEY_UP = 0x26, KEY_RIGHT = 0x27, KEY_DOWN = 0x28,
    KEY_SPACE = 0x20, KEY_ENTER = 0x0D, KEY_ESC = 0x1B, KEY_SHIFT = 0x10,
    KEY_CTRL = 0x11, KEY_ALT = 0x12
};

bool ggsLoadWavFile(const std::string& path, AudioClip& out);
AudioClip* ggsLoadWav(const std::string& path);

#endif
