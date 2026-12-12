// GoGameScript 虚拟机实现
#include "ggs_vm.h"
#include "ggs_engine.h"
#include <cstdio>
#include <cstring>
#include <ctime>

// ---------- 值转字符串 ----------
static std::string numToStr(double d) {
    if (d == (double)(i64)d && std::fabs(d) < 9.0e15) {
        char b[32]; snprintf(b, sizeof(b), "%lld", (long long)d); return b;
    }
    char b[64];
    snprintf(b, sizeof(b), "%.6g", d);
    return b;
}

std::string valToStr(const Value& v) {
    switch (v.t) {
        case V_NULL: return "null";
        case V_INT: case V_FLOAT: return numToStr(v.n);
        case V_BOOL: return v.n != 0 ? "true" : "false";
        case V_STR: return asStr(v);
        case V_ARR: {
            GArr* a = asArr(v);
            std::string s = "[";
            if (a) for (size_t i = 0; i < a->v.size(); i++) {
                if (i) s += ", ";
                s += valRepr(a->v[i]);
            }
            s += "]";
            return s;
        }
        case V_OBJ: {
            GObj* o = asObj(v);
            std::string s = "{";
            if (o) {
                bool first = true;
                for (size_t i = 0; i < o->keys.size(); i++) {
                    std::map<std::string, Value>::iterator it = o->m.find(o->keys[i]);
                    if (it == o->m.end()) continue;
                    if (!first) s += ", ";
                    first = false;
                    s += o->keys[i] + ": " + valRepr(it->second);
                }
            }
            s += "}";
            return s;
        }
        case V_FUNC: return "<函数>";
        case V_HANDLE: {
            const char* nm = "对象";
            switch (v.ht) {
                case H_IMAGE: nm = "图片"; break;
                case H_ACTOR: nm = "角色"; break;
                case H_AUDIO: nm = "音频"; break;
                case H_TASK: nm = "任务"; break;
                case H_TWEEN: nm = "补间"; break;
                case H_TIMER: nm = "定时器"; break;
                case H_PARTICLE: nm = "粒子"; break;
                default: break;
            }
            return "<" + std::string(nm) + "#" + std::to_string(v.h) + ">";
        }
    }
    return "";
}

std::string valRepr(const Value& v) {
    if (v.t == V_STR) return "\"" + valToStr(v) + "\"";
    return valToStr(v);
}

const char* valTypeName(const Value& v) {
    switch (v.t) {
        case V_NULL: return "空";
        case V_INT: return "整数";
        case V_FLOAT: return "小数";
        case V_BOOL: return "真假";
        case V_STR: return "字符串";
        case V_ARR: return "数组";
        case V_OBJ: return "对象";
        case V_FUNC: return "函数";
        case V_HANDLE: return "对象";
    }
    return "?";
}

bool valEquals(const Value& a, const Value& b) {
    if (isNum(a) && isNum(b)) return a.n == b.n;
    if (a.t != b.t) {
        if (a.t == V_NULL || b.t == V_NULL) return false;
        if (isNum(a) && isNum(b)) return a.n == b.n;
        return false;
    }
    switch (a.t) {
        case V_NULL: return true;
        case V_BOOL: return a.n == b.n;
        case V_STR: return asStr(a) == asStr(b);
        case V_HANDLE: return a.h == b.h && a.ht == b.ht;
        case V_FUNC: return a.n == b.n;
        default: return a.ref.get() == b.ref.get();
    }
}

// ---------- 常量池工具 ----------
static void putU32(std::string& s, unsigned v) {
    s += (char)(v & 0xFF); s += (char)((v >> 8) & 0xFF); s += (char)((v >> 16) & 0xFF); s += (char)((v >> 24) & 0xFF);
}
static unsigned getU32(const std::string& s, size_t& p) {
    if (p + 4 > s.size()) return 0;
    unsigned v = (unsigned char)s[p] | ((unsigned char)s[p + 1] << 8) | ((unsigned char)s[p + 2] << 16) | ((unsigned char)s[p + 3] << 24);
    p += 4; return v;
}
static void putStr(std::string& s, const std::string& v) {
    putU32(s, (unsigned)v.size());
    s += v;
}
static std::string getStr(const std::string& s, size_t& p) {
    unsigned n = getU32(s, p);
    if (p + n > s.size()) { p = s.size(); return ""; }
    std::string r = s.substr(p, n);
    p += n;
    return r;
}
static void putD(std::string& s, double d) {
    char b[8]; memcpy(b, &d, 8); s.append(b, 8);
}
static double getD(const std::string& s, size_t& p) {
    if (p + 8 > s.size()) { p = s.size(); return 0; }
    double d; memcpy(&d, s.data() + p, 8); p += 8; return d;
}

