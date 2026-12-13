// GoGameScript 编译器：AST -> 字节码
#include "ggs_vm.h"

int Chunk::addConst(const Value& v) {
    consts.push_back(v);
    return (int)consts.size() - 1;
}
int Chunk::addFunc(const FuncDef& f) {
    funcs.push_back(f);
    int idx = (int)funcs.size() - 1;
    funcIndex[funcs[idx].name] = idx;
    return idx;
}
int Chunk::findFunc(const std::string& n) const {
    std::map<std::string, int>::const_iterator it = funcIndex.find(n);
    if (it == funcIndex.end()) return -1;
    return it->second;
}

namespace {

// 扫描整棵树里「声明过的名字」：let 变量、函数参数、for-in 的循环变量。
// 这些名字不该被当成隐式全局，否则拼错名字就不会报错了。
static void collectDeclared(AstNode* n, std::map<std::string, bool>& out) {
    if (!n) return;
    if (n->kind == N_LET || n->kind == N_FUNCDECL) {
        if (!n->sval.empty()) out[n->sval] = true;
        for (size_t i = 0; i < n->names.size(); i++) out[n->names[i]] = true;
    } else if (n->kind == N_FORIN && !n->sval.empty()) {
        out[n->sval] = true;
    }
    for (size_t i = 0; i < n->kids.size(); i++) collectDeclared(n->kids[i], out);
}

// 收集「函数体里直接赋值给新名字」的隐式全局。
// 新手最自然的写法就是在 setup() 里 hero = actor(...)，
// 然后在 loop() 里用 hero —— 这必须能用，否则示例自己就跑不起来。
struct ImplicitGlobals { std::vector<std::string> names; };
static void collectImplicit(AstNode* n, const std::map<std::string, bool>& declared,
                            std::map<std::string, bool>& seen, std::vector<std::string>& out) {
    if (!n) return;
    if (n->kind == N_ASSIGN && !n->kids.empty() && n->kids[0] && n->kids[0]->kind == N_IDENT) {
        const std::string& nm = n->kids[0]->sval;
        if (declared.find(nm) == declared.end() && !seen.count(nm)) {
            seen[nm] = true;
            out.push_back(nm);
        }
    }
    for (size_t i = 0; i < n->kids.size(); i++) collectImplicit(n->kids[i], declared, seen, out);
}

struct LoopCtx {
    std::vector<int> breakJumps;
    std::vector<int> continueJumps;
};

struct FnCtx {
    FuncDef* f;
    std::map<std::string, int> locals;
    int nlocals;
    bool topLevel;
    std::vector<LoopCtx> loops;
    int line;
    FnCtx() : f(0), nlocals(0), topLevel(false), line(1) {}
};

struct Cmp {
    Chunk* ck;
    std::string error;
    int errLine;
    std::string curScene;
    std::map<std::string, int> globalSlots;
    FnCtx* F;

    Cmp() : ck(0), errLine(0), F(0) {}

    void emit(Op op, int a = 0, int b = 0) {
        F->f->code.push_back(Instr((unsigned char)op, a, b));
        F->f->lines.push_back(F->line);
    }
    int here() { return (int)F->f->code.size(); }
    void patch(int pos, int target) { F->f->code[pos].a = target; }
    void patchToHere(int pos) { patch(pos, here()); }

    bool err(const std::string& m) {
        if (error.empty()) { error = m; errLine = F ? F->line : 0; }
        return false;
    }

    int constStr(const std::string& s) { return ck->addConst(vStr(s)); }
    int constNum(double d, bool isF) { return ck->addConst(isF ? vFloat(d) : vInt((i64)d)); }

    int findLocal(const std::string& n) {
        std::map<std::string, int>::iterator it = F->locals.find(n);
        return it == F->locals.end() ? -1 : it->second;
    }
    int newLocal(const std::string& n) {
        int slot = F->nlocals++;
        F->locals[n] = slot;
        return slot;
    }
    int findGlobal(const std::string& n) {
        std::map<std::string, int>::iterator it = globalSlots.find(n);
        return it == globalSlots.end() ? -1 : it->second;
    }
    int newGlobal(const std::string& n) {
        int slot = (int)globalSlots.size();
        globalSlots[n] = slot;
        return slot;
    }
    int findCallable(const std::string& n) {
        if (!curScene.empty()) {
            int i = ck->findFunc("scene$" + curScene + "$" + n);
            if (i >= 0) return i;
        }
        return ck->findFunc(n);
    }

