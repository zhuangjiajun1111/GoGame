#include "ggs_lexer.h"

Lexer::Lexer() : pos(0), line(1), col(1) {}

char Lexer::peek(int off) {
    size_t p = pos + off;
    if (p >= src.size()) return '\0';
    return src[p];
}

char Lexer::advance() {
    char c = src[pos++];
    if (c == '\n') { line++; col = 1; } else { col++; }
    return c;
}

void Lexer::addTok(TokType t, const std::string& txt, int start, int ls, int cs) {
    Token tk;
    tk.type = t; tk.text = txt; tk.num = 0;
    tk.line = ls; tk.col = cs; tk.start = start; tk.end = (int)pos;
    toks.push_back(tk);
}

void Lexer::skipSpace() {
    for (;;) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { advance(); continue; }
        if (c == '/' && peek(1) == '/') {
            while (peek() != '\0' && peek() != '\n') advance();
            continue;
        }
        if (c == '/' && peek(1) == '*') {
            advance(); advance();
            while (peek() != '\0' && !(peek() == '*' && peek(1) == '/')) advance();
            if (peek() != '\0') { advance(); advance(); }
            continue;
        }
        break;
    }
}

static bool isIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (unsigned char)c >= 128;
}
static bool isIdentChar(char c) {
    return isIdentStart(c) || (c >= '0' && c <= '9');
}
static bool isDigit(char c) { return c >= '0' && c <= '9'; }

static TokType keywordOf(const std::string& s) {
    if (s == "let" || s == "var") return TK_LET;
    if (s == "const") return TK_CONST;
    if (s == "if") return TK_IF;
    if (s == "else") return TK_ELSE;
    if (s == "while") return TK_WHILE;
    if (s == "for") return TK_FOR;
    if (s == "in") return TK_IN;
    if (s == "return") return TK_RETURN;
    if (s == "break") return TK_BREAK;
    if (s == "continue") return TK_CONTINUE;
    if (s == "true") return TK_TRUE;
    if (s == "false") return TK_FALSE;
    if (s == "null" || s == "nil") return TK_NULL;
    if (s == "func" || s == "function" || s == "fn") return TK_FUNC;
    if (s == "async") return TK_ASYNC;
    if (s == "wake" || s == "spawn") return TK_WAKE;
    if (s == "wait") return TK_WAIT;
    if (s == "await") return TK_AWAIT;
    if (s == "scene") return TK_SCENE;
    return TK_EOF;
}