bool chunkSerialize(const Chunk& c, std::string& out) {
    out.clear();
    out += "GGSB";
    putU32(out, 3);
    putU32(out, (unsigned)c.nglobals);
    putU32(out, (unsigned)c.consts.size());
    for (size_t i = 0; i < c.consts.size(); i++) {
        const Value& v = c.consts[i];
        out += (char)v.t;
        if (v.t == V_STR) putStr(out, asStr(v));
        else if (v.t == V_INT || v.t == V_FLOAT) putD(out, v.n);
    }
    putU32(out, (unsigned)c.scenes.size());
    for (size_t i = 0; i < c.scenes.size(); i++) putStr(out, c.scenes[i]);
    putU32(out, (unsigned)c.funcs.size());
    for (size_t i = 0; i < c.funcs.size(); i++) {
        const FuncDef& f = c.funcs[i];
        putStr(out, f.name);
        putU32(out, (unsigned)f.nparams);
        putU32(out, (unsigned)f.nlocals);
        out += (char)(f.isAsync ? 1 : 0);
        putU32(out, (unsigned)f.code.size());
        for (size_t k = 0; k < f.code.size(); k++) {
            out += (char)f.code[k].op;
            putU32(out, (unsigned)f.code[k].a);
            putU32(out, (unsigned)f.code[k].b);
        }
        for (size_t k = 0; k < f.lines.size(); k++) putU32(out, (unsigned)f.lines[k]);
    }
    return true;
}

bool chunkDeserialize(Chunk& c, const std::string& data) {
    if (data.size() < 8 || data.compare(0, 4, "GGSB") != 0) return false;
    size_t p = 4;
    unsigned ver = getU32(data, p);
    (void)ver;
    c.consts.clear(); c.funcs.clear(); c.funcIndex.clear(); c.scenes.clear();
    c.nglobals = (int)getU32(data, p);
    unsigned nc = getU32(data, p);
    for (unsigned i = 0; i < nc; i++) {
        if (p >= data.size()) return false;
        int t = (unsigned char)data[p++];
        Value v;
        if (t == V_STR) v = vStr(getStr(data, p));
        else if (t == V_INT) v = vInt((i64)getD(data, p));
        else if (t == V_FLOAT) v = vFloat(getD(data, p));
        else if (t == V_BOOL) v = vBool(getD(data, p) != 0);
        c.consts.push_back(v);
    }
    unsigned ns = getU32(data, p);
    for (unsigned i = 0; i < ns; i++) c.scenes.push_back(getStr(data, p));
    unsigned nf = getU32(data, p);
    for (unsigned i = 0; i < nf; i++) {
        FuncDef f;
        f.name = getStr(data, p);
        f.nparams = (int)getU32(data, p);
        f.nlocals = (int)getU32(data, p);
        f.isAsync = (p < data.size() && data[p++] != 0);
        unsigned ncode = getU32(data, p);
        for (unsigned k = 0; k < ncode; k++) {
            Instr in;
            if (p >= data.size()) return false;
            in.op = (unsigned char)data[p++];
            in.a = (int)getU32(data, p);
            in.b = (int)getU32(data, p);
            f.code.push_back(in);
        }
        for (unsigned k = 0; k < ncode; k++) f.lines.push_back((int)getU32(data, p));
        c.funcs.push_back(f);
        c.funcIndex[f.name] = (int)c.funcs.size() - 1;
    }
    return true;
}

bool chunkSave(const Chunk& c, const std::string& path) {
    std::string d;
    chunkSerialize(c, d);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fwrite(d.data(), 1, d.size(), f);
    fclose(f);
    return true;
}

bool chunkLoad(Chunk& c, const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string d;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) d.append(buf, n);
    fclose(f);
    return chunkDeserialize(c, d);
}

// ---------- VM ----------
VM::VM() : chunk(0), nextTaskId(1), now(0), dt(0), errLine(0), engine(0), instrBudget(100000) {}
VM::~VM() { killAll(); }

void VM::killAll() {
    for (size_t i = 0; i < tasks.size(); i++) delete tasks[i];
    tasks.clear();
}

void VM::reset(Chunk* c) {
    killAll();
    chunk = c;
    globals.assign(c ? c->nglobals : 0, vNull());
    gnames.clear();
    err.clear();
    errLine = 0;
}

int VM::findGlobal(const std::string& n) {
    std::map<std::string, int>::iterator it = gnames.find(n);
    return it == gnames.end() ? -1 : it->second;
}
int VM::declareGlobal(const std::string& n) {
    int s = (int)globals.size();
    globals.push_back(vNull());
    gnames[n] = s;
    return s;
}

Task* VM::findTask(int id) {
    for (size_t i = 0; i < tasks.size(); i++) if (tasks[i]->id == id) return tasks[i];
    return 0;
}

void VM::setError(Task* t, const std::string& msg, int line) {
    char buf[512];
    snprintf(buf, sizeof(buf), "第 %d 行：%s", line, msg.c_str());
    t->err = buf;
    t->state = TS_ERROR;
    if (err.empty()) { err = buf; errLine = line; }
}