    bool compileFunc(AstNode* fn, const std::string& namePrefix);
    bool compileStmt(AstNode* n);
    bool compileExpr(AstNode* n);
    bool compileBlock(AstNode* b, bool newScope = true);
    bool compileAssign(AstNode* n);
    bool compileCall(AstNode* n);
    bool compileCondJump(AstNode* cond, Op jumpOp, int& jumpPos);
};

bool Cmp::compileFunc(AstNode* fn, const std::string& namePrefix) {
    FuncDef def;
    def.name = namePrefix + fn->sval;
    def.isAsync = fn->flag;
    def.nparams = (int)fn->names.size();
    int idx = ck->addFunc(def);
    std::string saveScene = curScene;
    FnCtx ctx;
    FnCtx* saveF = F;
    ctx.f = &ck->funcs[idx];
    ctx.topLevel = false;
    ctx.nlocals = def.nparams;
    for (size_t i = 0; i < fn->names.size(); i++) ctx.locals[fn->names[i]] = (int)i;
    F = &ctx;
    F->line = fn->line;
    compileBlock(fn->kids[0], false);
    emit(OP_RET_NULL);
    F->f->nlocals = F->nlocals;
    F = saveF;
    curScene = saveScene;
    return error.empty();
}

bool Cmp::compileBlock(AstNode* b, bool newScope) {
    std::map<std::string, int> saved;
    if (newScope) saved = F->locals;
    for (size_t i = 0; i < b->kids.size(); i++) {
        if (!compileStmt(b->kids[i])) return false;
    }
    if (newScope) F->locals = saved;
    return true;
}

bool Cmp::compileCondJump(AstNode* cond, Op jumpOp, int& jumpPos) {
    if (!compileExpr(cond)) return false;
    jumpPos = here();
    emit(jumpOp, 0);
    return true;
}

bool Cmp::compileAssign(AstNode* n) {
    if (error.size()) return false;
    F->line = n->line;
    AstNode* target = n->kids[0];
    AstNode* value = n->kids[1];
    std::string op = n->sval;
    int arith = -1;
    if (op == "+=") arith = OP_ADD;
    else if (op == "-=") arith = OP_SUB;
    else if (op == "*=") arith = OP_MUL;
    else if (op == "/=") arith = OP_DIV;
    else if (op == "%=") arith = OP_MOD;

    if (target->kind == N_IDENT) {
        const std::string& nm = target->sval;
        int slot = findLocal(nm);
        if (slot >= 0) {
            if (arith >= 0) { emit(OP_LOAD_LOCAL, slot); if (!compileExpr(value)) return false; emit((Op)arith); }
            else if (!compileExpr(value)) return false;
            emit(OP_DUP);
            emit(OP_STORE_LOCAL, slot);
            return true;
        }
        int g = findGlobal(nm);
        if (g < 0 && F->topLevel) g = newGlobal(nm);
        if (g < 0) {
            // 函数内对未知名字赋值 -> 自动声明为局部变量（对新手更友好）
            int s = newLocal(nm);
            if (arith >= 0) { emit(OP_LOAD_LOCAL, s); if (!compileExpr(value)) return false; emit((Op)arith); }
            else if (!compileExpr(value)) return false;
            emit(OP_DUP);
            emit(OP_STORE_LOCAL, s);
            return true;
        }
        if (arith >= 0) { emit(OP_LOAD_GLOBAL, g); if (!compileExpr(value)) return false; emit((Op)arith); }
        else if (!compileExpr(value)) return false;
        emit(OP_DUP);
        emit(OP_STORE_GLOBAL, g);
        return true;
    }
    if (target->kind == N_INDEX) {
        // 赋值要既写成「左边的容器」，又留下一个值给表达式用。
        // 数组下标不能像变量那样 DUP（IDX_SET 从栈顶往下数三个是 obj/idx/val），
        // 所以先把值存进一个临时槽，压好 obj 和 idx 再把值取回来。
        int tv = F->nlocals++;
        if (!compileExpr(target->kids[0])) return false;   // obj
        if (!compileExpr(target->kids[1])) return false;   // idx
        if (arith >= 0) {
            if (!compileExpr(target->kids[0])) return false;
            if (!compileExpr(target->kids[1])) return false;
            emit(OP_IDX_GET);
            if (!compileExpr(value)) return false;
            emit((Op)arith);
        } else {
            if (!compileExpr(value)) return false;
        }
        emit(OP_DUP);
        emit(OP_STORE_LOCAL, tv);      // 临时槽留一份，栈上还剩一份
        emit(OP_IDX_SET);              // 只吃掉 obj/idx/val 三个
        emit(OP_LOAD_LOCAL, tv);       // 把值压回去当表达式结果
        return true;
    }
    if (target->kind == N_FIELD) {
        int k = constStr(target->sval);
        if (!compileExpr(target->kids[0])) return false;
        if (arith >= 0) {
            if (!compileExpr(target->kids[0])) return false;
            emit(OP_FIELD_GET, k);
            if (!compileExpr(value)) return false;
            emit((Op)arith);
        } else {
            if (!compileExpr(value)) return false;
        }
        emit(OP_FIELD_SET, k);
        return true;
    }
    return err("赋值的左边不能是这种表达式");
}

bool Cmp::compileCall(AstNode* n) {
    if (error.size()) return false;
    AstNode* callee = n->kids[0];
    int nargs = (int)n->kids.size() - 1;
    if (callee->kind == N_IDENT) {
        const std::string& nm = callee->sval;
        if (nm == "wait") {
            if (nargs != 1) return err("wait 需要 1 个参数：wait(秒)");
            if (!compileExpr(n->kids[1])) return false;
            emit(OP_WAIT);
            emit(OP_PUSH_NULL);
            return true;
        }
        int lslot = findLocal(nm);
        if (lslot >= 0) {
            emit(OP_LOAD_LOCAL, lslot);
            for (int i = 1; i <= nargs; i++) if (!compileExpr(n->kids[i])) return false;
            emit(OP_CALL, nargs);
            return true;
        }
        int fi = findCallable(nm);
        if (fi >= 0) {
            emit(OP_PUSH_FUNC, fi);
            for (int i = 1; i <= nargs; i++) if (!compileExpr(n->kids[i])) return false;
            emit(OP_CALL, nargs);
            return true;
        }
        int ni = ggsNativeFind(nm.c_str());
        if (ni >= 0) {
            const NativeDef* nd = ggsNativeAt(ni);
            if (nargs < nd->minA || nargs > nd->maxA) {
                char buf[256];
                if (nd->minA == nd->maxA)
                    snprintf(buf, sizeof(buf), "%s 需要 %d 个参数，你写了 %d 个", nm.c_str(), nd->minA, nargs);
                else
                    snprintf(buf, sizeof(buf), "%s 需要 %d~%d 个参数，你写了 %d 个", nm.c_str(), nd->minA, nd->maxA, nargs);
                return err(buf);
            }
            for (int i = 1; i <= nargs; i++) if (!compileExpr(n->kids[i])) return false;
            emit(OP_CALL_NATIVE, ni, nargs);
            return true;
        }
        int g = findGlobal(nm);
        if (g >= 0) {
            emit(OP_LOAD_GLOBAL, g);
            for (int i = 1; i <= nargs; i++) if (!compileExpr(n->kids[i])) return false;
            emit(OP_CALL, nargs);
            return true;
        }
        std::string m = "找不到函数或变量 '" + nm + "'";
        return err(m);
    }
    if (!compileExpr(callee)) return false;
    for (int i = 1; i <= nargs; i++) if (!compileExpr(n->kids[i])) return false;
    emit(OP_CALL, nargs);
    return true;
}

bool Cmp::compileExpr(AstNode* n) {
    if (error.size()) return false;
    if (!n) { emit(OP_PUSH_NULL); return true; }
    F->line = n->line;
    switch (n->kind) {
        case N_NUM: emit(OP_PUSH_CONST, constNum(n->nval, n->flag)); return true;
        case N_STR: emit(OP_PUSH_CONST, constStr(n->sval)); return true;
        case N_BOOLT: emit(n->nval != 0 ? OP_PUSH_TRUE : OP_PUSH_FALSE); return true;
        case N_NULLV: emit(OP_PUSH_NULL); return true;
        case N_IDENT: {
            const std::string& nm = n->sval;
            int l = findLocal(nm);
            if (l >= 0) { emit(OP_LOAD_LOCAL, l); return true; }
            int g = findGlobal(nm);
            if (g >= 0) { emit(OP_LOAD_GLOBAL, g); return true; }
            int fi = findCallable(nm);
            if (fi >= 0) { emit(OP_PUSH_FUNC, fi); return true; }
            std::string m = "没有定义的变量 '" + nm + "'";
            return err(m);
        }
        case N_ARRAY: {
            for (size_t i = 0; i < n->kids.size(); i++) if (!compileExpr(n->kids[i])) return false;
            emit(OP_NEW_ARRAY, (int)n->kids.size());
            return true;
        }
        case N_OBJ: {
            for (size_t i = 0; i < n->names.size(); i++) {
                emit(OP_PUSH_CONST, constStr(n->names[i]));
                if (!compileExpr(n->kids[i])) return false;
            }
            emit(OP_NEW_OBJ, (int)n->names.size());
            return true;
        }
        case N_BINARY: {
            const std::string& op = n->sval;
            if (op == "&&") {
                if (!compileExpr(n->kids[0])) return false;
                int j = here(); emit(OP_JMP_FALSE_KEEP, 0);
                emit(OP_POP);
                if (!compileExpr(n->kids[1])) return false;
                patchToHere(j);
                return true;
            }
            if (op == "||") {
                if (!compileExpr(n->kids[0])) return false;
                int j = here(); emit(OP_JMP_TRUE_KEEP, 0);
                emit(OP_POP);
                if (!compileExpr(n->kids[1])) return false;
                patchToHere(j);
                return true;
            }
            if (!compileExpr(n->kids[0])) return false;
            if (!compileExpr(n->kids[1])) return false;
            if (op == "+") emit(OP_ADD);
            else if (op == "-") emit(OP_SUB);
            else if (op == "*") emit(OP_MUL);
            else if (op == "/") emit(OP_DIV);
            else if (op == "%") emit(OP_MOD);
            else if (op == "==") emit(OP_EQ);
            else if (op == "!=") emit(OP_NE);
            else if (op == "<") emit(OP_LT);
            else if (op == "<=") emit(OP_LE);
            else if (op == ">") emit(OP_GT);
            else if (op == ">=") emit(OP_GE);
            else return err("不支持的运算符 " + op);
            return true;
        }
        case N_UNARY: {
            const std::string& op = n->sval;
            if (op == "!" ) { if (!compileExpr(n->kids[0])) return false; emit(OP_NOT); return true; }
            if (op == "-") { if (!compileExpr(n->kids[0])) return false; emit(OP_NEG); return true; }
            if (op == "+") { return compileExpr(n->kids[0]); }
            if (op == "++" || op == "--" || op == "post++" || op == "post--") {
                AstNode* t = n->kids[0];
                int delta = (op == "++" || op == "post++") ? 1 : -1;
                if (t->kind == N_IDENT) {
                    int l = findLocal(t->sval);
                    if (l >= 0) {
                        emit(OP_LOAD_LOCAL, l);
                        emit(OP_PUSH_CONST, constNum(1, false));
                        emit(delta > 0 ? OP_ADD : OP_SUB);
                        emit(OP_DUP);
                        emit(OP_STORE_LOCAL, l);
                        return true;
                    }
                    int g = findGlobal(t->sval);
                    if (g >= 0) {
                        emit(OP_LOAD_GLOBAL, g);
                        emit(OP_PUSH_CONST, constNum(1, false));
                        emit(delta > 0 ? OP_ADD : OP_SUB);
                        emit(OP_DUP);
                        emit(OP_STORE_GLOBAL, g);
                        return true;
                    }
                }
                return err("++/-- 只能用在变量上");
            }
            return err("不支持的运算符 " + op);
        }
        case N_TERNARY: {
            if (!compileExpr(n->kids[0])) return false;
            int jf = here(); emit(OP_JMP_FALSE, 0);
            if (!compileExpr(n->kids[1])) return false;
            int je = here(); emit(OP_JMP, 0);
            patchToHere(jf);
            if (!compileExpr(n->kids[2])) return false;
            patchToHere(je);
            return true;
        }
        case N_ASSIGN: return compileAssign(n);
        case N_CALL: return compileCall(n);
        case N_METHOD: {
            if (!compileExpr(n->kids[0])) return false;
            for (size_t i = 1; i < n->kids.size(); i++) if (!compileExpr(n->kids[i])) return false;
            emit(OP_CALL_METHOD, (int)n->kids.size() - 1, constStr(n->sval));
            return true;
        }
        case N_INDEX: {
            if (!compileExpr(n->kids[0])) return false;
            if (!compileExpr(n->kids[1])) return false;
            emit(OP_IDX_GET);
            return true;
        }
        case N_FIELD: {
            if (!compileExpr(n->kids[0])) return false;
            emit(OP_FIELD_GET, constStr(n->sval));
            return true;
        }
        case N_AWAIT: {
            // await f(a, b) 编译成：唤醒 f，然后挂起等待它结束，栈上留下返回值
            AstNode* call = n->kids[0];
            if (call->kind != N_CALL) return err("await 后面要跟函数调用，比如 await loadLevel(1)");
            AstNode* callee = call->kids[0];
            int nargs = (int)call->kids.size() - 1;
            if (callee->kind == N_IDENT) {
                int l = findLocal(callee->sval);
                if (l >= 0) emit(OP_LOAD_LOCAL, l);
                else {
                    int fi = findCallable(callee->sval);
                    if (fi < 0) return err("找不到要等待的函数 '" + callee->sval + "'");
                    emit(OP_PUSH_FUNC, fi);
                }
            } else {
                if (!compileExpr(callee)) return false;
            }
            for (int i = 1; i <= nargs; i++) if (!compileExpr(call->kids[i])) return false;
            emit(OP_WAKE, nargs);
            emit(OP_JOIN);
            return true;
        }
        case N_WAKE: {
            AstNode* call = n->kids[0];
            if (call->kind != N_CALL) return err("wake 后面要跟函数调用，比如 wake enemy()");
            AstNode* callee = call->kids[0];
            int nargs = (int)call->kids.size() - 1;
            if (callee->kind == N_IDENT) {
                int l = findLocal(callee->sval);
                if (l >= 0) emit(OP_LOAD_LOCAL, l);
                else {
                    int fi = findCallable(callee->sval);
                    if (fi < 0) {
                        std::string m = "找不到要唤醒的函数 '" + callee->sval + "'";
                        return err(m);
                    }
                    emit(OP_PUSH_FUNC, fi);
                }
            } else {
                if (!compileExpr(callee)) return false;
            }
            for (int i = 1; i <= nargs; i++) if (!compileExpr(call->kids[i])) return false;
            emit(OP_WAKE, nargs);
            return true;
        }
        default: return err("这里不能这样写");
    }
}

bool Cmp::compileStmt(AstNode* n) {
    if (error.size()) return false;
    if (!n) return true;
    F->line = n->line;
    switch (n->kind) {
        case N_LET: {
            if (F->topLevel) {
                int g = findGlobal(n->sval);
                if (g < 0) g = newGlobal(n->sval);
                if (n->kids.size()) { if (!compileExpr(n->kids[0])) return false; }
                else emit(OP_PUSH_NULL);
                emit(OP_DEF_GLOBAL, g);
            } else {
                int slot = newLocal(n->sval);
                if (n->kids.size()) { if (!compileExpr(n->kids[0])) return false; }
                else emit(OP_PUSH_NULL);
                emit(OP_STORE_LOCAL, slot);
            }
            return true;
        }
        case N_ASSIGN: if (!compileAssign(n)) return false; emit(OP_POP); return true;
        case N_EXPRSTMT: {
            if (!compileExpr(n->kids[0])) return false;
            emit(OP_POP);
            return true;
        }
        case N_IF: {
            if (!compileExpr(n->kids[0])) return false;
            int jf = here(); emit(OP_JMP_FALSE, 0);
            if (!compileStmt(n->kids[1])) return false;
            if (n->kids.size() > 2) {
                int je = here(); emit(OP_JMP, 0);
                patchToHere(jf);
                if (!compileStmt(n->kids[2])) return false;
                patchToHere(je);
            } else {
                patchToHere(jf);
            }
            return true;
        }
        case N_BLOCK: return compileBlock(n);
        case N_WHILE: {
            int start = here();
            if (!compileExpr(n->kids[0])) return false;
            int jf = here(); emit(OP_JMP_FALSE, 0);
            LoopCtx lc; F->loops.push_back(lc);
            if (!compileStmt(n->kids[1])) return false;
            emit(OP_JMP, start);
            patchToHere(jf);
            LoopCtx& l = F->loops.back();
            for (size_t i = 0; i < l.breakJumps.size(); i++) patchToHere(l.breakJumps[i]);
            for (size_t i = 0; i < l.continueJumps.size(); i++) patch(l.continueJumps[i], start);
            F->loops.pop_back();
            return true;
        }
        case N_FOR: {
            std::map<std::string, int> saved = F->locals;
            if (n->kids[0]) { if (!compileStmt(n->kids[0])) return false; }
            int start = here();
            int jf = -1;
            if (n->kids[1]) {
                if (!compileExpr(n->kids[1])) return false;
                jf = here(); emit(OP_JMP_FALSE, 0);
            }
            LoopCtx lc; F->loops.push_back(lc);
            if (!compileStmt(n->kids[3])) return false;
            int stepAddr = here();
            if (n->kids[2]) { if (!compileExpr(n->kids[2])) return false; emit(OP_POP); }
            emit(OP_JMP, start);
            if (jf >= 0) patchToHere(jf);
            LoopCtx& l = F->loops.back();
            for (size_t i = 0; i < l.breakJumps.size(); i++) patchToHere(l.breakJumps[i]);
            for (size_t i = 0; i < l.continueJumps.size(); i++) patch(l.continueJumps[i], stepAddr);
            F->loops.pop_back();
            F->locals = saved;
            return true;
        }
        case N_FORIN: {
            std::map<std::string, int> saved = F->locals;
            int sArr = newLocal("$iter");
            int sIdx = newLocal("$idx");
            if (!compileExpr(n->kids[0])) return false;
            emit(OP_STORE_LOCAL, sArr);
            emit(OP_PUSH_CONST, constNum(0, false));
            emit(OP_STORE_LOCAL, sIdx);
            int slot = newLocal(n->sval);
            int start = here();
            emit(OP_LOAD_LOCAL, sArr);
            emit(OP_LOAD_LOCAL, sIdx);
            int jmpEnd = here(); emit(OP_ITER_NEXT, 0);
            emit(OP_STORE_LOCAL, slot);
            LoopCtx lc; F->loops.push_back(lc);
            if (!compileStmt(n->kids[1])) return false;
            LoopCtx& l = F->loops.back();
            // continue 时也要推进下标：直接跳回 start 会造成死循环，这里让 continue 走自增
            int contAddr = here();
            emit(OP_LOAD_LOCAL, sIdx);
            emit(OP_PUSH_CONST, constNum(1, false));
            emit(OP_ADD);
            emit(OP_STORE_LOCAL, sIdx);
            emit(OP_JMP, start);
            patchToHere(jmpEnd);
            for (size_t i = 0; i < l.continueJumps.size(); i++) patch(l.continueJumps[i], contAddr);
            for (size_t i = 0; i < l.breakJumps.size(); i++) patchToHere(l.breakJumps[i]);
            F->loops.pop_back();
            F->locals = saved;
            return true;
        }
        case N_RETURN: {
            if (n->kids.size()) { if (!compileExpr(n->kids[0])) return false; emit(OP_RET); }
            else emit(OP_RET_NULL);
            return true;
        }
        case N_BREAK: {
            if (F->loops.empty()) return err("break 只能写在循环里");
            int j = here(); emit(OP_JMP, 0);
            F->loops.back().breakJumps.push_back(j);
            return true;
        }
        case N_CONTINUE: {
            if (F->loops.empty()) return err("continue 只能写在循环里");
            int j = here(); emit(OP_JMP, 0);
            F->loops.back().continueJumps.push_back(j);
            return true;
        }
        case N_WAKE: {
            if (!compileExpr(n)) return false;
            emit(OP_POP);
            return true;
        }
        case N_FUNCDECL: return err("函数不能在函数里面定义");
        case N_SCENEDECL: return err("场景声明只能写在最外层");
        default: return err("不支持的语句");
    }
}

} // namespace

