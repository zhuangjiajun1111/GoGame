#include "ggs_parser.h"

Token& Parser::cur() { return toks[p]; }
Token& Parser::at(int off) { return toks[p + off < toks.size() ? p + off : toks.size() - 1]; }
bool Parser::is(TokType t) { return toks[p].type == t; }
bool Parser::match(TokType t) { if (is(t)) { p++; return true; } return false; }

bool Parser::fail(const std::string& msg) {
    if (error.empty()) {
        char buf[512];
        snprintf(buf, sizeof(buf), "第 %d 行：%s", cur().line, msg.c_str());
        error = buf;
        errLine = cur().line;
    }
    return false;
}

Token Parser::expect(TokType t, const char* what) {
    if (is(t)) { Token tk = cur(); p++; return tk; }
    char buf[256];
    snprintf(buf, sizeof(buf), "期望 %s，却遇到 '%s'", what, cur().text.c_str());
    fail(buf);
    Token bad = cur();
    if (!is(TK_EOF)) p++;
    return bad;
}

void Parser::skipSemis() { while (is(TK_SEMI)) p++; }

static AstNode* mk(NodeKind k, const Token& a) {
    AstNode* n = new AstNode(k);
    n->line = a.line; n->start = a.start; n->end = a.end;
    return n;
}

bool Parser::parse(const std::string& src, AstProgram& out) {
    Lexer lx;
    if (!lx.run(src)) { error = "第 " + std::to_string(lx.line) + " 行：" + lx.error; return false; }
    toks = lx.toks;
    p = 0;
    AstNode* prog = new AstNode(N_PROGRAM);
    prog->start = 0; prog->end = (int)src.size();
    out.root = prog;
    while (!is(TK_EOF)) {
        if (is(TK_SEMI)) { p++; continue; }
        AstNode* st = parseStatement();
        if (!st) { return false; }
        prog->kids.push_back(st);
        if (st->kind == N_FUNCDECL) out.funcs.push_back(st);
        if (st->kind == N_SCENEDECL) {
            for (size_t i = 0; i < st->kids.size(); i++)
                if (st->kids[i]->kind == N_FUNCDECL) out.funcs.push_back(st->kids[i]);
        }
    }
    prog->end = (int)src.size();
    // 解析过程中出错时必须有报错：否则 expect() 失败后继续往下走，
    // 就会把 print("x" 这种缺右括号的代码当成合法程序。
    if (!error.empty()) return false;
    return true;
}

// 语句是否结束（分号可选，遇到 } 或换行语句也算结束）
static bool stmtEndOk(TokType t) {
    return t == TK_SEMI || t == TK_RBRACE || t == TK_EOF;
}

AstNode* Parser::parseStatement() {
    if (error.size()) return 0;
    Token t = cur();
    switch (t.type) {
        case TK_LET: case TK_CONST: return parseLet();
        case TK_IF: return parseIf();
        case TK_WHILE: return parseWhile();
        case TK_FOR: return parseFor();
        case TK_RETURN: return parseReturn();
        case TK_BREAK: { p++; AstNode* n = mk(N_BREAK, t); match(TK_SEMI); return n; }
        case TK_CONTINUE: { p++; AstNode* n = mk(N_CONTINUE, t); match(TK_SEMI); return n; }
        case TK_WAKE: {
            p++;
            AstNode* call = parseAssign();
            if (!call) return 0;
            AstNode* n = mk(N_WAKE, t);
            n->kids.push_back(call);
            n->end = call->end;
            match(TK_SEMI);
            return n;
        }
        case TK_LBRACE: return parseBlock();
        case TK_SCENE: {
            p++;
            Token nameTok = expect(TK_STR, "场景名字（字符串）");
            AstNode* n = mk(N_SCENEDECL, t);
            n->sval = nameTok.text;
            if (!match(TK_LBRACE)) { fail("场景后面需要 '{'"); return 0; }
            while (!is(TK_RBRACE) && !is(TK_EOF)) {
                if (is(TK_SEMI)) { p++; continue; }
                AstNode* st = parseStatement();
                if (!st) return 0;
                n->kids.push_back(st);
            }
            Token rt = expect(TK_RBRACE, "'}'");
            n->end = rt.end;
            return n;
        }
        case TK_FUNC: case TK_ASYNC: {
            bool isAsync = false;
            if (is(TK_ASYNC)) { isAsync = true; p++; }
            if (is(TK_FUNC)) p++;
            return parseFuncDecl(t, isAsync);
        }
        default: break;
    }

    // 函数声明：IDENT ( params ) {
    if (is(TK_IDENT) && at(1).type == TK_LPAREN) {
        size_t save = p;
        // 探测是否为 "= ..." 的普通语句：若是调用/属性则不是声明
        p++;
        int depth = 0;
        bool looksFunc = false;
        for (size_t i = p; i < toks.size(); i++) {
            if (toks[i].type == TK_LPAREN) depth++;
            else if (toks[i].type == TK_RPAREN) { depth--; if (depth == 0) {
                TokType nx = toks[i + 1 < toks.size() ? i + 1 : i].type;
                if (nx == TK_LBRACE) looksFunc = true;
                break;
            } }
            else if (toks[i].type == TK_EOF) break;
        }
        p = save;
        if (looksFunc) return parseFuncDecl(t, false);
    }

    return parseExprStatement();
}

