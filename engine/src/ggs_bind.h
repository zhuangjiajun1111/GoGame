// GoGameScript 原生函数绑定（C++ 函数直接暴露给脚本）
//
// 两种用法：
//   1) 静态注册（推荐，写进 ggs_user.cpp，重新编译引擎即可）：
//        GGS_FN(rand_int) {
//            int a = ggsInt(args, 0), b = ggsInt(args, 1, 100);
//            return ggsIntValue(a + rand() % (b - a + 1));
//        }
//        GGS_REG(rand_int, "randInt", "randInt(min, max)", "返回 [min,max] 的随机整数", 0, 2);
//      编译后脚本里就能直接写 randInt(1, 6)。
//
//   2) 运行时注册（宿主程序嵌入引擎时用）：
//        ggsRegisterNative("myFn", myFn, "myFn(a)", "说明", 1, 1);
//
// 注意：脚本侧名字区分大小写；参数/返回值只用 Value（见 ggs_value.h）。
#ifndef GGS_BIND_H
#define GGS_BIND_H

#include "ggs_value.h"
#include <string>
#include <vector>

struct VM;

// 原生函数签名：第一个参数是调用它的虚拟机（可以拿到当前脚本上下文），第二个是实参
typedef Value (*GgsNativeFn)(VM& vm, std::vector<Value>& args);

// 注册一个原生函数。minArgs/maxArgs 只用于文档与补全，运行时不检查。
void ggsRegisterNative(const char* name, GgsNativeFn fn,
                       const char* sig, const char* doc,
                       int minArgs, int maxArgs);

// 已注册的用户函数数量（内置函数不算）
int ggsUserNativeCount();

// ---------------- 写函数时的小工具 ----------------
// 实参取值：越界或用错类型时返回默认值，不会崩
double ggsNum(std::vector<Value>& a, size_t i, double def = 0);
int ggsInt(std::vector<Value>& a, size_t i, int def = 0);
bool ggsBool(std::vector<Value>& a, size_t i, bool def = false);
std::string ggsStr(std::vector<Value>& a, size_t i, const char* def = "");

// 返回值构造
inline Value ggsIntValue(i64 v) { return vInt(v); }
inline Value ggsNumValue(double v) { return vNum(v); }
inline Value ggsBoolValue(bool v) { return vBool(v); }
inline Value ggsStrValue(const std::string& v) { return vStr(v); }
inline Value ggsVoid() { return vNull(); }

// 定义函数的写法
#define GGS_FN(name) static Value name(VM& vm, std::vector<Value>& args)
// 注册（同一文件里静态初始化，引擎启动前完成）
#define GGS_REG(fn, name, sig, doc, mn, mx)                                    \
    static const bool _ggs_reg_##fn =                                          \
        (ggsRegisterNative(name, fn, sig, doc, mn, mx), true)

#endif