bool Compiler::compile(AstProgram& prog, Chunk& out) {
    Cmp c;
    c.ck = &out;
    out.consts.clear();
    out.funcs.clear();
    out.funcIndex.clear();
    out.scenes.clear();

    // 预置隐式全局：me 指向“本脚本绑定的角色”（单文件项目里是 null）
    // 放在最前面，保证每个脚本的 me 都是 0 号全局，运行时可安全写入。
    c.newGlobal("me");

    // 预扫描全局变量
    for (size_t i = 0; i < prog.root->kids.size(); i++) {
        AstNode* st = prog.root->kids[i];
        if (st->kind == N_LET) c.newGlobal(st->sval);
    }
    for (size_t i = 0; i < prog.root->kids.size(); i++) {
        AstNode* st = prog.root->kids[i];
        if (st->kind == N_ASSIGN && st->kids[0]->kind == N_IDENT) c.newGlobal(st->kids[0]->sval);
    }

    // 函数体里的隐式全局（setup() 里 hero = actor(...) 这种写法）
    {
        std::map<std::string, bool> declared, seen;
        collectDeclared(prog.root, declared);
        for (size_t i = 0; i < prog.root->kids.size(); i++) {
            AstNode* st = prog.root->kids[i];
            if (st->kind == N_ASSIGN && st->kids[0]->kind == N_IDENT) seen[st->kids[0]->sval] = true;
        }
        std::vector<std::string> extra;
        collectImplicit(prog.root, declared, seen, extra);
        for (size_t i = 0; i < extra.size(); i++) c.newGlobal(extra[i]);
    }

    // 先登记所有函数
    FuncDef initDef;
    initDef.name = "__init";
    int initIdx = out.addFunc(initDef);
    (void)initIdx;

    for (size_t i = 0; i < prog.root->kids.size(); i++) {
        AstNode* st = prog.root->kids[i];
        if (st->kind == N_FUNCDECL) {
            FuncDef d;
            d.name = st->sval;
            d.isAsync = st->flag;
            d.nparams = (int)st->names.size();
            out.addFunc(d);
        } else if (st->kind == N_SCENEDECL) {
            out.scenes.push_back(st->sval);
            for (size_t k = 0; k < st->kids.size(); k++) {
                AstNode* f = st->kids[k];
                if (f->kind == N_FUNCDECL) {
                    FuncDef d;
                    d.name = "scene$" + st->sval + "$" + f->sval;
                    d.isAsync = f->flag;
                    d.nparams = (int)f->names.size();
                    out.addFunc(d);
                }
            }
        }
    }

    // 填函数体
    for (size_t i = 0; i < prog.root->kids.size(); i++) {
        AstNode* st = prog.root->kids[i];
        if (st->kind == N_FUNCDECL) {
            c.curScene = "";
            int idx = out.findFunc(st->sval);
            FnCtx ctx;
            FnCtx* saveF = c.F;
            ctx.f = &out.funcs[idx];
            ctx.nlocals = ctx.f->nparams;
            for (size_t k = 0; k < st->names.size(); k++) ctx.locals[st->names[k]] = (int)k;
            c.F = &ctx;
            c.F->line = st->line;
            c.compileBlock(st->kids[0], false);
            c.emit(OP_RET_NULL);
            ctx.f->nlocals = ctx.nlocals;
            c.F = saveF;
        } else if (st->kind == N_SCENEDECL) {
            for (size_t k = 0; k < st->kids.size(); k++) {
                AstNode* f = st->kids[k];
                if (f->kind != N_FUNCDECL) continue;
                c.curScene = st->sval;
                int idx = out.findFunc("scene$" + st->sval + "$" + f->sval);
                FnCtx ctx;
                FnCtx* saveF = c.F;
                ctx.f = &out.funcs[idx];
                ctx.nlocals = ctx.f->nparams;
                for (size_t q = 0; q < f->names.size(); q++) ctx.locals[f->names[q]] = (int)q;
                c.F = &ctx;
                c.F->line = f->line;
                c.compileBlock(f->kids[0], false);
                c.emit(OP_RET_NULL);
                ctx.f->nlocals = ctx.nlocals;
                c.F = saveF;
                c.curScene = "";
            }
        }
    }

    // 最外层语句 -> __init
    {
        FnCtx ctx;
        FnCtx* saveF = c.F;
        c.F = &ctx;
        ctx.f = &out.funcs[0];
        ctx.topLevel = true;
        c.F->line = 1;
        for (size_t i = 0; i < prog.root->kids.size(); i++) {
            AstNode* st = prog.root->kids[i];
            if (st->kind == N_FUNCDECL || st->kind == N_SCENEDECL) continue;
            if (!c.compileStmt(st)) break;
        }
        c.emit(OP_RET_NULL);
        ctx.f->nlocals = ctx.nlocals;
        c.F = saveF;
    }

    if (!c.error.empty()) { error = c.error; errLine = c.errLine; return false; }
    out.nglobals = (int)c.globalSlots.size();
    return true;
}
