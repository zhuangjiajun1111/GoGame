# 用 C++ 写 GoGameScript 函数

GoGameScript 的 179 个内置函数本身都是 C++ 函数。这个机制对外开放：**你写一个普通 C++ 函数，注册一下，脚本里就能直接调用**。

两种使用方式：

| 场景 | 方式 |
| --- | --- |
| 给引擎加功能（自己重新编译 `ggplayer.exe`） | 静态注册，写进 `engine/src/ggs_user.cpp` |
| 把引擎嵌进宿主程序（QQ 游戏、教学平台） | 运行时注册，`ggsRegisterNative()` |

---

## 1. 十分钟上手

新建 `engine/src/ggs_user.cpp`：

```cpp
#include "ggs_bind.h"
#include "ggs_engine.h"
#include <cstdlib>

// 掷骰子：randInt(6) → 1..6
GGS_FN(ggs_rand_int) {
    int maxv = ggsInt(args, 0, 6);
    if (maxv <= 1) return ggsIntValue(1);
    return ggsIntValue(std::rand() % maxv + 1);
}
GGS_REG(ggs_rand_int, "randInt", "randInt(最大点数)", "掷骰子，返回 1..最大点数", 0, 1);

// 让角色朝另一个角色飞过去
GGS_FN(ggs_dash_to) {
    Engine* en = engineGlobal();
    int from = ggsInt(args, 0), to = ggsInt(args, 1);
    Actor* a = en->getActor(from);
    Actor* b = en->getActor(to);
    if (!a || !b) return ggsBoolValue(false);
    double dx = b->x - a->x, dy = b->y - a->y;
    double d = std::sqrt(dx * dx + dy * dy);
    if (d < 0.001) return ggsBoolValue(false);
    a->vx = dx / d * 600;
    a->vy = dy / d * 600;
    return ggsBoolValue(true);
}
GGS_REG(ggs_dash_to, "dashTo", "dashTo(角色, 目标)", "朝目标冲一次，返回是否成功", 2, 2);
```

重新编译引擎（双击 `编译引擎.bat`），脚本里就能写：

```ggs
loop() {
    if (keyPressed("space")) {
        dashTo(me, findActor("boss"));
    }
    if (randInt(6) == 6) { print("大成功！"); }
}
```

新函数会自动出现在编辑器的**函数库面板**和**补全列表**里——因为编辑器读的是引擎导出的符号表（`ggplayer.exe --symbols`），不是前端硬编码的列表。

---

## 2. 三个宏

```cpp
#define GGS_FN(name)   static Value name(VM& vm, std::vector<Value>& args)
#define GGS_REG(fn, name, sig, doc, mn, mx)
```

`GGS_FN` 定义函数签名，固定为「收 `VM&` 和参数数组，返回 `Value`」。

`GGS_REG` 注册：

| 参数 | 含义 | 例子 |
| --- | --- | --- |
| `fn` | C++ 函数名 | `ggs_rand_int` |
| `name` | **脚本里用的名字**（区分大小写） | `"randInt"` |
| `sig` | 签名串，编辑器补全时显示 | `"randInt(最大点数)"` |
| `doc` | 一句说明，悬浮提示时显示 | `"掷骰子…"` |
| `mn` / `mx` | 最少/最多参数个数（**只用于文档，运行时不检查**） | `0, 1` |

`GGS_REG` 展开成 `static const bool`，靠静态初始化在 `main()` 之前完成注册。

---

## 3. 取参数

脚本是动态类型，参数可能少传、可能类型不对。所以**永远用取值函数，不要直接读 `args[i]`**：

```cpp
double ggsNum(std::vector<Value>& a, size_t i, double def = 0);
int    ggsInt(std::vector<Value>& a, size_t i, int def = 0);
bool   ggsBool(std::vector<Value>& a, size_t i, bool def = false);
std::string ggsStr(std::vector<Value>& a, size_t i, const char* def = "");
```

越界、`null`、类型不符 → 返回默认值，不会崩。这是刻意的设计：**脚本写错不该让游戏进程挂掉**。

```ggs
myFn()                  // ggsInt(args,0,10) 会拿到默认值 10
myFn("abc")             // 同上，字符串不是数字
myFn(3, 4, 5)           // 多传的参数被忽略
```

---

## 4. 造返回值

```cpp
inline Value ggsIntValue(i64 v);
inline Value ggsNumValue(double v);
inline Value ggsBoolValue(bool v);
inline Value ggsStrValue(const std::string& v);
inline Value ggsVoid();          // 等同 null
```

需要返回数组/对象时直接用 `Value` 的构造：

```cpp
Value arr = vArr();              // 空数组
arr.arr->push_back(ggsIntValue(1));
arr.arr->push_back(ggsStrValue("二"));
return arr;
```

`Value` 的定义在 `ggs_value.h`，支持 `null / bool / number / string / array / object / function / handle`。handle 用来在脚本里表示「C++ 那边的对象」（角色、图片、声音），脚本只能通过函数操作它，不能直接改内存。

---

## 5. 拿到上下文

### 5.1 参数里的 `VM&`

```cpp
GGS_FN(ggs_debug_info) {
    std::string msg = "脚本 " + vm.engine->unit().path +
                      " 第 " + vm.engine->unit().curScene + " 场景";
    return ggsStrValue(msg);
}
```

`vm` 能给你：