AstNode* Parser::parseFuncDecl(const Token& startTok, bool isAsync) {
    Token nameTok = expect(TK_IDENT, "函数名");
    AstNode* fn = new AstNode(N_FUNCDECL);
    fn->sval = nameTok.text;
    fn->line = nameTok.line;
    fn->start = startTok.start;
    fn->flag = isAsync;
    expect(TK_LPAREN, "'('");
    if (!is(TK_RPAREN)) {
        for (;;) {
            Token pn = expect(TK_IDENT, "参数名");
            fn->names.push_back(pn.text);
            if (!match(TK_COMMA)) break;
        }
    }
    expect(TK_RPAREN, "')'");
    AstNode* body = parseBlock();
    if (!body) return 0;
    fn->kids.push_back(body);
    fn->end = body->end;
    return fn;
}

AstNode* Parser::parseBlock() {
    Token lb = expect(TK_LBRACE, "'{'");
    AstNode* b = mk(N_BLOCK, lb);
    b->start = lb.start;
    while (!is(TK_RBRACE) && !is(TK_EOF)) {
        if (is(TK_SEMI)) { p++; continue; }
        AstNode* st = parseStatement();
        if (!st) return 0;
        b->kids.push_back(st);
    }
    Token rb = expect(TK_RBRACE, "'}'");
    b->end = rb.end;
    return b;
}

AstNode* Parser::parseIf() {
    Token t = cur(); p++;
    AstNode* n = mk(N_IF, t);
    expect(TK_LPAREN, "'('");
    n->kids.push_back(parseExpr());
    expect(TK_RPAREN, "')'");
    if (!n->kids[0]) return 0;
    AstNode* thenB = is(TK_LBRACE) ? parseBlock() : parseStatement();
    if (!thenB) return 0;
    n->kids.push_back(thenB);
    if (match(TK_ELSE)) {
        AstNode* elseB = is(TK_LBRACE) ? parseBlock() : parseStatement();
        if (!elseB) return 0;
        n->kids.push_back(elseB);
    }
    n->end = n->kids.back()->end;
    return n;
}

AstNode* Parser::parseWhile() {
    Token t = cur(); p++;
    AstNode* n = mk(N_WHILE, t);
    expect(TK_LPAREN, "'('");
    n->kids.push_back(parseExpr());
    expect(TK_RPAREN, "')'");
    if (!n->kids[0]) return 0;
    AstNode* body = is(TK_LBRACE) ? parseBlock() : parseStatement();
    if (!body) return 0;
    n->kids.push_back(body);
    n->end = body->end;
    return n;
}