Task* VM::spawnFunc(int fidx, std::vector<Value>& args, bool isMain) {
    if (!chunk || fidx < 0 || fidx >= (int)chunk->funcs.size()) return 0;
    Task* t = new Task();
    t->id = nextTaskId++;
    t->isMain = isMain;
    FuncDef& fd = chunk->funcs[fidx];
    t->stack.assign(fd.nlocals, vNull());
    for (size_t i = 0; i < args.size() && i < (size_t)fd.nparams; i++) t->stack[i] = args[i];
    Frame f;
    f.fidx = fidx; f.ip = 0; f.base = 0;
    t->frames.push_back(f);
    t->state = TS_READY;
    t->name = fd.name;
    tasks.push_back(t);
    return t;
}

// 数值运算
static Value opAdd(const Value& a, const Value& b) {
    if (a.t == V_STR || b.t == V_STR) return vStr(valToStr(a) + valToStr(b));
    return vNum(toNum(a) + toNum(b));
}

static bool idxGet(VM& vm, Task* t, const Value& obj, const Value& idx, Value& out, const char** err) {
    if (obj.t == V_ARR) {
        GArr* a = asArr(obj);
        int i = (int)toInt(idx);
        if (!a) { out = vNull(); return true; }
        if (i < 0) i += (int)a->v.size();
        if (i < 0 || i >= (int)a->v.size()) { out = vNull(); return true; }
        out = a->v[i];
        return true;
    }
    if (obj.t == V_STR) {
        std::string s = asStr(obj);
        int i = (int)toInt(idx);
        if (i < 0) i += (int)s.size();
        if (i < 0 || i >= (int)s.size()) { out = vStr(""); return true; }
        out = vStr(std::string(1, s[i]));
        return true;
    }
    if (obj.t == V_OBJ) {
        GObj* o = asObj(obj);
        std::string k = valToStr(idx);
        std::map<std::string, Value>::iterator it = o->m.find(k);
        out = (it == o->m.end()) ? vNull() : it->second;
        return true;
    }
    if (obj.t == V_NULL) { *err = "对空值取下标"; return false; }
    (void)vm; (void)t;
    *err = "这个值不能用下标访问";
    return false;
}

static bool idxSet(const Value& obj, const Value& idx, const Value& val, const char** err) {
    if (obj.t == V_ARR) {
        GArr* a = asArr(obj);
        if (!a) { *err = "数组无效"; return false; }
        int i = (int)toInt(idx);
        if (i < 0) i += (int)a->v.size();
        if (i < 0) { *err = "数组下标不能是负数"; return false; }
        while ((int)a->v.size() <= i) a->v.push_back(vNull());
        a->v[i] = val;
        return true;
    }
    if (obj.t == V_OBJ) {
        GObj* o = asObj(obj);
        std::string k = valToStr(idx);
        if (o->m.find(k) == o->m.end()) o->keys.push_back(k);
        o->m[k] = val;
        return true;
    }
    *err = "这个值不能用下标赋值";
    return false;
}

static bool fieldGet(VM& vm, const Value& obj, const std::string& name, Value& out, const char** err) {
    if (obj.t == V_OBJ) {
        GObj* o = asObj(obj);
        std::map<std::string, Value>::iterator it = o->m.find(name);
        out = (it == o->m.end()) ? vNull() : it->second;
        return true;
    }
    if (obj.t == V_NULL) { *err = "对空值取属性"; return false; }
    if (vm.engine && engineFieldGet(&vm, obj, name, out)) return true;
    std::string m = "'" + name + "' 这个属性不存在";
    *err = m.c_str();
    return false;
}

static bool fieldSet(const Value& obj, const std::string& name, const Value& val, const char** err) {
    if (obj.t == V_OBJ) {
        GObj* o = asObj(obj);
        if (o->m.find(name) == o->m.end()) o->keys.push_back(name);
        o->m[name] = val;
        return true;
    }
    if (obj.t == V_HANDLE && engineFieldSet(obj, name, val, err)) return true;
    if (obj.t == V_NULL) { *err = "对空值设置属性"; return false; }
    std::string m = "'" + name + "' 这个属性不能这样赋值";
    *err = m.c_str();
    return false;
}