bool Lexer::run(const std::string& source) {
    src = source; pos = 0; line = 1; col = 1;
    toks.clear();
    for (;;) {
        skipSpace();
        if (pos >= src.size()) break;
        int start = (int)pos, ls = line, cs = col;
        char c = peek();

        if (isIdentStart(c)) {
            std::string s;
            while (isIdentChar(peek())) s += advance();
            TokType kw = keywordOf(s);
            if (kw != TK_EOF) addTok(kw, s, start, ls, cs);
            else addTok(TK_IDENT, s, start, ls, cs);
            continue;
        }
        if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
            std::string s;
            bool isFloat = false;
            while (isDigit(peek())) s += advance();
            if (peek() == '.' && isDigit(peek(1))) {
                isFloat = true; s += advance();
                while (isDigit(peek())) s += advance();
            } else if (peek() == '.') {
                // 允许 "5." 与成员访问混淆，这里只在后面不是标识符时当浮点
                if (!isIdentStart(peek(1))) { isFloat = true; s += advance(); }
            }
            if (peek() == 'e' || peek() == 'E') {
                isFloat = true; s += advance();
                if (peek() == '+' || peek() == '-') s += advance();
                while (isDigit(peek())) s += advance();
            }
            Token tk;
            tk.type = isFloat ? TK_FLOAT : TK_INT;
            tk.text = s; tk.num = atof(s.c_str());
            tk.line = ls; tk.col = cs; tk.start = start; tk.end = (int)pos;
            toks.push_back(tk);
            continue;
        }
        if (c == '"' || c == '\'') {
            char q = advance();
            std::string s;
            bool closed = false;
            while (pos < src.size()) {
                char d = peek();
                if (d == q) { advance(); closed = true; break; }
                if (d == '\\') {
                    advance();
                    char e = peek();
                    if (e == '\0') break;
                    advance();
                    switch (e) {
                        case 'n': s += '\n'; break;
                        case 't': s += '\t'; break;
                        case 'r': s += '\r'; break;
                        case '0': s += '\0'; break;
                        case '\\': s += '\\'; break;
                        case '"': s += '"'; break;
                        case '\'': s += '\''; break;
                        case 'u': {
                            // \uXXXX -> UTF-8
                            int code = 0;
                            for (int i = 0; i < 4; i++) {
                                char hh = peek(); if (hh == '\0') break; advance();
                                code <<= 4;
                                if (hh >= '0' && hh <= '9') code |= hh - '0';
                                else if (hh >= 'a' && hh <= 'f') code |= hh - 'a' + 10;
                                else if (hh >= 'A' && hh <= 'F') code |= hh - 'A' + 10;
                            }
                            if (code < 0x80) s += (char)code;
                            else if (code < 0x800) { s += (char)(0xC0 | (code >> 6)); s += (char)(0x80 | (code & 0x3F)); }
                            else { s += (char)(0xE0 | (code >> 12)); s += (char)(0x80 | ((code >> 6) & 0x3F)); s += (char)(0x80 | (code & 0x3F)); }
                            break;
                        }
                        default: s += e; break;
                    }
                    continue;
                }
                s += advance();
            }
            if (!closed) { error = "字符串没有结束引号"; return false; }
            Token tk;
            tk.type = TK_STR; tk.text = s;
            tk.line = ls; tk.col = cs; tk.start = start; tk.end = (int)pos;
            toks.push_back(tk);
            continue;
        }

        advance();
        switch (c) {
            case '+':
                if (peek() == '+') { advance(); addTok(TK_INC, "++", start, ls, cs); }
                else if (peek() == '=') { advance(); addTok(TK_PLUS_A, "+=", start, ls, cs); }
                else addTok(TK_PLUS, "+", start, ls, cs);
                break;
            case '-':
                if (peek() == '-') { advance(); addTok(TK_DEC, "--", start, ls, cs); }
                else if (peek() == '=') { advance(); addTok(TK_MINUS_A, "-=", start, ls, cs); }
                else if (peek() == '>') { advance(); addTok(TK_ARROW, "->", start, ls, cs); }
                else addTok(TK_MINUS, "-", start, ls, cs);
                break;
            case '*':
                if (peek() == '=') { advance(); addTok(TK_STAR_A, "*=", start, ls, cs); }
                else addTok(TK_STAR, "*", start, ls, cs);
                break;
            case '/':
                if (peek() == '=') { advance(); addTok(TK_SLASH_A, "/=", start, ls, cs); }
                else addTok(TK_SLASH, "/", start, ls, cs);
                break;
            case '%':
                if (peek() == '=') { advance(); addTok(TK_PERCENT_A, "%=", start, ls, cs); }
                else addTok(TK_PERCENT, "%", start, ls, cs);
                break;
            case '=':
                if (peek() == '=') { advance(); addTok(TK_EQ, "==", start, ls, cs); }
                else addTok(TK_ASSIGN, "=", start, ls, cs);
                break;
            case '!':
                if (peek() == '=') { advance(); addTok(TK_NE, "!=", start, ls, cs); }
                else addTok(TK_NOT, "!", start, ls, cs);
                break;
            case '<':
                if (peek() == '=') { advance(); addTok(TK_LE, "<=", start, ls, cs); }
                else addTok(TK_LT, "<", start, ls, cs);
                break;
            case '>':
                if (peek() == '=') { advance(); addTok(TK_GE, ">=", start, ls, cs); }
                else addTok(TK_GT, ">", start, ls, cs);
                break;
            case '&':
                if (peek() == '&') { advance(); addTok(TK_AND, "&&", start, ls, cs); }
                else { error = "不认识的符号 '&'（请使用 &&）"; return false; }
                break;
            case '|':
                if (peek() == '|') { advance(); addTok(TK_OR, "||", start, ls, cs); }
                else addTok(TK_PIPE, "|", start, ls, cs);
                break;
            case '(': addTok(TK_LPAREN, "(", start, ls, cs); break;
            case ')': addTok(TK_RPAREN, ")", start, ls, cs); break;
            case '{': addTok(TK_LBRACE, "{", start, ls, cs); break;
            case '}': addTok(TK_RBRACE, "}", start, ls, cs); break;
            case '[': addTok(TK_LBRACKET, "[", start, ls, cs); break;
            case ']': addTok(TK_RBRACKET, "]", start, ls, cs); break;
            case ',': addTok(TK_COMMA, ",", start, ls, cs); break;
            case ';': addTok(TK_SEMI, ";", start, ls, cs); break;
            case ':': addTok(TK_COLON, ":", start, ls, cs); break;
            case '.': addTok(TK_DOT, ".", start, ls, cs); break;
            case '?': addTok(TK_QUESTION, "?", start, ls, cs); break;
            default: {
                char buf[64];
                snprintf(buf, sizeof(buf), "不认识的字符 '%c'", c);
                error = buf; return false;
            }
        }
    }
    addTok(TK_EOF, "", (int)pos, line, col);
    return true;
}
