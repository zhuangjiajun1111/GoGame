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
  语句与表达式都会**递归解析成积木**（运算、比较、下标、字段、函数调用、数组、对象、三元…），
  支持 `else if`、无大括号语句体、复合赋值、`async`、注释保留，只有实在认不出的写法才留原文；
- **一个项目多个脚本**：每个 `.ggs` 可以绑一个节点，也可以一次绑多个节点；`callOn` 能直接调别的节点里的函数并拿回返回值；
- **既是解释执行，也能编译**：编辑器里点运行立刻跑，导出得到一个**加密的单文件 exe**；
- **三种发布方式**：单文件 exe、exe + game.pak 文件夹、**`.ggp` 项目包**（一个文件装下字节码 + 素材 + 清单，
  任何平台只要有运行器就能跑，为 ESP32 这类单片机准备）、**Android `.apk`**（同一份引擎换成 Android 后端，
  装手机上直接玩）；
- **两个完整成品游戏**：`projects/snake`（贪吃蛇）、`projects/tetris`（俄罗斯方块），
  从状态机、消行、7 袋随机到最高分存档都是脚本写的，可以直接玩、直接改；
- **协程**：`wait` 睡一会、`wake` 并行、`await` 等结果，函数之间可以互相唤醒；
- **纯 C++11 + 纯软件渲染**：零第三方依赖，核心与平台无关，为移植 ESP32 留了窄接口；
- **编辑器像真的游戏编辑器**：节点树面板、场景切换、碰撞箱编辑器、检查器、停靠面板、Git、联网素材库；
  项目放在**磁盘任意位置**都能打开、也能在别处新建（不必塞进 `projects/`）。

![编辑器界面](docs/编辑器界面.png)

两个成品示例（都是脚本写的，直接玩、直接改）：

| 贪吃蛇 `projects/snake` | 俄罗斯方块 `projects/tetris` |
| --- | --- |
| ![贪吃蛇](docs/贪吃蛇.png) | ![俄罗斯方块](docs/俄罗斯方块.png) |

---

## 快速开始

双击 **`启动编辑器.bat`**（需要 Python 3.8+），浏览器会自动打开 `http://127.0.0.1:8613/`。

编辑器里：

1. 左边「项目」→ 先选 **`world`**（大世界示例：城镇 / 野外 / 洞穴三个场景、村民、史莱姆、宝箱、传送门），
   想看更小的例子就选 `physics`（节点树 / 物理 / 场景演示）、`multifile`（多脚本示例）、`demo`（单脚本入门）；
   想直接玩就选 **`snake`**（贪吃蛇，方向键转向、空格暂停、`R` 重开）或
   **`tetris`**（俄罗斯方块，←→ 移动、↑ 旋转、空格落底、`P` 暂停）；
2. 点 **运行**（或 `F5`）打开游戏窗口；world 里 ←/→ 走、空格跳，走到门边自动传送；
   physics 里空格跳、`1`/`2` 切场景、`R` 重载；
3. 左侧「场景」顶部下拉选要编辑的场景文件，点节点在视口里拖动，`Alt+拖动` 挪碰撞箱；
   右边检查器能加多个碰撞箱、选物理体类型、挂子节点；
