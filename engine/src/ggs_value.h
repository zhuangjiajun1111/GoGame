// GoGameScript - 值系统（脚本运行时的动态值）
// 设计目标：C++11 可编译、无第三方依赖、可移植到 ESP32（不依赖 STL 以外的东西）
#ifndef GGS_VALUE_H
#define GGS_VALUE_H

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef long long i64;

enum VType {
    V_NULL = 0,
    V_INT,
    V_FLOAT,
    V_BOOL,
    V_STR,
    V_ARR,
    V_OBJ,
    V_FUNC,     // 函数引用，n = 函数索引
    V_HANDLE    // 引擎对象句柄，h = 索引，ht = 类型
};

// 原生对象类型
enum HandleType {
    H_NONE = 0,
    H_IMAGE,
    H_ACTOR,
    H_AUDIO,
    H_TASK,
    H_TWEEN,
    H_TIMER,
    H_PARTICLE,
    H_SHAPE,
    H_ANY
};

struct GRef {
    virtual ~GRef() {}
};

struct Value;

struct GStr : GRef {
    std::string s;
    GStr() {}
    GStr(const std::string& v) : s(v) {}
};

struct GArr : GRef {
    std::vector<Value> v;
};

struct GObj : GRef {
    std::map<std::string, Value> m;
    std::vector<std::string> keys; // 保持插入顺序（遍历用）
};

struct VM;

typedef Value (*NativeFn)(VM& vm, std::vector<Value>& args);

struct Value {
    VType t;
    double n;
    int h;
    int ht;
    std::shared_ptr<GRef> ref;

    Value() : t(V_NULL), n(0), h(-1), ht(0) {}
    Value(const Value& o) : t(o.t), n(o.n), h(o.h), ht(o.ht), ref(o.ref) {}
    Value& operator=(const Value& o) {
        t = o.t; n = o.n; h = o.h; ht = o.ht; ref = o.ref; return *this;
    }
};

inline Value vNull() { return Value(); }
inline Value vInt(i64 i) { Value v; v.t = V_INT; v.n = (double)i; return v; }
inline Value vFloat(double d) { Value v; v.t = V_FLOAT; v.n = d; return v; }
inline Value vNum(double d) {
    Value v;
    if (d == (double)(i64)d && std::fabs(d) < 9.0e15) { v.t = V_INT; v.n = (double)(i64)d; }
    else { v.t = V_FLOAT; v.n = d; }
    return v;
}
inline Value vBool(bool b) { Value v; v.t = V_BOOL; v.n = b ? 1 : 0; return v; }
inline Value vStr(const std::string& s) {
    Value v; v.t = V_STR;
    GStr* g = new GStr(s); v.ref = std::shared_ptr<GRef>(g);
    return v;
}
inline Value vArr() { Value v; v.t = V_ARR; v.ref = std::shared_ptr<GRef>(new GArr()); return v; }
inline Value vObj() { Value v; v.t = V_OBJ; v.ref = std::shared_ptr<GRef>(new GObj()); return v; }
inline Value vFunc(int idx) { Value v; v.t = V_FUNC; v.n = idx; return v; }
inline Value vHandle(int idx, int type) { Value v; v.t = V_HANDLE; v.h = idx; v.ht = type; return v; }

inline bool isNum(const Value& v) { return v.t == V_INT || v.t == V_FLOAT; }
inline bool isTruthy(const Value& v) {
    switch (v.t) {
        case V_NULL: return false;
        case V_BOOL: case V_INT: case V_FLOAT: return v.n != 0;
        case V_STR: { const GStr* s = (const GStr*)v.ref.get(); return s && !s->s.empty(); }
        default: return true;
    }
}
inline double toNum(const Value& v) {
    switch (v.t) {
        case V_INT: case V_FLOAT: case V_BOOL: return v.n;
        case V_STR: { const GStr* s = (const GStr*)v.ref.get(); return s ? atof(s->s.c_str()) : 0; }
        case V_NULL: return 0;
        case V_HANDLE: return (double)v.h;
        default: return 0;
    }
}
inline i64 toInt(const Value& v) { return (i64)toNum(v); }

std::string valToStr(const Value& v);
std::string valRepr(const Value& v);
const char* valTypeName(const Value& v);
bool valEquals(const Value& a, const Value& b);

inline GArr* asArr(const Value& v) { return v.t == V_ARR ? (GArr*)v.ref.get() : 0; }
inline GObj* asObj(const Value& v) { return v.t == V_OBJ ? (GObj*)v.ref.get() : 0; }
inline std::string asStr(const Value& v) {
    if (v.t == V_STR) { GStr* s = (GStr*)v.ref.get(); if (s) return s->s; }
    return "";
}

// 小工具
inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }

#endif
