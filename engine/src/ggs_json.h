// 极简 JSON 解析器（只做读，够解析 project.json 用）
// 设计：不用异常、不依赖第三方库，出错返回 false 并给出行号。
#ifndef GGS_JSON_H
#define GGS_JSON_H

#include <string>
#include <vector>

struct JVal {
    enum T { NUL = 0, BOOL, NUM, STR, ARR, OBJ };
    T t;
    bool b;
    double n;
    std::string s;
    std::vector<JVal> arr;
    std::vector<std::string> keys;   // OBJ 的键（与 arr 一一对应，保持顺序）

    JVal() : t(NUL), b(false), n(0) {}
    bool isNull() const { return t == NUL; }
    bool isObj() const { return t == OBJ; }
    bool isArr() const { return t == ARR; }
    bool isNum() const { return t == NUM; }

    const JVal* get(const char* key) const;      // OBJ 取字段，找不到返回 0
    std::string str(const char* key, const char* def = "") const;
    std::string str(const char* key, const std::string& def) const;
    double num(const char* key, double def = 0) const;
    bool boolean(const char* key, bool def = false) const;
    int size() const { return (int)arr.size(); }
    const JVal& at(int i) const { return arr[i]; }
};

bool jsonParse(const std::string& text, JVal& out, std::string& err);

// 写 JSON 时用的小工具（导出 project.json 用）
std::string jsonEscape(const std::string& s);

#endif