4. 脚本标签页上方切 **代码 / 积木 / 分屏**，两边改的是同一份源码；
5. 点 **导出** → 单文件 exe / 文件夹 / `.ggp` 项目包 / Android `.apk`，拷走就能玩；
6. 项目不在 `projects/` 里也行：项目面板的 **「打开」** 按钮可以挑磁盘任意目录，
   **「+」** 新建时也能指定放到哪个文件夹。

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
│  │  ├─ ggs_project.*        平台无关的项目装载 / 运行（桌面与 Android 共用）
│  │  └─ hal_win32.cpp        Win32 实现：GDI 窗口 + 字体 + waveOut
│  ├─ android/                Android 运行器：EGL+GLES2 上屏、stb_truetype 中文、触摸手势
│  └─ bin/ggplayer.exe        引擎可执行文件
├─ tools/
│  └─ build_apk.py            不用 Gradle 的 APK 打包（NDK + aapt2 + zipalign + apksigner）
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
│  ├─ snake/                  ★ 贪吃蛇成品（单一 .ggs，约 400 行）
│  ├─ tetris/                 ★ 俄罗斯方块成品（7 种方块 / 消行 / 7 袋随机 / 最高分）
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
│  └─ ESP32移植说明.md        嵌入式移植路线（含 `.ggp` 解释器骨架）
├─ 启动编辑器.bat
└─ 编译引擎.bat
```

---

## 编辑器做了什么

| 需求 | 实现 |
| --- | --- |
| 积木编程 | Blockly 11，zelos 渲染；语句 + 表达式递归拆成积木（40 余种块），自动补括号保语义、注释变可编辑积木块，`值 [原文]` / `原始代码` 兜底 |
| 代码编辑器 | 内嵌 Monaco（VS Code 同款内核），自制 `ggs` 语言：高亮、补全、悬浮说明 |
| 双向同步 | 源码是唯一真相；只在真的改过积木时回写，避免冲掉注释 |
| 场景编辑 | Canvas 视口：节点树层级变换、碰撞箱绘制、拖拽 / 旋转 / Alt 拖箱、滚轮缩放 |
| 节点检查器 | 变换（局部 + 世界坐标）、物理体、多碰撞箱卡片、层级、内嵌场景；碰撞箱节点 / 动画（帧预览选区间）/ 瓦片地图（自动切块 + 调色板 + 画笔 + 自动拼接表）三套专用表单 |
| 场景文件 | 顶部下拉切换 `scenes/*.scene`；新建 / 复制 / 重命名 / 删除 / 设为启动场景 |
| 多脚本 | 每个 `.ggs` 一个 VM；`me` 是绑定节点；`files[].actors` 让一个脚本挂多个节点；`callOn` 跨节点调函数 |
| 联网素材 | 搜 Wikimedia Commons，一键下载到项目（仅图片/音频/文本，≤10MB） |
| Git | 初始化、改动列表、历史、提交、拉取、推送 |
| 预览截图 | 后台跑 30 帧，把真实画面叠在视口上 |
| 导出 | 单文件 exe / 文件夹（exe + game.pak + readme）/ `.ggp` 项目包 / Android `.apk`；可选**不弹控制台黑窗口**（改 PE Subsystem，出错用弹窗） |
| 外部项目 | 项目面板「打开」挑磁盘任意目录，新建时可指定文件夹；外部项目在列表里标 `外`，路径记在 `editor/.external.json` |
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
| 项目包 `.ggp` | `--export-ggp out.ggp 目录 [1\|0]` 导出；`--info` 看包内容；`ggplayer game.ggp` 直接运行；`loadBundleFromBytes()` 从内存装载（Android / ESP32 走这条） |
| 跨平台 | `ggs_project.*` 抽出全部平台无关逻辑（装载 / 启动动画 / 主循环）；`ggs_hal.h` 只要求实现窗口、输入、文字、音频、计时、存档路径；Android 版就是同一份源码换了套 HAL |
| 扩展 | `ggs_bind.h`：`GGS_FN` + `GGS_REG` 把任意 C++ 函数变成脚本函数 |

---

## 打包与加密

单文件 exe（exe 尾部拼一个包）：

```
[exe 本体] + GGSPK2 + 加密条目… + 索引 + 长度 + GGSPKG02
```

`.ggp` 项目包（纯数据，没有 exe 头，整份文件就是一个 GGSPK2）：

```
GGSPK2 + 加密条目（project.json / *.ggb 字节码 / 场景 / 素材）+ 索引
```

- 导出时所有 `.ggs` 编译成字节码，**源码不进包**；
- 字节码与素材整体加密（RC4 变体 + 每条随机数 + CRC32 校验）；
- 读包时从文件末尾倒着找 `GGSPKG02`，所以 exe 和包可以拼在一个文件里；
- 兼容旧的明文包（`GGSPK1`），老项目不会失效。

三种发布方式对比：

| 方式 | 产物 | 谁来运行 | 适用 |
| --- | --- | --- | --- |
| 单文件 | `game.exe` | Windows | 发给同学，双击就玩 |
| 文件夹 | `game.exe` + `game.pak` | Windows | 网盘分发、素材分层 |
| 项目包 | `game.ggp` | 任何实现了 GGSPK2 解析器的运行器（`ggplayer game.ggp`） | ESP32 / 树莓派 / 自己写的播放器 |
| Android | `game.apk` | 安卓手机（arm64-v8a，已签名） | 直接装机试玩 |

验证一下：

```
findstr /C:"游戏里的某句话" game.exe    回车后应该是 0 命中
engine\bin\ggplayer.exe --info game.ggp   看包里到底装了什么
```

Android 包的做法（`tools/build_apk.py`，不需要 Gradle / Android Studio）：

```
ndk-build 出 libggplayer.so（引擎本体，逐字节同一份源码）
  → aapt2 link 出空 APK（清单直接把 android.app.NativeActivity 当入口，里面没有一行 Java）
  → 塞进 lib/arm64-v8a/libggplayer.so 和 assets/game.ggp
  → zipalign -f 4 → apksigner sign
```

手机上：**单指滑动 = 方向键**（贪吃蛇转向、俄罗斯方块移动），**单指点按 = 鼠标左键**，**双指点按 = 空格**。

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
