// GoGameScript 语法树
#ifndef GGS_AST_H
#define GGS_AST_H

#include "ggs_value.h"

enum NodeKind {
    N_PROGRAM = 0,
    N_FUNCDECL,
    N_BLOCK,
    N_LET,
    N_ASSIGN,
    N_EXPRSTMT,
    N_IF,
    N_WHILE,
    N_FOR,
    N_FORIN,
    N_RETURN,
    N_BREAK,
    N_CONTINUE,
    N_WAKE,
    N_AWAIT,
    N_EXPR,
    N_NUM, N_STR, N_BOOLT, N_NULLV,
    N_IDENT, N_ARRAY, N_OBJ,
    N_BINARY, N_UNARY,
    N_CALL, N_INDEX, N_FIELD, N_METHOD,
    N_TERNARY,
    N_SCENEDECL
};

struct AstNode {
    NodeKind kind;
    int line;
    int start, end;      // 源码字节范围
    std::string sval;    // 名字 / 运算符 / 字符串值
    double nval;
    bool flag;           // isAsync / isConst 等

    std::vector<AstNode*> kids;      // 通用子节点
    std::vector<std::string> names; // 额外名字（对象字面量键、参数名）

    AstNode(NodeKind k) : kind(k), line(0), start(0), end(0), nval(0), flag(false) {}
    ~AstNode() { for (size_t i = 0; i < kids.size(); i++) delete kids[i]; }
};

struct AstProgram {
    AstNode* root;
    std::vector<AstNode*> funcs;   // 全部函数声明
    AstProgram() : root(0) {}
    ~AstProgram() { delete root; }
};

const char* nodeKindName(NodeKind k);
void astToJson(AstNode* n, std::string& out);

#endif
