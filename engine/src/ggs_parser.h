// GoGameScript 语法分析器（递归下降 + 优先级爬升）
#ifndef GGS_PARSER_H
#define GGS_PARSER_H

#include "ggs_lexer.h"
#include "ggs_ast.h"

struct Parser {
    std::vector<Token> toks;
    size_t p;
    std::string error;
    int errLine;

    Parser() : p(0), errLine(0) {}
    bool parse(const std::string& src, AstProgram& out);

private:
    Token& cur();
    Token& at(int off);
    bool is(TokType t);
    bool match(TokType t);
    Token expect(TokType t, const char* what);
    bool fail(const std::string& msg);
    void skipSemis();

    AstNode* parseStatement();
    AstNode* parseFuncDecl(const Token& startTok, bool isAsync);
    AstNode* parseBlock();
    AstNode* parseIf();
    AstNode* parseWhile();
    AstNode* parseFor();
    AstNode* parseReturn();
    AstNode* parseLet();
    AstNode* parseExprStatement();
    AstNode* parseExpr();
    AstNode* parseAssign();
    AstNode* parseTernary();
    AstNode* parseOr();
    AstNode* parseAnd();
    AstNode* parseEquality();
    AstNode* parseCompare();
    AstNode* parseAdd();
    AstNode* parseMul();
    AstNode* parseUnary();
    AstNode* parsePostfix();
    AstNode* parsePrimary();
};

#endif