// 内建方法（数组/字符串/对象）
static bool coreMethod(VM& vm, const Value& recv, const std::string& name, std::vector<Value>& args, Value& out) {
    if (recv.t == V_ARR) {
        GArr* a = asArr(recv);
        if (!a) return false;
        if (name == "len" || name == "length" || name == "size") { out = vInt((i64)a->v.size()); return true; }
        if (name == "push" || name == "add" || name == "append") { for (size_t i = 0; i < args.size(); i++) a->v.push_back(args[i]); out = vNull(); return true; }
        if (name == "pop") {
            if (a->v.empty()) { out = vNull(); return true; }
            out = a->v.back(); a->v.pop_back(); return true;
        }
        if (name == "shift") {
            if (a->v.empty()) { out = vNull(); return true; }
            out = a->v[0]; a->v.erase(a->v.begin()); return true;
        }
        if (name == "insert") {
            int i = (int)toInt(args.empty() ? vInt(0) : args[0]);
            Value v = args.size() > 1 ? args[1] : vNull();
            if (i < 0) i = 0;
            if (i > (int)a->v.size()) i = (int)a->v.size();
            a->v.insert(a->v.begin() + i, v);
            out = vNull(); return true;
        }
        if (name == "remove") {
            int i = (int)toInt(args.empty() ? vInt(0) : args[0]);
            if (i >= 0 && i < (int)a->v.size()) a->v.erase(a->v.begin() + i);
            out = vNull(); return true;
        }
        if (name == "clear") { a->v.clear(); out = vNull(); return true; }
        if (name == "indexOf" || name == "find") {
            for (size_t i = 0; i < a->v.size(); i++)
                if (!args.empty() && valEquals(a->v[i], args[0])) { out = vInt((i64)i); return true; }
            out = vInt(-1); return true;
        }
        if (name == "has" || name == "contains") {
            for (size_t i = 0; i < a->v.size(); i++)
                if (!args.empty() && valEquals(a->v[i], args[0])) { out = vBool(true); return true; }
            out = vBool(false); return true;
        }
        if (name == "join") {
            std::string sep = args.empty() ? "," : valToStr(args[0]);
            std::string s;
            for (size_t i = 0; i < a->v.size(); i++) { if (i) s += sep; s += valToStr(a->v[i]); }
            out = vStr(s); return true;
        }
        if (name == "reverse") {
            for (size_t i = 0, j = a->v.size(); i + 1 < j; i++, j--) { Value tmp = a->v[i]; a->v[i] = a->v[j - 1]; a->v[j - 1] = tmp; }
            out = recv; return true;
        }
        if (name == "copy" || name == "clone") {
            Value n = vArr();
            GArr* d = asArr(n);
            d->v = a->v;
            out = n; return true;
        }
        if (name == "sort") {
            // 简单插入排序（小数组够用）
            for (size_t i = 1; i < a->v.size(); i++) {
                Value key = a->v[i];
                size_t j = i;
                while (j > 0 && toNum(a->v[j - 1]) > toNum(key)) { a->v[j] = a->v[j - 1]; j--; }
                a->v[j] = key;
            }
            out = recv; return true;
        }
    }
    if (recv.t == V_STR) {
        std::string s = asStr(recv);
        if (name == "len" || name == "length" || name == "size") { out = vInt((i64)s.size()); return true; }
        if (name == "upper") { for (size_t i = 0; i < s.size(); i++) if (s[i] >= 'a' && s[i] <= 'z') s[i] -= 32; out = vStr(s); return true; }
        if (name == "lower") { for (size_t i = 0; i < s.size(); i++) if (s[i] >= 'A' && s[i] <= 'Z') s[i] += 32; out = vStr(s); return true; }
        if (name == "sub" || name == "substr") {
            int a0 = (int)toInt(args.empty() ? vInt(0) : args[0]);
            int a1 = args.size() > 1 ? a0 + (int)toInt(args[1]) : (int)s.size();
            if (a0 < 0) a0 = 0;
            if (a0 > (int)s.size()) a0 = (int)s.size();
            if (a1 < a0) a1 = a0;
            if (a1 > (int)s.size()) a1 = (int)s.size();
            out = vStr(s.substr(a0, a1 - a0)); return true;
        }
        if (name == "find" || name == "indexOf") {
            size_t p = s.find(args.empty() ? "" : valToStr(args[0]));
            out = vInt(p == std::string::npos ? -1 : (i64)p); return true;
        }
        if (name == "split") {
            std::string sep = args.empty() ? " " : valToStr(args[0]);
            Value arr = vArr();
            GArr* aa = asArr(arr);
            if (sep.empty()) { for (size_t i = 0; i < s.size(); i++) aa->v.push_back(vStr(std::string(1, s[i]))); }
            else {
                size_t pos = 0;
                for (;;) {
                    size_t q = s.find(sep, pos);
                    if (q == std::string::npos) { aa->v.push_back(vStr(s.substr(pos))); break; }
                    aa->v.push_back(vStr(s.substr(pos, q - pos)));
                    pos = q + sep.size();
                }
            }
            out = arr; return true;
        }
        if (name == "replace") {
            if (args.size() < 2) { out = recv; return true; }
            std::string from = valToStr(args[0]), to = valToStr(args[1]);
            if (!from.empty()) {
                size_t p = 0;
                while ((p = s.find(from, p)) != std::string::npos) { s.replace(p, from.size(), to); p += to.size(); }
            }
            out = vStr(s); return true;
        }
        if (name == "trim") {
            size_t a0 = s.find_first_not_of(" \t\r\n");
            size_t a1 = s.find_last_not_of(" \t\r\n");
            if (a0 == std::string::npos) out = vStr("");
            else out = vStr(s.substr(a0, a1 - a0 + 1));
            return true;
        }
        if (name == "startsWith") { out = vBool(s.compare(0, valToStr(args.empty() ? vStr("") : args[0]).size(), valToStr(args.empty() ? vStr("") : args[0])) == 0); return true; }
        if (name == "endsWith") {
            std::string suf = args.empty() ? "" : valToStr(args[0]);
            out = vBool(s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0);
            return true;
        }
        if (name == "charAt") { int i = (int)toInt(args.empty() ? vInt(0) : args[0]); out = vStr(i >= 0 && i < (int)s.size() ? std::string(1, s[i]) : ""); return true; }
    }
    if (recv.t == V_OBJ) {
        GObj* o = asObj(recv);
        if (name == "keys") {
            Value arr = vArr(); GArr* aa = asArr(arr);
            for (size_t i = 0; i < o->keys.size(); i++) aa->v.push_back(vStr(o->keys[i]));
            out = arr; return true;
        }
        if (name == "values") {
            Value arr = vArr(); GArr* aa = asArr(arr);
            for (size_t i = 0; i < o->keys.size(); i++) {
                std::map<std::string, Value>::iterator it = o->m.find(o->keys[i]);
                if (it != o->m.end()) aa->v.push_back(it->second);
            }
            out = arr; return true;
        }
        if (name == "has") {
            out = vBool(o->m.find(args.empty() ? "" : valToStr(args[0])) != o->m.end());
            return true;
        }
        if (name == "get") {
            std::string k = args.empty() ? "" : valToStr(args[0]);
            std::map<std::string, Value>::iterator it = o->m.find(k);
            if (it != o->m.end()) out = it->second;
            else out = args.size() > 1 ? args[1] : vNull();
            return true;
        }
        if (name == "set") {
            std::string k = args.empty() ? "" : valToStr(args[0]);
            if (o->m.find(k) == o->m.end()) o->keys.push_back(k);
            o->m[k] = args.size() > 1 ? args[1] : vNull();
            out = vNull(); return true;
        }
        if (name == "remove") {
            std::string k = args.empty() ? "" : valToStr(args[0]);
            o->m.erase(k);
            for (size_t i = 0; i < o->keys.size(); i++) if (o->keys[i] == k) { o->keys.erase(o->keys.begin() + i); break; }
            out = vNull(); return true;
        }
    }
    (void)vm;
    return false;
}

