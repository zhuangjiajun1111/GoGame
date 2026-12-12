// 极简 JSON 解析器实现
#include "ggs_json.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>

namespace {

struct P {
    const char* s;
    size_t n;
    size_t i;
    std::string err;

    void ws() {
        while (i < n) {
            char c = s[i];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') i++;
            else break;
        }
    }
    bool fail(const char* m) {
        if (err.empty()) {
            char buf[128];
            snprintf(buf, sizeof(buf), "JSON 第 %d 字节：%s", (int)i, m);
            err = buf;
        }
        return false;
    }
    bool lit(const char* w) {
        size_t l = strlen(w);
        if (i + l > n || strncmp(s + i, w, l) != 0) return false;
        i += l;
        return true;
    }
    static void utf8(std::string& o, unsigned cp) {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) {
            o += (char)(0xC0 | (cp >> 6));
            o += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            o += (char)(0xE0 | (cp >> 12));
            o += (char)(0x80 | ((cp >> 6) & 0x3F));
            o += (char)(0x80 | (cp & 0x3F));
        } else {
            o += (char)(0xF0 | (cp >> 18));
            o += (char)(0x80 | ((cp >> 12) & 0x3F));
            o += (char)(0x80 | ((cp >> 6) & 0x3F));
            o += (char)(0x80 | (cp & 0x3F));
        }
    }
    bool parseStr(std::string& o) {
        if (i >= n || s[i] != '"') return fail("字符串应以 \" 开头");
        i++;
        o.clear();
        while (i < n) {
            unsigned char c = (unsigned char)s[i++];
            if (c == '"') return true;
            if (c != '\\') { o += (char)c; continue; }
            if (i >= n) return fail("转义不完整");
            char e = s[i++];
            switch (e) {
                case '"': o += '"'; break;
                case '\\': o += '\\'; break;
                case '/': o += '/'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    for (int k = 0; k < 4; k++) {
                        if (i >= n) return fail("\\u 不完整");
                        char h = s[i++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                        else return fail("\\u 后面的不是十六进制");
                    }
                    utf8(o, cp);
                    break;
                }
                default: return fail("不认识的转义");
            }
        }
        return fail("字符串没有结束");
    }
    bool parseVal(JVal& v, int depth) {
        if (depth > 64) return fail("嵌套太深");
        ws();
        if (i >= n) return fail("内容意外结束");
        char c = s[i];
        if (c == '{') {
            i++;
            v.t = JVal::OBJ;
            ws();
            if (i < n && s[i] == '}') { i++; return true; }
            while (true) {
                ws();
                std::string k;
                if (!parseStr(k)) return false;
                ws();
                if (i >= n || s[i] != ':') return fail("缺少 :");
                i++;
                JVal child;
                if (!parseVal(child, depth + 1)) return false;
                v.keys.push_back(k);
                v.arr.push_back(child);
                ws();
                if (i < n && s[i] == ',') { i++; continue; }
                if (i < n && s[i] == '}') { i++; return true; }
                return fail("对象缺少 , 或 }");
            }
        }
        if (c == '[') {
            i++;
            v.t = JVal::ARR;
            ws();
            if (i < n && s[i] == ']') { i++; return true; }
            while (true) {
                JVal child;
                if (!parseVal(child, depth + 1)) return false;
                v.arr.push_back(child);
                ws();
                if (i < n && s[i] == ',') { i++; continue; }
                if (i < n && s[i] == ']') { i++; return true; }
                return fail("数组缺少 , 或 ]");
            }
        }
        if (c == '"') {
            v.t = JVal::STR;
            return parseStr(v.s);
        }
        if (lit("true")) { v.t = JVal::BOOL; v.b = true; return true; }
        if (lit("false")) { v.t = JVal::BOOL; v.b = false; return true; }
        if (lit("null")) { v.t = JVal::NUL; return true; }
        // 数字
        {
            size_t st = i;
            if (i < n && (s[i] == '-' || s[i] == '+')) i++;
            bool any = false;
            while (i < n && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' ||
                             s[i] == 'e' || s[i] == 'E' || s[i] == '-' || s[i] == '+')) {
                i++;
                any = true;
            }
            if (!any) return fail("无法识别的值");
            std::string num(s + st, i - st);
            v.t = JVal::NUM;
            v.n = atof(num.c_str());
            return true;
        }
    }
};

}  // namespace

bool jsonParse(const std::string& text, JVal& out, std::string& err) {
    P p;
    p.s = text.c_str();
    p.n = text.size();
    p.i = 0;
    out = JVal();
    if (!p.parseVal(out, 0)) { err = p.err; return false; }
    p.ws();
    if (p.i < p.n) {
        err = "JSON 结尾有多余内容";
        return false;
    }
    return true;
}

const JVal* JVal::get(const char* key) const {
    if (t != OBJ || !key) return 0;
    for (size_t i = 0; i < keys.size(); i++)
        if (keys[i] == key) return &arr[i];
    return 0;
}

std::string JVal::str(const char* key, const char* def) const {
    const JVal* v = get(key);
    if (!v) return def;
    if (v->t == STR) return v->s;
    return def;
}

std::string JVal::str(const char* key, const std::string& def) const {
    const JVal* v = get(key);
    if (!v) return def;
    if (v->t == STR) return v->s;
    return def;
}

double JVal::num(const char* key, double def) const {
    const JVal* v = get(key);
    if (!v) return def;
    if (v->t == NUM) return v->n;
    if (v->t == STR) return atof(v->s.c_str());
    return def;
}

bool JVal::boolean(const char* key, bool def) const {
    const JVal* v = get(key);
    if (!v) return def;
    if (v->t == BOOL) return v->b;
    if (v->t == NUM) return v->n != 0;
    return def;
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    snprintf(b, sizeof(b), "\\u%04x", c);
                    o += b;
                } else o += (char)c;
        }
    }
    return o;
}