AstNode* Parser::parseFor() {
    Token t = cur(); p++;
    AstNode* n = mk(N_FOR, t);
    expect(TK_LPAREN, "'('");
    // for (let x in arr)
    if ((is(TK_LET) || is(TK_CONST)) && at(1).type == TK_IDENT && at(2).type == TK_IN) {
        AstNode* fi = new AstNode(N_FORIN);
        fi->line = t.line; fi->start = t.start;
        p++;
        fi->sval = cur().text; p++;
        p++; // in
        AstNode* iter = parseExpr();
        if (!iter) return 0;
        fi->kids.push_back(iter);
        expect(TK_RPAREN, "')'");
        AstNode* body = is(TK_LBRACE) ? parseBlock() : parseStatement();
        if (!body) return 0;
        fi->kids.push_back(body);
        fi->end = body->end;
        return fi;
    }
    // for (init; cond; step)
    if (!is(TK_SEMI)) {
        AstNode* init = (is(TK_LET) || is(TK_CONST)) ? parseLet() : parseExprStatement();
        if (!init) return 0;
        n->kids.push_back(init);
    } else { n->kids.push_back(0); p++; }
    if (!is(TK_SEMI)) n->kids.push_back(parseExpr());
    else n->kids.push_back(0);
    expect(TK_SEMI, "';'");
    if (!is(TK_RPAREN)) n->kids.push_back(parseExpr());
    else n->kids.push_back(0);
    expect(TK_RPAREN, "')'");
    if (!n->kids[1] || !n->kids[2]) { /* 允许空 */ }
    AstNode* body = is(TK_LBRACE) ? parseBlock() : parseStatement();
    if (!body) return 0;
    n->kids.push_back(body);
    n->end = body->end;
    return n;
}

AstNode* Parser::parseReturn() {
    Token t = cur(); p++;
    AstNode* n = mk(N_RETURN, t);
    if (is(TK_SEMI) || is(TK_RBRACE) || is(TK_EOF)) { match(TK_SEMI); return n; }
    AstNode* e = parseExpr();
    if (!e) return 0;
    n->kids.push_back(e);
    n->end = e->end;
    match(TK_SEMI);
    return n;
}

AstNode* Parser::parseLet() {
    Token t = cur();
    bool isConst = (t.type == TK_CONST);
    p++;
    Token nameTok = expect(TK_IDENT, "变量名");
    AstNode* n = mk(N_LET, t);
    n->sval = nameTok.text;
    n->flag = isConst;
    n->start = t.start;
    if (match(TK_ASSIGN)) {
        AstNode* e = parseExpr();
        if (!e) return 0;
        n->kids.push_back(e);
        n->end = e->end;
    }
    if (!match(TK_SEMI)) {
        if (!stmtEndOk(cur().type)) { fail("语句结尾需要 ';'"); return 0; }
    }
    return n;
}

AstNode* Parser::parseExprStatement() {
    Token t = cur();
    AstNode* e = parseExpr();
    if (!e) return 0;
    AstNode* n = mk(N_EXPRSTMT, t);
    n->kids.push_back(e);
    n->end = e->end;
    if (!match(TK_SEMI)) {
        if (!stmtEndOk(cur().type)) { fail("语句结尾需要 ';'"); return 0; }
    }
    return n;
}

// 三目 / 赋值
AstNode* Parser::parseExpr() { return parseAssign(); }

AstNode* Parser::parseAssign() {
    AstNode* left = parseTernary();
    if (!left) return 0;
    TokType t = cur().type;
    if (t == TK_ASSIGN || t == TK_PLUS_A || t == TK_MINUS_A || t == TK_STAR_A ||
        t == TK_SLASH_A || t == TK_PERCENT_A) {
        Token op = cur(); p++;
        AstNode* right = parseAssign();
        if (!right) return 0;
        AstNode* n = new AstNode(N_ASSIGN);
        n->line = left->line; n->start = left->start; n->end = right->end;
        n->sval = op.text;
        n->kids.push_back(left);
        n->kids.push_back(right);
        return n;
    }
    return left;
}

AstNode* Parser::parseTernary() {
    AstNode* c = parseOr();
    if (!c) return 0;
    if (is(TK_QUESTION)) {
        p++;
        AstNode* a = parseAssign();
        if (!a) return 0;
        expect(TK_COLON, "':'");
        AstNode* b = parseAssign();
        if (!b) return 0;
        AstNode* n = new AstNode(N_TERNARY);
        n->line = c->line; n->start = c->start; n->end = b->end;
        n->kids.push_back(c); n->kids.push_back(a); n->kids.push_back(b);
        return n;
    }
    return c;
}

