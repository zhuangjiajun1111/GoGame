// 语法树 -> JSON（供积木编辑器与语法高亮使用）
#include "ggs_ast.h"
#include <cstdio>

static void jsonEsc(std::string& o, const std::string& s) {
    o += '"';
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = s[i];
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
                else o += (char)c;
        }
    }
    o += '"';
}

static void numOut(std::string& o, double d) {
    char b[64];
    if (d == (double)(long long)d && d < 1e15 && d > -1e15) snprintf(b, sizeof(b), "%lld", (long long)d);
    else snprintf(b, sizeof(b), "%.17g", d);
    o += b;
}

// 顺序必须和 ggs_ast.h 的 NodeKind 完全一致（新增节点时两处都要改）
static const char* KIND[] = {
    "Program", "Func", "Block", "Let", "Assign", "ExprStmt", "If", "While", "For", "ForIn",
    "Return", "Break", "Continue", "Wake", "Await", "Expr", "Num", "Str", "Bool", "Null", "Ident",
    "Array", "Obj", "BINOP", "Unary", "Call", "Index", "Field", "Method", "Ternary", "Scene"
};

const char* nodeKindName(NodeKind k) {
    int i = (int)k;
    int n = (int)(sizeof(KIND) / sizeof(KIND[0]));
    if (i < 0 || i >= n) return "?";
    return KIND[i];
}

static void emit(AstNode* n, std::string& o) {
    if (!n) { o += "null"; return; }
    o += "{\"k\":\"";
    o += nodeKindName(n->kind);
    o += "\",\"line\":";
    numOut(o, n->line);
    o += ",\"s\":";
    numOut(o, n->start);
    o += ",\"e\":";
    numOut(o, n->end);
    if (!n->sval.empty()) { o += ",\"v\":"; jsonEsc(o, n->sval); }
    if (n->nval != 0) { o += ",\"n\":"; numOut(o, n->nval); }
    if (n->flag) o += ",\"f\":1";
    if (!n->names.empty()) {
        o += ",\"names\":[";
        for (size_t i = 0; i < n->names.size(); i++) {
            if (i) o += ",";
            jsonEsc(o, n->names[i]);
        }
        o += "]";
    }
    if (!n->kids.empty()) {
        o += ",\"kids\":[";
        for (size_t i = 0; i < n->kids.size(); i++) {
            if (i) o += ",";
            emit(n->kids[i], o);
        }
        o += "]";
    }
    o += "}";
}

void astToJson(AstNode* n, std::string& out) { emit(n, out); }