bool VM::step(Task* t) {
    if (t->state == TS_DONE || t->state == TS_ERROR) return true;
    t->state = TS_READY;
    while (!t->frames.empty()) {
        int budget = instrBudget;
        while (budget-- > 0) {
            if (t->frames.empty()) return true;
            Frame& fr = t->frames.back();
            FuncDef& fd = chunk->funcs[fr.fidx];
            if (fr.ip >= fd.code.size()) {
                // 隐式返回
                int base = fr.base;
                t->stack.resize(base);
                t->frames.pop_back();
                if (t->frames.empty()) { t->state = TS_DONE; t->ret = vNull(); return true; }
                t->stack.push_back(vNull());
                continue;
            }
            Instr in = fd.code[fr.ip];
            int line = fr.ip < fd.lines.size() ? fd.lines[fr.ip] : 0;
            fr.ip++;
            switch (in.op) {
                case OP_NOP: break;
                case OP_PUSH_NULL: t->stack.push_back(vNull()); break;
                case OP_PUSH_TRUE: t->stack.push_back(vBool(true)); break;
                case OP_PUSH_FALSE: t->stack.push_back(vBool(false)); break;
                case OP_PUSH_CONST:
                    if (in.a >= 0 && in.a < (int)chunk->consts.size()) t->stack.push_back(chunk->consts[in.a]);
                    else t->stack.push_back(vNull());
                    break;
                case OP_PUSH_FUNC: t->stack.push_back(vFunc(in.a)); break;
                case OP_LOAD_LOCAL: {
                    int idx = fr.base + in.a;
                    if (idx >= 0 && idx < (int)t->stack.size()) t->stack.push_back(t->stack[idx]);
                    else t->stack.push_back(vNull());
                    break;
                }
                case OP_STORE_LOCAL: {
                    Value v = t->stack.back(); t->stack.pop_back();
                    int idx = fr.base + in.a;
                    if (idx >= 0 && idx < (int)t->stack.size()) t->stack[idx] = v;
                    break;
                }
                case OP_LOAD_GLOBAL:
                    if (in.a >= 0 && in.a < (int)globals.size()) t->stack.push_back(globals[in.a]);
                    else t->stack.push_back(vNull());
                    break;
                case OP_STORE_GLOBAL:
                case OP_DEF_GLOBAL: {
                    Value v = t->stack.back(); t->stack.pop_back();
                    if (in.a >= (int)globals.size()) globals.resize(in.a + 1, vNull());
                    globals[in.a] = v;
                    break;
                }
                case OP_POP: {
                    size_t minSz = (size_t)fr.base + fd.nlocals;
                    if (t->stack.size() > minSz) t->stack.pop_back();
                    break;
                }
                case OP_DUP:
                    if (!t->stack.empty()) t->stack.push_back(t->stack.back());
                    break;
                case OP_ADD: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(opAdd(a, b)); break; }
                case OP_SUB: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vNum(toNum(a) - toNum(b))); break; }
                case OP_MUL: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vNum(toNum(a) * toNum(b))); break; }
                case OP_DIV: {
                    Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back();
                    double d = toNum(b);
                    if (d == 0) { setError(t, "除数不能是 0", line); return true; }
                    t->stack.push_back(vNum(toNum(a) / d)); break;
                }
                case OP_MOD: {
                    Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back();
                    i64 d = toInt(b);
                    if (d == 0) { setError(t, "取余的除数不能是 0", line); return true; }
                    t->stack.push_back(vNum((double)(toInt(a) % d))); break;
                }
                case OP_EQ: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(valEquals(a, b))); break; }
                case OP_NE: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(!valEquals(a, b))); break; }
                case OP_LT: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(toNum(a) < toNum(b))); break; }
                case OP_LE: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(toNum(a) <= toNum(b))); break; }
                case OP_GT: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(toNum(a) > toNum(b))); break; }
                case OP_GE: { Value b = t->stack.back(); t->stack.pop_back(); Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(toNum(a) >= toNum(b))); break; }
                case OP_NEG: { Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vNum(-toNum(a))); break; }
                case OP_NOT: { Value a = t->stack.back(); t->stack.pop_back(); t->stack.push_back(vBool(!isTruthy(a))); break; }
                case OP_JMP: fr.ip = (size_t)in.a; break;
                case OP_JMP_FALSE: { Value c = t->stack.back(); t->stack.pop_back(); if (!isTruthy(c)) fr.ip = (size_t)in.a; break; }
                case OP_JMP_FALSE_KEEP: { if (!isTruthy(t->stack.back())) fr.ip = (size_t)in.a; break; }
                case OP_JMP_TRUE_KEEP: { if (isTruthy(t->stack.back())) fr.ip = (size_t)in.a; break; }
                case OP_CALL: {
                    int nargs = in.a;
                    int base = (int)t->stack.size() - nargs;
                    if (base < 1) { setError(t, "调用出错", line); return true; }
                    Value fv = t->stack[base - 1];
                    if (fv.t != V_FUNC) { setError(t, "'" + valToStr(fv) + "' 不是函数", line); return true; }
                    // 把参数下移一格，覆盖函数值
                    for (int i = 0; i < nargs; i++) t->stack[base - 1 + i] = t->stack[base + i];
                    t->stack.resize(base - 1 + nargs);
                    int nf = (int)fv.n;
                    if (nf < 0 || nf >= (int)chunk->funcs.size()) { setError(t, "函数不存在", line); return true; }
                    FuncDef& nfd = chunk->funcs[nf];
                    if (nargs < nfd.nparams) {
                        t->stack.resize(base - 1 + nargs + (nfd.nparams - nargs), vNull());
                    }
                    t->stack.resize(base - 1 + nfd.nlocals, vNull());
                    Frame nf2;
                    nf2.fidx = nf; nf2.ip = 0; nf2.base = base - 1;
                    t->stack.resize(base - 1 + nfd.nlocals, vNull());
                    t->frames.push_back(nf2);
                    break;
                }
                case OP_CALL_NATIVE: {
                    int nargs = in.b;
                    const NativeDef* nd = ggsNativeAt(in.a);
                    if (!nd) { setError(t, "内置函数不存在", line); return true; }
                    std::vector<Value> args;
                    int base = (int)t->stack.size() - nargs;
                    if (base < 0) base = 0;
                    for (int i = 0; i < nargs; i++) args.push_back(t->stack[base + i]);
                    t->stack.resize(base);
                    Value r = nd->fn(*this, args);
                    if (t->state == TS_ERROR) return true;
                    t->stack.push_back(r);
                    break;
                }
                case OP_CALL_METHOD: {
                    int nargs = in.a;
                    std::string name = (in.b >= 0 && in.b < (int)chunk->consts.size()) ? asStr(chunk->consts[in.b]) : "";
                    int base = (int)t->stack.size() - nargs - 1;
                    if (base < 0) { setError(t, "调用出错", line); return true; }
                    Value recv = t->stack[base];
                    std::vector<Value> args;
                    for (int i = 0; i < nargs; i++) args.push_back(t->stack[base + 1 + i]);
                    t->stack.resize(base);
                    Value out;
                    const char* em = 0;
                    if (coreMethod(*this, recv, name, args, out)) {
                        t->stack.push_back(out);
                        break;
                    }
                    if (recv.t == V_OBJ) {
                        GObj* o = asObj(recv);
                        std::map<std::string, Value>::iterator it = o->m.find(name);
                        if (it != o->m.end()) {
                            if (it->second.t == V_FUNC) {
                                t->stack.push_back(it->second);
                                for (size_t i = 0; i < args.size(); i++) t->stack.push_back(args[i]);
                                {
                                    int n2 = (int)args.size();
                                    int b2 = (int)t->stack.size() - n2;
                                    Value fv = t->stack[b2 - 1];
                                    for (int i = 0; i < n2; i++) t->stack[b2 - 1 + i] = t->stack[b2 + i];
                                    t->stack.resize(b2 - 1 + n2);
                                    int nf = (int)fv.n;
                                    if (nf >= 0 && nf < (int)chunk->funcs.size()) {
                                        FuncDef& nfd = chunk->funcs[nf];
                                        t->stack.resize(b2 - 1 + nfd.nlocals, vNull());
                                        Frame nf2; nf2.fidx = nf; nf2.ip = 0; nf2.base = b2 - 1;
                                        t->frames.push_back(nf2);
                                    } else t->stack.push_back(vNull());
                                }
                                break;
                            }
                        }
                    }
                    if (engineCallMethod(this, recv, name, args, out, &em)) {
                        t->stack.push_back(out);
                        break;
                    }
                    std::string m = "没有方法 '" + name + "'（" + valTypeName(recv) + "）";
                    setError(t, m, line);
                    return true;
                }
                case OP_RET: {
                    Value rv = t->stack.back(); t->stack.pop_back();
                    int base = fr.base;
                    t->stack.resize(base);
                    t->frames.pop_back();
                    if (t->frames.empty()) { t->ret = rv; t->state = TS_DONE; return true; }
                    t->stack.push_back(rv);
                    break;
                }
                case OP_RET_NULL: {
                    int base = fr.base;
                    t->stack.resize(base);
                    t->frames.pop_back();
                    if (t->frames.empty()) { t->ret = vNull(); t->state = TS_DONE; return true; }
                    t->stack.push_back(vNull());
                    break;
                }
                case OP_NEW_ARRAY: {
                    Value a = vArr();
                    GArr* g = asArr(a);
                    int n = in.a;
                    int base = (int)t->stack.size() - n;
                    if (base < 0) base = 0;
                    for (int i = 0; i < n; i++) g->v.push_back(t->stack[base + i]);
                    t->stack.resize(base);
                    t->stack.push_back(a);
                    break;
                }
                case OP_NEW_OBJ: {
                    Value o = vObj();
                    GObj* g = asObj(o);
                    int n = in.a;
                    int base = (int)t->stack.size() - n * 2;
                    if (base < 0) base = 0;
                    for (int i = 0; i < n; i++) {
                        std::string k = valToStr(t->stack[base + i * 2]);
                        Value v = t->stack[base + i * 2 + 1];
                        if (g->m.find(k) == g->m.end()) g->keys.push_back(k);
                        g->m[k] = v;
                    }
                    t->stack.resize(base);
                    t->stack.push_back(o);
                    break;
                }
                case OP_IDX_GET: {
                    Value idx = t->stack.back(); t->stack.pop_back();
                    Value obj = t->stack.back(); t->stack.pop_back();
                    Value out;
                    const char* em = 0;
                    if (!idxGet(*this, t, obj, idx, out, &em)) { setError(t, em, line); return true; }
                    t->stack.push_back(out);
                    break;
                }
                case OP_IDX_SET: {
                    Value val = t->stack.back(); t->stack.pop_back();
                    Value idx = t->stack.back(); t->stack.pop_back();
                    Value obj = t->stack.back(); t->stack.pop_back();
                    const char* em = 0;
                    if (!idxSet(obj, idx, val, &em)) { setError(t, em, line); return true; }
                    break;
                }
                case OP_FIELD_GET: {
                    std::string name = (in.a >= 0 && in.a < (int)chunk->consts.size()) ? asStr(chunk->consts[in.a]) : "";
                    Value obj = t->stack.back(); t->stack.pop_back();
                    Value out;
                    const char* em = 0;
                    if (!fieldGet(*this, obj, name, out, &em)) { setError(t, em, line); return true; }
                    t->stack.push_back(out);
                    break;
                }
                case OP_FIELD_SET: {
                    std::string name = (in.a >= 0 && in.a < (int)chunk->consts.size()) ? asStr(chunk->consts[in.a]) : "";
                    Value val = t->stack.back(); t->stack.pop_back();
                    Value obj = t->stack.back(); t->stack.pop_back();
                    const char* em = 0;
                    if (!fieldSet(obj, name, val, &em)) { setError(t, em, line); return true; }
                    break;
                }
                case OP_WAIT: {
                    Value s = t->stack.back(); t->stack.pop_back();
                    double secs = toNum(s);
                    if (secs < 0) secs = 0;
                    t->waitUntil = now + secs;
                    t->state = secs > 0 ? TS_WAITING : TS_READY;
                    if (secs > 0) return false;
                    break;
                }
                case OP_WAKE: {
                    int nargs = in.a;
                    int base = (int)t->stack.size() - nargs - 1;
                    if (base < 0) { setError(t, "wake 出错", line); return true; }
                    Value fv = t->stack[base];
                    std::vector<Value> args;
                    for (int i = 0; i < nargs; i++) args.push_back(t->stack[base + 1 + i]);
                    t->stack.resize(base);
                    if (fv.t != V_FUNC) { setError(t, "wake 后面必须是函数", line); return true; }
                    Task* nt = spawnFunc((int)fv.n, args, false);
                    if (nt) t->stack.push_back(vHandle(nt->id, H_TASK));
                    else t->stack.push_back(vNull());
                    break;
                }
                case OP_JOIN: {
                    Value hv = t->stack.back();
                    Task* tt = findTask((int)hv.h);
                    if (!tt || tt->state == TS_DONE || tt->state == TS_ERROR) {
                        t->stack.pop_back();
                        t->stack.push_back(tt ? tt->ret : vNull());
                        break;
                    }
                    t->waitTask = (int)hv.h;
                    t->state = TS_WAITING;
                    fr.ip--;
                    return false;
                }
                case OP_ITER_NEXT: {
                    Value idxv = t->stack.back(); t->stack.pop_back();
                    Value arrv = t->stack.back(); t->stack.pop_back();
                    int i = (int)toInt(idxv);
                    int n = 0;
                    if (arrv.t == V_ARR) n = (int)asArr(arrv)->v.size();
                    else if (arrv.t == V_STR) n = (int)asStr(arrv).size();
                    if (i >= n) { fr.ip = (size_t)in.a; t->stack.push_back(vNull()); break; }
                    Value v;
                    if (arrv.t == V_ARR) v = asArr(arrv)->v[i];
                    else v = vStr(std::string(1, asStr(arrv)[i]));
                    // 下标自增
                    int slot = -1;
                    // 迭代器槽位在上一条指令压入，这里用简单方式：把自增交给字节码
                    (void)slot;
                    t->stack.push_back(v);
                    // 自增下标：通过寄存器方式实现 → 由字节码在循环末尾完成
                    // 这里直接修改栈中的 sIdx（在循环外保存）
                    break;
                }
                case OP_HALT: t->state = TS_DONE; return true;
                default:
                    setError(t, "未知指令", line);
                    return true;
            }
        }
        // 预算用尽：让出
        return false;
    }
    t->state = TS_DONE;
    return true;
}

