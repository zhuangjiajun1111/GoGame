# GoGame Studio

给初学者用的 2D 游戏引擎 + 现代化编辑器。

- **GoGameScript**：自研脚本语言，长得像 C++，但语法更少、报错更直白；
- **一切皆节点**：参考 Godot，角色只是 `type=actor` 的特殊节点；任意节点可嵌套，能取/调父节点和子节点；
- **多碰撞箱 + 完整物理**：每个节点挂多个矩形/圆形箱，SAT 碰撞、层掩码、重力/冲量/摩擦/弹性、射线、触发器；
  碰撞回调能精确说出「哪个箱撞了谁的哪个箱」；
- **碰撞箱也是节点**：`collision` 容器下面放多个 `shape` 节点，撞上时能直接报出「头 / 身体 / 脚」这种精确部位；
- **动画节点**：`anim` 子节点自动给父节点播帧动画，精灵图切帧、按速度方向自动切 `_right/_left/_up/_down/_idle`，
  编辑器里有帧预览，点帧选区间；
- **瓦片地图**：图集自动切块、调色板 + 画笔拼图、实体瓦片自动生成（并合并）碰撞箱、
  16 格映射表的自动拼接（角 / 边 / 内部瓦片，对齐 Godot terrain）；
- **独立场景文件**：`scenes/*.scene` 可互相跳转、重载、内嵌，`startScene` 指定启动场景；
- **积木 + 代码双视图**：Blockly 积木和 VS Code 内核（Monaco）改的是同一份源码，实时同步；
  条件/取值也是积木（按键、我的节点、跨节点调用…），还能往槽里塞一块可编辑的表达式影子块；
- **一个项目多个脚本**：每个 `.ggs` 可以绑一个节点，也可以一次绑多个节点；`callOn` 能直接调别的节点里的函数并拿回返回值；
- **既是解释执行，也能编译**：编辑器里点运行立刻跑，导出得到一个**加密的单文件 exe**；
- **协程**：`wait` 睡一会、`wake` 并行、`await` 等结果，函数之间可以互相唤醒；
- **纯 C++11 + 纯软件渲染**：零第三方依赖，核心与平台无关，为移植 ESP32 留了窄接口；
- **编辑器像真的游戏编辑器**：节点树面板、场景切换、碰撞箱编辑器、检查器、停靠面板、Git、联网素材库。

![编辑器界面](docs/编辑器界面.png)

---

## 快速开始

双击 **`启动编辑器.bat`**（需要 Python 3.8+），浏览器会自动打开 `http://127.0.0.1:8613/`。

编辑器里：

1. 左边「项目」→ 先选 **`world`**（大世界示例：城镇 / 野外 / 洞穴三个场景、村民、史莱姆、宝箱、传送门），
   想看更小的例子就选 `physics`（节点树 / 物理 / 场景演示）、`multifile`（多脚本示例）、`demo`（单脚本入门）；
2. 点 **运行**（或 `F5`）打开游戏窗口；world 里 ←/→ 走、空格跳，走到门边自动传送；
   physics 里空格跳、`1`/`2` 切场景、`R` 重载；
3. 左侧「场景」顶部下拉选要编辑的场景文件，点节点在视口里拖动，`Alt+拖动` 挪碰撞箱；
   右边检查器能加多个碰撞箱、选物理体类型、挂子节点；
4. 脚本标签页上方切 **代码 / 积木 / 分屏**，两边改的是同一份源码；
5. 点 **导出** → 单文件 exe 或整个文件夹（节点树、场景文件一起打包），拷走就能玩。

没有 Python 也能用命令行：

```
engine\bin\ggplayer.exe --run projects\world
```

重新编译引擎（改了 `engine/src` 之后）：双击 **`编译引擎.bat`**（需要 MinGW-w64 g++）。

---

## 目录结构