static AstNode* binNode(const char* op, AstNode* a, AstNode* b) {
    AstNode* n = new AstNode(N_BINARY);
    n->sval = op;
    n->line = a->line; n->start = a->start; n->end = b->end;
    n->kids.push_back(a); n->kids.push_back(b);
    return n;
}

AstNode* Parser::parseOr() {
    AstNode* l = parseAnd();
    while (l && is(TK_OR)) { p++; AstNode* r = parseAnd(); if (!r) return 0; l = binNode("||", l, r); }
    return l;
}
AstNode* Parser::parseAnd() {
    AstNode* l = parseEquality();
    while (l && is(TK_AND)) { p++; AstNode* r = parseEquality(); if (!r) return 0; l = binNode("&&", l, r); }
    return l;
}
AstNode* Parser::parseEquality() {
    AstNode* l = parseCompare();
    while (l && (is(TK_EQ) || is(TK_NE))) { std::string op = cur().text; p++; AstNode* r = parseCompare(); if (!r) return 0; l = binNode(op.c_str(), l, r); }
    return l;
}
AstNode* Parser::parseCompare() {
    AstNode* l = parseAdd();
    while (l && (is(TK_LT) || is(TK_GT) || is(TK_LE) || is(TK_GE))) { std::string op = cur().text; p++; AstNode* r = parseAdd(); if (!r) return 0; l = binNode(op.c_str(), l, r); }
    return l;
}
AstNode* Parser::parseAdd() {
    AstNode* l = parseMul();
    while (l && (is(TK_PLUS) || is(TK_MINUS))) { std::string op = cur().text; p++; AstNode* r = parseMul(); if (!r) return 0; l = binNode(op.c_str(), l, r); }
    return l;
}
AstNode* Parser::parseMul() {
    AstNode* l = parseUnary();
    while (l && (is(TK_STAR) || is(TK_SLASH) || is(TK_PERCENT))) { std::string op = cur().text; p++; AstNode* r = parseUnary(); if (!r) return 0; l = binNode(op.c_str(), l, r); }
    return l;
}

AstNode* Parser::parseUnary() {
    Token t = cur();
    if (is(TK_AWAIT)) {
        // await f(...) —— 唤醒 f 并等它执行完，拿到返回值（"同步执行"的写法）
        p++;
        AstNode* e = parseUnary();
        if (!e) return 0;
        AstNode* n = new AstNode(N_AWAIT);
        n->line = t.line; n->start = t.start; n->end = e->end;
        n->kids.push_back(e);
        return n;
    }
    if (is(TK_MINUS) || is(TK_NOT) || is(TK_PLUS)) {
        p++;
        AstNode* e = parseUnary();
        if (!e) return 0;
        AstNode* n = new AstNode(N_UNARY);
        n->sval = t.text;
        n->line = t.line; n->start = t.start; n->end = e->end;
        n->kids.push_back(e);
        return n;
    }
    return parsePostfix();
}

