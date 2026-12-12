// GoGameScript 内置函数注册表
#ifndef GGS_NATIVE_H
#define GGS_NATIVE_H

#include "ggs_value.h"

struct VM;

struct NativeDef {
    const char* name;
    int minA;
    int maxA;
    const char* sig;   // 参数签名（补全提示用）
    const char* doc;   // 一句话说明
    NativeFn fn;
};

int ggsNativeCount();
const NativeDef* ggsNativeAt(int i);
int ggsNativeFind(const char* name);
// 生成 JSON（编辑器补全用）
std::string ggsNativesJson();

// 由运行时注册（在 ggs_native.cpp 内定义）
extern const NativeDef* ggsNativeTable;
extern int ggsNativeTableSize;

#endif
