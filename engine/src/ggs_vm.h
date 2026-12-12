// GoGameScript 虚拟机（字节码 + 协作式协程）
#ifndef GGS_VM_H
#define GGS_VM_H

#include "ggs_value.h"
#include "ggs_ast.h"
#include "ggs_native.h"
#include <set>

enum Op {
    OP_NOP = 0,
    OP_PUSH_NULL,
    OP_PUSH_CONST,      // a = 常量下标
    OP_PUSH_TRUE,
    OP_PUSH_FALSE,
    OP_PUSH_FUNC,       // a = 函数下标
    OP_LOAD_LOCAL,      // a
    OP_STORE_LOCAL,     // a
    OP_LOAD_GLOBAL,     // a
    OP_STORE_GLOBAL,    // a
    OP_DEF_GLOBAL,      // a
    OP_POP,
    OP_DUP,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
    OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE,
    OP_NEG, OP_NOT,
    OP_JMP,             // a = 目标
    OP_JMP_FALSE,       // a = 目标（弹出条件）
    OP_JMP_FALSE_KEEP,  // a = 目标（不弹出，用于 &&）
    OP_JMP_TRUE_KEEP,   // a = 目标（不弹出，用于 ||）
    OP_CALL,            // a = 参数个数
    OP_CALL_NATIVE,     // a = 原生函数下标, b = 参数个数
    OP_CALL_METHOD,     // a = 参数个数, b = 名字常量
    OP_RET,
    OP_RET_NULL,
    OP_NEW_ARRAY,       // a = 个数
    OP_NEW_OBJ,         // a = 键值对个数
    OP_IDX_GET,
    OP_IDX_SET,
    OP_FIELD_GET,       // a = 名字常量
    OP_FIELD_SET,       // a = 名字常量
    OP_INC_LOCAL,       // a = 槽位, b = 增量(±1)
    OP_WAIT,
    OP_WAKE,            // a = 参数个数（函数值在参数之下）
    OP_JOIN,
    OP_ITER_PREP,       // a = 迭代器槽, b = 值槽
    OP_ITER_NEXT,       // a = 迭代器槽, b = 值槽, 失败跳 b? 用 c
    OP_HALT
};

struct Instr {
    unsigned char op;
    int a, b;
    Instr() : op(0), a(0), b(0) {}
    Instr(unsigned char o, int aa = 0, int bb = 0) : op(o), a(aa), b(bb) {}
};

struct FuncDef {
    std::string name;
    int nparams;
    int nlocals;
    bool isAsync;
    std::vector<Instr> code;
    std::vector<int> lines;
    FuncDef() : nparams(0), nlocals(0), isAsync(false) {}
};

struct Chunk {
    std::vector<Value> consts;
    std::vector<FuncDef> funcs;
    std::map<std::string, int> funcIndex;
    std::vector<std::string> scenes;
    int nglobals;
    Chunk() : nglobals(0) {}
    int addConst(const Value& v);
    int addFunc(const FuncDef& f);
    int findFunc(const std::string& n) const;
};

// 编译
struct Compiler {
    Chunk* chunk;
    std::string error;
    int errLine;
    Compiler() : chunk(0), errLine(0) {}
    bool compile(AstProgram& prog, Chunk& out);
};

// 字节码存盘
bool chunkSave(const Chunk& c, const std::string& path);
bool chunkLoad(Chunk& c, const std::string& path);
bool chunkSerialize(const Chunk& c, std::string& out);
bool chunkDeserialize(Chunk& c, const std::string& data);

// 编译器固定把隐式全局 me 放在 0 号槽位（见 ggs_compiler.cpp 预置隐式全局），
// 运行时引擎直接把绑定的角色句柄写进 globals[GGS_ME_SLOT]。
// 注意：VM::reset 会清掉 gnames，所以这里不能用 findGlobal("me") 找。
#define GGS_ME_SLOT 0

enum TaskState { TS_READY = 0, TS_WAITING, TS_DONE, TS_ERROR };

struct Frame {
    int fidx;
    size_t ip;
    int base;
    Frame() : fidx(0), ip(0), base(0) {}
};

struct Task {
    int id;
    std::vector<Value> stack;
    std::vector<Frame> frames;
    int state;
    double waitUntil;
    int waitTask;        // 等待另一个任务
    Value ret;
    bool isMain;
    std::string name;
    std::string err;

    Task() : id(0), state(TS_READY), waitUntil(0), waitTask(0), isMain(false) {}
};

struct Engine;

struct VM {
    Chunk* chunk;
    std::vector<Value> globals;
    std::map<std::string, int> gnames;
    std::vector<Task*> tasks;
    int nextTaskId;
    double now;
    double dt;
    std::string err;
    int errLine;
    Engine* engine;
    int instrBudget;

    VM();
    ~VM();

    void reset(Chunk* c);
    int findGlobal(const std::string& n);
    int declareGlobal(const std::string& n);
    Task* spawnFunc(int fidx, std::vector<Value>& args, bool isMain);
    void killAll();
    // 返回 true 表示任务结束（完成或出错）
    bool step(Task* t);
    bool runFrame();
    void updateTimers(double now);
    Value callNow(int fidx, std::vector<Value>& args, bool* ok);
    Task* findTask(int id);

    // 错误
    void setError(Task* t, const std::string& msg, int line);
};

double ggsTime();

#endif
