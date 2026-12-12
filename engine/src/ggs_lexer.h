// GoGameScript 词法分析器
#ifndef GGS_LEXER_H
#define GGS_LEXER_H

#include "ggs_value.h"

enum TokType {
    TK_EOF = 0,
    TK_INT, TK_FLOAT, TK_STR, TK_IDENT,
    // 关键字
    TK_LET, TK_CONST, TK_IF, TK_ELSE, TK_WHILE, TK_FOR, TK_IN, TK_RETURN,
    TK_BREAK, TK_CONTINUE, TK_TRUE, TK_FALSE, TK_NULL, TK_FUNC, TK_ASYNC,
    TK_WAKE, TK_WAIT, TK_AWAIT, TK_SCENE, TK_SWITCH, TK_CASE, TK_DEFAULT, TK_DO, TK_LOOP,
    // 运算
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_ASSIGN, TK_EQ, TK_NE, TK_LT, TK_GT, TK_LE, TK_GE,
    TK_AND, TK_OR, TK_NOT,
    TK_PLUS_A, TK_MINUS_A, TK_STAR_A, TK_SLASH_A, TK_PERCENT_A,
    TK_INC, TK_DEC,
    // 标点
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE, TK_LBRACKET, TK_RBRACKET,
    TK_COMMA, TK_SEMI, TK_COLON, TK_DOT, TK_ARROW, TK_QUESTION, TK_PIPE
};

struct Token {
    TokType type;
    std::string text;
    double num;
    int line;
    int col;
    int start;   // 字节偏移（含）
    int end;     // 字节偏移（不含）
};

struct Lexer {
    std::string src;
    size_t pos;
    int line;
    int col;
    std::vector<Token> toks;
    std::string error;

    Lexer();
    bool run(const std::string& source);
private:
    char peek(int off = 0);
    char advance();
    void skipSpace();
    void addTok(TokType t, const std::string& txt, int start, int ls, int cs);
};

#endif