AstNode* Parser::parsePostfix() {
    AstNode* e = parsePrimary();
    if (!e) return 0;
    for (;;) {
        if (is(TK_DOT)) {
            p++;
            Token nm = expect(TK_IDENT, "成员名");
            if (is(TK_LPAREN)) {
                p++;
                AstNode* n = new AstNode(N_METHOD);
                n->sval = nm.text;
                n->line = nm.line; n->start = e->start; n->end = nm.end;
                n->kids.push_back(e);
                if (!is(TK_RPAREN)) {
                    for (;;) {
                        AstNode* a = parseExpr();
                        if (!a) return 0;
                        n->kids.push_back(a);
                        if (!match(TK_COMMA)) break;
                    }
                }
                Token rp = expect(TK_RPAREN, "')'");
                n->end = rp.end;
                e = n;
            } else {
                AstNode* n = new AstNode(N_FIELD);
                n->sval = nm.text;
                n->line = nm.line; n->start = e->start; n->end = nm.end;
                n->kids.push_back(e);
                e = n;
            }
            continue;
        }
        if (is(TK_LBRACKET)) {
            p++;
            AstNode* idx = parseExpr();
            if (!idx) return 0;
            Token rb = expect(TK_RBRACKET, "']'");
            AstNode* n = new AstNode(N_INDEX);
            n->line = e->line; n->start = e->start; n->end = rb.end;
            n->kids.push_back(e); n->kids.push_back(idx);
            e = n;
            continue;
        }
        if (is(TK_LPAREN)) {
            p++;
            AstNode* n = new AstNode(N_CALL);
            n->line = e->line; n->start = e->start;
            n->kids.push_back(e);
            if (!is(TK_RPAREN)) {
                for (;;) {
                    AstNode* a = parseExpr();
                    if (!a) return 0;
                    n->kids.push_back(a);
                    if (!match(TK_COMMA)) break;
                }
            }
            Token rp = expect(TK_RPAREN, "')'");
            n->end = rp.end;
            e = n;
            continue;
        }
        if (is(TK_INC) || is(TK_DEC)) {
            // 后缀自增
            AstNode* n = new AstNode(N_UNARY);
            n->sval = is(TK_INC) ? "post++" : "post--";
            n->line = e->line; n->start = e->start; n->end = cur().end;
            n->kids.push_back(e);
            p++;
            e = n;
            continue;
        }
        break;
    }
    return e;
}

AstNode* Parser::parsePrimary() {
    Token t = cur();
    if (error.size()) return 0;
    switch (t.type) {
        case TK_INT: case TK_FLOAT: {
            p++;
            AstNode* n = mk(N_NUM, t);
            n->nval = t.num;
            n->flag = (t.type == TK_FLOAT);
            return n;
        }
        case TK_STR: { p++; AstNode* n = mk(N_STR, t); n->sval = t.text; return n; }
        case TK_TRUE: { p++; AstNode* n = mk(N_BOOLT, t); n->nval = 1; return n; }
        case TK_FALSE: { p++; AstNode* n = mk(N_BOOLT, t); n->nval = 0; return n; }
        case TK_NULL: { p++; return mk(N_NULLV, t); }
        case TK_IDENT: { p++; AstNode* n = mk(N_IDENT, t); n->sval = t.text; return n; }
        case TK_LPAREN: {
            p++;
            AstNode* e = parseExpr();
            if (!e) return 0;
            expect(TK_RPAREN, "')'");
            return e;
        }
        case TK_LBRACKET: {
            p++;
            AstNode* n = mk(N_ARRAY, t);
            if (!is(TK_RBRACKET)) {
                for (;;) {
                    AstNode* a = parseExpr();
                    if (!a) return 0;
                    n->kids.push_back(a);
                    if (!match(TK_COMMA)) break;
                }
            }
            Token rb = expect(TK_RBRACKET, "']'");
            n->end = rb.end;
            return n;
        }
        case TK_LBRACE: {
            p++;
            AstNode* n = mk(N_OBJ, t);
            if (!is(TK_RBRACE)) {
                for (;;) {
                    std::string key;
                    if (is(TK_IDENT) || is(TK_STR)) { key = cur().text; p++; }
                    else { fail("对象的键需要是名字或字符串"); return 0; }
                    expect(TK_COLON, "':'");
                    AstNode* v = parseExpr();
                    if (!v) return 0;
                    n->names.push_back(key);
                    n->kids.push_back(v);
                    if (!match(TK_COMMA)) break;
                }
            }
            Token rb = expect(TK_RBRACE, "'}'");
            n->end = rb.end;
            return n;
        }
        case TK_WAKE: {
            p++;
            AstNode* call = parseAssign();
            if (!call) return 0;
            AstNode* n = mk(N_WAKE, t);
            n->kids.push_back(call);
            n->end = call->end;
            return n;
        }
        case TK_WAIT: {
            p++;
            // wait(...) 当作普通调用，编译阶段翻译成挂起指令
            AstNode* n = mk(N_IDENT, t);
            n->sval = "wait";
            return n;
        }
        default: {
            char buf[128];
            snprintf(buf, sizeof(buf), "看不懂这里的 '%s'", t.text.empty() ? "文件末尾" : t.text.c_str());
            fail(buf);
            return 0;
        }
    }
}