bool VM::runFrame() {
    // 唤醒到期的任务
    for (size_t i = 0; i < tasks.size(); i++) {
        Task* t = tasks[i];
        if (t->state == TS_WAITING) {
            bool ready = false;
            if (t->waitTask) {
                Task* w = findTask(t->waitTask);
                if (!w || w->state == TS_DONE || w->state == TS_ERROR) { ready = true; t->waitTask = 0; }
            } else if (now >= t->waitUntil) ready = true;
            if (ready) t->state = TS_READY;
        }
    }
    // 运行
    bool changed = true;
    int guard = 0;
    while (changed && guard++ < 200) {
        changed = false;
        for (size_t i = 0; i < tasks.size(); i++) {
            Task* t = tasks[i];
            if (t->state != TS_READY) continue;
            bool fin = step(t);
            if (!fin) continue;
            if (t->state == TS_DONE || t->state == TS_ERROR) {
                // 唤醒等待它的任务
                for (size_t k = 0; k < tasks.size(); k++)
                    if (tasks[k]->waitTask == t->id) tasks[k]->state = TS_READY;
                changed = true;
            }
        }
    }
    // 清理结束的任务（保留主任务）
    for (size_t i = 0; i < tasks.size();) {
        Task* t = tasks[i];
        if (!t->isMain && (t->state == TS_DONE || t->state == TS_ERROR)) {
            // 有别人在等它就不删（等待者已在上一步被唤醒）
            delete t;
            tasks.erase(tasks.begin() + i);
        } else i++;
    }
    return err.empty();
}

void VM::updateTimers(double t) { now = t; }

Value VM::callNow(int fidx, std::vector<Value>& args, bool* ok) {
    Task* t = spawnFunc(fidx, args, false);
    if (!t) { if (ok) *ok = false; return vNull(); }
    t->state = TS_READY;
    int guard = 0;
    while (guard++ < 100000) {
        bool fin = step(t);
        if (fin) break;
        if (t->state == TS_WAITING) break; // 不能同步等待
    }
    Value r = t->ret;
    bool done = (t->state == TS_DONE);
    // 从任务表移除
    for (size_t i = 0; i < tasks.size(); i++) if (tasks[i] == t) { tasks.erase(tasks.begin() + i); break; }
    if (ok) *ok = done;
    delete t;
    return r;
}