```
GoGame/
├─ engine/
│  ├─ src/                    引擎源码（纯 C++11，无第三方依赖）
│  │  ├─ ggs_lexer.*          词法分析
│  │  ├─ ggs_parser.*         语法分析 → AST
│  │  ├─ ggs_ast.h            AST 节点定义（AstNode）
│  │  ├─ ggs_astjson.cpp      AST → JSON（给编辑器做积木）
│  │  ├─ ggs_compiler.cpp     AST → 字节码
│  │  ├─ ggs_vm.*             栈式虚拟机 + 协程调度 + 字节码序列化
│  │  ├─ ggs_collision.*      SAT / 最近点 / 圆圆 / 射线，层掩码
│  │  ├─ ggs_gfx.*            软件光栅化（点线圆矩形、图片缩放旋转）
│  │  ├─ ggs_image.cpp        PNG/BMP/TGA 解码（自带 inflate）
│  │  ├─ ggs_engine.*         节点树、物理、场景文件、相机、粒子、补间、音频、多脚本单元
│  │  ├─ ggs_native.cpp       204 个内置函数
│  │  ├─ ggs_bind.h           把 C++ 函数暴露给脚本
│  │  ├─ ggs_json.*           极简 JSON（读 project.json）
│  │  ├─ ggs_hal.h            平台抽象层（移植只改这里）
│  │  └─ hal_win32.cpp        Win32 实现：GDI 窗口 + 字体 + waveOut
│  └─ bin/ggplayer.exe        引擎可执行文件
├─ editor/
│  ├─ server.py               本地服务（只用标准库）
│  └─ web/
│     ├─ index.html           停靠布局骨架
│     ├─ css/style.css        主题与全部样式
│     ├─ js/                  前端模块（见 docs/编辑器架构.md）
│     └─ vendor/              Blockly 11.2、Monaco 0.45
├─ projects/                  你的游戏项目
│  ├─ world/                  ★ 大世界示例：3 场景 + 一脚本绑多节点 + 跨节点调用
│  │  └─ scenes/              town.scene、field.scene、cave.scene
│  ├─ demo/                   单脚本入门示例
│  ├─ multifile/              多脚本 + 节点绑定示例
│  ├─ keydemo/                按键与自定义键位
│  └─ physics/                节点树 / 多碰撞箱 / 物理 / 场景文件演示
│     └─ scenes/              arena.scene、level2.scene
├─ assets/                    示例素材
├─ docs/
│  ├─ 使用说明.md              ★ 从零上手：界面、绑定、跨节点调用、大世界
│  ├─ 技术栈与实现详解.md      语言、库、技术栈与各模块实现方式
│  ├─ 引擎架构.md             编译管线、VM、节点树、物理、打包加密
│  ├─ 编辑器架构.md           服务端 API、节点树面板、积木同步
│  ├─ C++函数绑定.md          用 C++ 给脚本加函数
│  ├─ 语言手册.md             语法、协程、多脚本、项目清单、发布
│  ├─ 函数参考.md             204 个内置函数速查
│  └─ ESP32移植说明.md        嵌入式移植路线
├─ 启动编辑器.bat
└─ 编译引擎.bat
```

---

## 编辑器做了什么

| 需求 | 实现 |
| --- | --- |
| 积木编程 | Blockly 11，zelos 渲染；语句是真积木，条件/取值有 9 个输出型积木 + 可编辑影子块，`原始代码` 块兜底 |
| 代码编辑器 | 内嵌 Monaco（VS Code 同款内核），自制 `ggs` 语言：高亮、补全、悬浮说明 |
| 双向同步 | 源码是唯一真相；只在真的改过积木时回写，避免冲掉注释 |
| 场景编辑 | Canvas 视口：节点树层级变换、碰撞箱绘制、拖拽 / 旋转 / Alt 拖箱、滚轮缩放 |
| 节点检查器 | 变换（局部 + 世界坐标）、物理体、多碰撞箱卡片、层级、内嵌场景；碰撞箱节点 / 动画（帧预览选区间）/ 瓦片地图（自动切块 + 调色板 + 画笔 + 自动拼接表）三套专用表单 |
| 场景文件 | 顶部下拉切换 `scenes/*.scene`；新建 / 复制 / 重命名 / 删除 / 设为启动场景 |
| 多脚本 | 每个 `.ggs` 一个 VM；`me` 是绑定节点；`files[].actors` 让一个脚本挂多个节点；`callOn` 跨节点调函数 |
| 联网素材 | 搜 Wikimedia Commons，一键下载到项目（仅图片/音频/文本，≤10MB） |
| Git | 初始化、改动列表、历史、提交、拉取、推送 |
| 预览截图 | 后台跑 30 帧，把真实画面叠在视口上 |
| 导出 | 单文件 exe / 文件夹（exe + game.pak + readme）；可选**不弹控制台黑窗口**（改 PE Subsystem，出错用弹窗） |
| 启动动画 | `project.json` 里配 `splash`：图 + 文字 + 淡入淡出 + 进度条，按键可跳过 |

---

## 引擎做了什么