| 字段 | 含义 |
| --- | --- |
| `vm.engine` | 引擎实例 |
| `vm.now` / `vm.dt` | 当前虚拟时间 / 上一帧耗时 |
| `vm.chunk` | 当前单元的字节码（常量表、函数表） |
| `vm.err` / `vm.errLine` | 出错时填这两个 |
| `vm.globals` | 当前单元的全局变量（`globals[GGS_ME_SLOT]` 就是 `me`） |

### 5.2 `Engine` 上常用的东西

```cpp
Engine* en = engineGlobal();
en->unit()               // 当前脚本单元（path / actorName / scenes / pendingScene）
en->unitAt(i)            // 第 i 个单元
en->getActor(id)         // 按句柄取角色
en->getActorByName("player")
en->addActor()           // 建角色，返回指针；id 在 a->id
en->removeActor(id)
en->loadImageCached("hero.png")
en->playSound(clipId, 0.8)
en->addTimer(2.0, false, fnValue)      // 2 秒后调一次
en->goScene("level2")
en->setError("出错了")                  // 让脚本以错误结束
```

> `en->unit()` 依赖「当前正在跑哪个单元」，引擎在帧循环里切好。**在异步回调里不要缓存 `Engine&` 去跨单元使用**——用 `en->unitAt(i)` 明确指定。

---

## 6. 交互示例：读键盘 + 改角色

```cpp
#include "ggs_bind.h"
#include "ggs_engine.h"

// 返回角色是否站在地面上（演示怎么读引擎状态）
GGS_FN(ggs_on_ground) {
    Actor* a = engineGlobal()->getActor(ggsInt(args, 0));
    if (!a) return ggsBoolValue(false);
    // 简化：y 超过画面高度 80% 当作落地
    return ggsBoolValue(a->y > engineGlobal()->winH * 0.8);
}
GGS_REG(ggs_on_ground, "onGround", "onGround(角色)", "角色是否在地面上", 1, 1);

// 给角色加一个持续的速度（例如被击飞）
GGS_FN(ggs_knockback) {
    Actor* a = engineGlobal()->getActor(ggsInt(args, 0));
    double fx = ggsNum(args, 1), fy = ggsNum(args, 2, -1);
    if (!a) return ggsVoid();
    a->vx += fx;
    a->vy += fy;
    a->autoMove = true;         // 交给引擎统一积分
    return ggsVoid();
}
GGS_REG(ggs_knockback, "knockback", "knockback(角色, x, y)", "给角色一个冲量", 1, 3);
```

```ggs
loop() {
    if (hit(me, "spike")) {
        knockback(me, -300, -200);
    }
    if (onGround(me)) { canJump = true; }
}
```

---

## 7. 异步与回调

原生函数**同步**执行，不能 `wait`。要延时做事，让引擎登记计时器：

```cpp
GGS_FN(ggs_delayed_print) {
    Engine* en = engineGlobal();
    std::string text = ggsStr(args, 0, "hello");
    double sec = ggsNum(args, 1, 1);
    Value fn = vNull();
    // 也可以让脚本传一个函数进来，到点由引擎在对应单元里起任务执行
    en->addTimer(sec, false, fn);
    printf("%s\n", text.c_str());
    return ggsVoid();
}
```

要让脚本传回调，把闭包/函数值原样存进 `addTimer` 的 `Value fn` 里即可——引擎触发时会 `spawnTaskIn(unit, ...)`，回到登记它的那个脚本单元。

---

## 8. 错误处理

```cpp
GGS_FN(ggs_must) {
    Actor* a = engineGlobal()->getActor(ggsInt(args, 0, -1));
    if (!a) {
        // 让脚本以「第几行调用」的形式报错，编辑器会在控制台里标出来
        vm.setError(0, "must() 需要一个有效角色");
        return vNull();
    }
    return vNull();
}
```

`vm.setError(task, msg, line)` 之后，当前任务终止，错误串带文件名和行号抛给编辑器。**不要直接 `exit()` 或 `abort()`**——一个脚本写错不该关掉整个游戏。

---

## 9. 注册表与优先级

- 内置函数在 `ggs_native.cpp` 的 `TABLE` 里，**优先匹配**；
- 用户函数存在独立的指针数组里，保证 `NativeDef` 的 `name/sig/doc` 的 `c_str()` 指针稳定（这是踩过的坑：`std::string` 搬家会让指针悬空）；
- 同名用户函数**不会**覆盖内置。想改 `print` 的行为请改内置源码，别指望注册覆盖——这是为了防止宿主程序悄悄改变脚本语义。

查看当前所有函数：

```
engine\bin\ggplayer.exe --symbols
```

输出是 JSON，编辑器就是拿它填函数库和补全的。

---

## 10. 检查清单

写新函数前对照一遍：

- [ ] 取参数只走 `ggsInt/ggsNum/ggsBool/ggsStr`，给了合理默认值
- [ ] `getActor()` 返回值判空
- [ ] 不缓存跨单元的 `Engine&`／`ScriptUnit&`
- [ ] 出错时 `vm.setError()` 而不是崩溃
- [ ] `GGS_REG` 的 `mn/mx` 和实际读取的参数个数一致（影响编辑器提示）
- [ ] 名字不和内置重名
- [ ] 重新编译后跑一遍 `--symbols`，确认新函数在列表里