| 需求 | 实现 |
| --- | --- |
| 解释 + 编译 | 源码 → AST → 字节码 → VM；`--compile` 可存取 `.ggb` |
| `setup()` / `loop()` | 启动一次、每帧一次，`loop` 每帧自动重启一个任务 |
| 函数互相唤醒 | `wake f()` 并行、`await f()` 同步等结果、`every/after` 定时器 |
| 多脚本单元 | 一个文件一个 `Chunk` + `VM` + 场景表；变量天然隔离，出错互不影响 |
| 一脚本多节点 | `files[].actors` 为每个名字建独立实例：代码共享，全局变量与 `me` 各自独立 |
| 跨节点调用 | `callOn(节点, "fn", ...)` 在目标实例里同步执行并取回返回值；`scriptOf/hasFunc/funcsOf/nodesWithScript` 查关系 |
| `automove` | 方向键/WASD 自动移动 + 实心碰撞 + 屏幕边界；`setMoveKeys` 可换键 |
| `autobackgroundmove` | 角色不动、背景滚动，`repeat` / `repeat-x` / `stretch` 等拼接方式 |
| `actor` / `music` / `sound` | 角色、循环背景音乐、一次性音效（4 缓冲混音） |
| 节点树 | `root/node/addChild/getParent/getChildren/findNode/reparent`；父变换带着子树一起动 |
| 多碰撞箱 | 一个节点多个矩形（可旋转 OBB）/ 圆箱；`layer/mask` 分层，`solid/trigger` 分实体与触发 |
| 物理引擎 | `static/kinematic/dynamic/area` 四类物理体；重力、冲量、摩擦、弹性、子步防穿透、迭代解算 |
| 碰撞查询 | SAT 窄相位 + 扫描线宽相位；`overlapInfo/collisions/raycast/raycastAll/shapesAt/nodesAt` |
| 碰撞事件 | `onBodyEnter/onBodyExit/onAreaEnter/onAreaExit`，回调带「自己的箱 / 对方的箱」 |
| 场景文件 | `changeScene/reloadScene/currentScene/addScene`，启动场景与场景内嵌 |
| 碰撞箱节点 | `collision` 容器 + `shape` 子节点，自动挂到最近的实体祖先；`shapePart/shapeTreeNode` 报部位 |
| 帧动画 | 精灵图按 `cols/rows` 切帧、`anims` 分组、`auto` 按速度方向自动切组；`playAnim/setSheet/addAnim` 运行时控制 |
| 瓦片地图 | 图集切块逐格绘制；`solidTiles` 按行合并生成静态碰撞箱；`terrain` 16 格掩码自动拼接 |
| 背景尺寸 | `background.width/height` 自定绘制尺寸（0 = 原图），`setBackgroundSize` 运行时改 |
| 按键 | `key`/`keyPressed` 查物理键；`bindKey` 把多个键绑成一个动作；`saveKeys`/`loadKeys` 记住玩家的改键 |
| 更多函数 | 绘制、图片、相机、补间、粒子、按钮、进度条、存档…共 204 个 |
| 扩展 | `ggs_bind.h`：`GGS_FN` + `GGS_REG` 把任意 C++ 函数变成脚本函数 |

---

## 打包与加密

```
[exe 本体] + GGSPK2 + 加密条目… + 索引 + 长度 + GGSPKG02
```

- 导出时所有 `.ggs` 编译成字节码，**源码不进包**；
- 字节码与素材整体加密（RC4 变体 + 每条随机数 + CRC32 校验）；
- 读包时从文件末尾倒着找 `GGSPKG02`，所以 exe 和包可以拼在一个文件里；
- 兼容旧的明文包（`GGSPK1`），老项目不会失效。

验证一下：

```
findstr /C:"游戏里的某句话" game.exe    回车后应该是 0 命中
```

---

## 文档

| 文档 | 给谁看 |
| --- | --- |
| [使用说明](docs/使用说明.md) | ★ 第一次用，从装好到做出一个小游戏 |
| [技术栈与实现详解](docs/技术栈与实现详解.md) | 想弄清用了哪些语言/库、各部分怎么实现 |
| [语言手册](docs/语言手册.md) | 写游戏的人 |
| [函数参考](docs/函数参考.md) | 写游戏的人（查函数） |
| [引擎架构](docs/引擎架构.md) | 改引擎 / 嵌入式集成 |
| [编辑器架构](docs/编辑器架构.md) | 改编辑器 / 加面板 |
| [C++ 函数绑定](docs/C++函数绑定.md) | 想让脚本调自己的 C++ 代码 |
| [ESP32 移植说明](docs/ESP32移植说明.md) | 上单片机 |

---

## 许可

示例素材（`assets/`）是脚本生成的占位图，可自由替换。 
