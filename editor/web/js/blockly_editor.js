/* GoGame 积木编程（Blockly）

设计说明：
  - 语句结构用真正的 Blockly 块（C 形块、拖拽、缩进、复制粘贴、撤销都由 Blockly 负责）；
  - 表达式也递归拆成积木：数值 / 文本 / 变量 / 运算 / 比较 / 逻辑 / 下标 / 字段 /
    函数调用 / 数组 / 对象 / 三元 / await … 都有对应的取值积木；
    只有极少数无法结构化的写法才退回「值 <原文>」文本块，保证不会丢代码；
  - 源码是唯一真相：代码改动 → 重建积木；积木改动 → 回写代码。
    两边通过「生成结果是否与当前代码相同」来避免死循环；
  - 生成表达式时按运算符优先级补括号，保证 (a+b)*c 这类代码往返后语义不变；
  - 独立注释行 / 行尾注释会变成灰色「注释」积木，编辑积木时不会把注释冲掉。
*/
(function (global) {
  const C = {
    events: '#b58b00',
    flow: '#cb8009',
    action: '#3576cc',
    draw: '#7050c8',
    op: '#2f9a38',
    data: '#c8690c',
    sound: '#a847a8',
    system: '#2b8484',
    raw: '#4a5160',
    comment: '#5a6270'
  };

  // 二元运算符优先级（数值越大结合越紧），生成代码时用它决定要不要补括号
  const PREC = {
    '||': 2, '&&': 3,
    '==': 4, '!=': 4,
    '<': 5, '>': 5, '<=': 5, '>=': 5,
    '+': 6, '-': 6,
    '*': 7, '/': 7, '%': 7
  };
  const BIN_OPTS = [
    ['或 ||', '||'], ['且 &&', '&&'],
    ['等于 ==', '=='], ['不等于 !=', '!='],
    ['小于 <', '<'], ['大于 >', '>'], ['不大于 <=', '<='], ['不小于 >=', '>='],
    ['加 +', '+'], ['减 -', '-'], ['乘 *', '*'], ['除 /', '/'], ['取余 %', '%']
  ];
  const ASSIGN_OPTS = [
    ['=', '='], ['+=', '+='], ['-=', '-='], ['*=', '*='], ['/=', '/='], ['%=', '%=']
  ];
  const UNARY_OPTS = [
    ['负号 -', '-'], ['正号 +', '+'], ['取反 !', '!'],
    ['后置自增 ++', 'post++'], ['后置自减 --', 'post--']
  ];
  const KEY_OPTS = [
    ['left', 'left'], ['right', 'right'], ['up', 'up'], ['down', 'down'],
    ['space', 'space'], ['enter', 'enter'], ['escape', 'escape'],
    ['shift', 'shift'], ['ctrl', 'ctrl'], ['alt', 'alt'],
    ['a', 'a'], ['d', 'd'], ['w', 'w'], ['s', 's'],
    ['j', 'j'], ['k', 'k'], ['l', 'l'], ['i', 'i']
  ];

  /* ---------------- 积木定义 ---------------- */
  function define() {
    if (Blockly.Blocks.g_setup) return;

    const J = [];
    const FI = function (name, text) { return { type: 'field_input', name: name, text: text }; };
    const FD = function (name, options) { return { type: 'field_dropdown', name: name, options: options }; };
    const IV = function (name) { return { type: 'input_value', name: name, check: 'Expr' }; };
    const IS = function (name) { return { type: 'input_statement', name: name }; };
    const ST = { previousStatement: null, nextStatement: null };

    function push(o) { J.push(o); }
    function stmt(type, colour, extra) {
      const o = { type: type, colour: colour, previousStatement: null, nextStatement: null };
      if (extra) for (const k in extra) o[k] = extra[k];
      return o;
    }

    // ---- 事件 / 定义 ----
    push({ type: 'g_setup', message0: '当游戏开始 setup', message1: '%1',
      args1: [IS('BODY')], colour: C.events, hat: 'cap', tooltip: '游戏启动时执行一次' });
    push({ type: 'g_loop', message0: '每一帧 loop', message1: '%1',
      args1: [IS('BODY')], colour: C.events, hat: 'cap', tooltip: '每一帧执行一次（默认 60 帧/秒）' });
    push({ type: 'g_func', message0: '定义函数 %1 参数 (%2) %3',
      args0: [FI('NAME', 'myFunc'), FI('PARAMS', ''),
        { type: 'field_checkbox', name: 'ASYNC', checked: false }],
      message1: '%1', args1: [IS('BODY')], colour: C.events,
      tooltip: '勾选后面那个框表示 async（里面可以 wait）' });
    push({ type: 'g_scene', message0: '场景 %1',
      args0: [FI('NAME', 'level1')], message1: '%1', args1: [IS('BODY')],
      colour: C.events, hat: 'cap', tooltip: 'scene "名字" { … }' });

    // ---- 流程 ----
    push({ type: 'g_if', message0: '如果 %1', args0: [IV('COND')],
      message1: '%1', args1: [IS('BODY')], colour: C.flow,
      previousStatement: null, nextStatement: null });
    push({ type: 'g_ifelse', message0: '如果 %1', args0: [IV('COND')],
      message1: '那么 %1', args1: [IS('BODY')],
      message2: '否则 %1', args2: [IS('ELSE')], colour: C.flow,
      previousStatement: null, nextStatement: null });
    push({ type: 'g_while', message0: '只要 %1 就一直重复', args0: [IV('COND')],
      message1: '%1', args1: [IS('BODY')], colour: C.flow,
      previousStatement: null, nextStatement: null });
    push({ type: 'g_for', message0: '计数循环 初始化 %1 ; 条件 %2 ; 每轮 %3',
      args0: [FI('INIT', 'let i = 0'), FI('COND', 'i < 10'), FI('STEP', 'i++')],
      message1: '%1', args1: [IS('BODY')], colour: C.flow,
      previousStatement: null, nextStatement: null });
    push({ type: 'g_forin', message0: '对 %1 里的每一项 %2',
      args0: [FI('ITER', 'list'), FI('VAR', 'item')],
      message1: '%1', args1: [IS('BODY')], colour: C.flow,
      previousStatement: null, nextStatement: null });
    push({ type: 'g_return', message0: '返回 %1', args0: [IV('VALUE')],
      colour: C.flow, previousStatement: null, nextStatement: null,
      tooltip: '留空表示不返回任何东西' });
    push(stmt('g_break', C.flow, { message0: '跳出循环' }));
    push(stmt('g_continue', C.flow, { message0: '进入下一轮' }));
    push(stmt('g_wait', C.flow, {
      message0: '等待 %1 秒', args0: [FI('SEC', '1')],
      tooltip: '等价于 wait(秒)；只能在 async 函数里用' }));
    push(stmt('g_wake', C.flow, {
      message0: '并行运行 %1 ( %2 )',
      args0: [FI('NAME', 'spawn'), FI('ARGS', '')],
      tooltip: 'wake：不等待，直接继续往下走' }));
    push(stmt('g_await', C.flow, {
      message0: '等待 %1 ( %2 ) 跑完',
      args0: [FI('NAME', 'loadLevel'), FI('ARGS', '')] }));
    push(stmt('g_block', C.flow, {
      message0: '代码块', message1: '%1', args1: [IS('BODY')],
      tooltip: '独立的一对 { }，通常用来限制变量作用域' }));
    push(stmt('g_exprstmt', C.flow, {
      message0: '执行表达式 %1', args0: [IV('VALUE')],
      tooltip: '单独成句的表达式，例如 i++ 或 f()' }));
    push(stmt('g_incdec', C.flow, {
      message0: '让 %1 %2',
      args0: [FI('TARGET', 'i'), FD('OP', [['自增 ++', 'post++'], ['自减 --', 'post--']])],
      tooltip: 'i++ / i--' }));
    push(stmt('g_comment', C.comment, {
      message0: '注释 %1', args0: [FI('TEXT', '// ...')],
      tooltip: '源码里的注释，原样保留' }));

    // ---- 动作 / 常用函数 ----
    push(stmt('g_call', C.action, {
      message0: '%1 ( %2 )', args0: [FI('NAME', 'print'), FI('ARGS', '"你好"')],
      tooltip: '调用任意函数：上面写函数名，括号里写参数（快捷写法）' }));
    push(stmt('g_callstmt', C.action, {
      message0: '调用 %1', args0: [FI('NAME', 'print')],
      message1: '参数 %1', args1: [IS('ARGS')],
      tooltip: '调用任意函数，参数是可拖拽的取值积木' }));

    // ---- 变量 ----
    push(stmt('g_let', C.data, {
      message0: '新建 %1 %2 = %3',
      args0: [FD('KIND', [['变量', 'let'], ['常量', 'const']]), FI('NAME', 'value'), IV('VALUE')],
      tooltip: '值插槽留空就是 let x;（没有初值）' }));
    push(stmt('g_assign', C.data, {
      message0: '把 %1 %2 %3',
      args0: [FI('TARGET', 'hero.x'), FD('OP', ASSIGN_OPTS), IV('VALUE')] }));

    // ---- 兜底 ----
    push(stmt('g_raw', C.raw, {
      message0: '原始代码 %1', args0: [FI('CODE', '// ...')],
      tooltip: '这段代码积木看不懂，原样保留；在代码视图里编辑更方便' }));

    // ---- 序列元素（语句型，接在「数组 / 对象 / 参数」的语句输入里）----
    push(stmt('g_arg', C.op, { message0: '参数 %1', args0: [IV('V')] }));
    push(stmt('g_item', C.op, { message0: '一项 %1', args0: [IV('V')] }));
    push(stmt('g_pair', C.op, { message0: '键 %1 : %2', args0: [FI('K', 'key'), IV('V')] }));

    // ---- 取值积木 ----
    push({ type: 'g_expr', message0: '值 %1', args0: [FI('CODE', 'true')],
      output: 'Expr', colour: C.raw,
      tooltip: '直接写一段表达式。无法结构化的代码会变成这个块，双击就能改。' });
    push({ type: 'g_num', message0: '数字 %1', args0: [FI('V', '0')],
      output: 'Expr', colour: C.op });
    push({ type: 'g_str', message0: '文本 %1', args0: [FI('V', '')],
      output: 'Expr', colour: C.op, tooltip: '写文本内容，不用加引号' });
    push({ type: 'g_bool', message0: '布尔 %1',
      args0: [FD('B', [['真 true', 'TRUE'], ['假 false', 'FALSE']])],
      output: 'Expr', colour: C.op });
    push({ type: 'g_null', message0: '空值 null', output: 'Expr', colour: C.op });
    push({ type: 'g_ident', message0: '变量 %1', args0: [FI('NAME', 'x')],
      output: 'Expr', colour: C.op });
    push({ type: 'g_me', message0: '我的节点 me', output: 'Expr', colour: C.op,
      tooltip: '脚本绑定的那个节点' });
    push({ type: 'g_key', message0: '按住 %1', args0: [FI('KEY', 'space')],
      output: 'Expr', colour: C.op, tooltip: 'key(键)：这个键是不是一直按着' });
    push({ type: 'g_keypressed', message0: '刚按下 %1', args0: [FI('KEY', 'space')],
      output: 'Expr', colour: C.op, tooltip: 'keyPressed(键)：只在按下的那一帧为真' });
    push({ type: 'g_collide', message0: '%1 和 %2 相碰',
      args0: [IV('A'), IV('B')], output: 'Expr', colour: C.op,
      tooltip: 'collide(a, b)：两个节点的碰撞箱是否重叠' });
    push({ type: 'g_callon', message0: '让 %1 执行 %2 参数 %3',
      args0: [IV('NODE'), FI('FN', 'hit'), FI('ARGS', '6')],
      output: 'Expr', colour: C.op,
      tooltip: 'callOn(节点, 函数, 参数)：在别的节点脚本里调函数并取回返回值' });
    push({ type: 'g_field', message0: '%1 的 %2',
      args0: [IV('NODE'), FI('ATTR', 'x')], output: 'Expr', colour: C.op,
      tooltip: '读某个节点/对象的属性，比如 me 的 x' });
    push({ type: 'g_index', message0: '%1 的第 %2 项',
      args0: [IV('OBJ'), IV('IDX')], output: 'Expr', colour: C.op,
      tooltip: 'arr[i] / grid[y][x]' });
    push({ type: 'g_random', message0: '随机整数 %1 到 %2',
      args0: [IV('MIN'), IV('MAX')], output: 'Expr', colour: C.op,
      tooltip: 'randomInt(最小, 最大)，含两端' });
    push({ type: 'g_bin', message0: '%1 %2 %3',
      args0: [IV('A'), FD('OP', BIN_OPTS), IV('B')], output: 'Expr', colour: C.op,
      tooltip: '二元运算 / 比较 / 逻辑，会自动补括号保证优先级不变' });
    push({ type: 'g_unary', message0: '%1 %2',
      args0: [FD('OP', UNARY_OPTS), IV('V')], output: 'Expr', colour: C.op });
    push({ type: 'g_group', message0: '( %1 )', args0: [IV('V')],
      output: 'Expr', colour: C.op, tooltip: '手动加括号' });
    push({ type: 'g_ternary', message0: '%1 ? %2 : %3',
      args0: [IV('C'), IV('A'), IV('B')], output: 'Expr', colour: C.op });
    push({ type: 'g_awaitexpr', message0: '等待并取回 %1', args0: [IV('V')],
      output: 'Expr', colour: C.flow });
    push({ type: 'g_wakeexpr', message0: '并行启动 %1', args0: [IV('V')],
      output: 'Expr', colour: C.flow });
    push({ type: 'g_callv', message0: '调用 %1', args0: [FI('NAME', 'f')],
      message1: '参数 %1', args1: [IS('ARGS')], output: 'Expr', colour: C.action,
      tooltip: '函数调用（作为值使用），参数是可拖拽的取值积木' });
    push({ type: 'g_methodv', message0: '让 %1 调用 %2',
      args0: [IV('NODE'), FI('FN', 'hit')],
      message1: '参数 %1', args1: [IS('ARGS')], output: 'Expr', colour: C.action });
    push({ type: 'g_array', message0: '数组', message1: '%1', args1: [IS('ITEMS')],
      output: 'Expr', colour: C.data });
    push({ type: 'g_obj', message0: '对象', message1: '%1', args1: [IS('ITEMS')],
      output: 'Expr', colour: C.data });

    Blockly.common.defineBlocksWithJsonArray(J);
  }

  /* ---------------- 源码工具 ---------------- */
  function byteMap(src) {
    const cum = new Array(src.length + 1);
    let b = 0;
    for (let i = 0; i < src.length; i++) {
      cum[i] = b;
      const c = src.charCodeAt(i);
      if (c < 0x80) b += 1;
      else if (c < 0x800) b += 2;
      else if (c >= 0xD800 && c <= 0xDBFF) {
        b += 4;
        cum[i + 1] = b;
        i++;
        if (i < src.length) cum[i] = b;
        continue;
      } else b += 3;
    }
    cum[src.length] = b;
    return function (byteOff) {
      let lo = 0, hi = src.length;
      while (lo < hi) {
        const mid = (lo + hi + 1) >> 1;
        if (cum[mid] <= byteOff) lo = mid; else hi = mid - 1;
      }
      return lo;
    };
  }

  function fixOffsets(node, map) {
    if (!node || typeof node !== 'object') return;
    if (typeof node.s === 'number') node.s = map(node.s);
    if (typeof node.e === 'number') node.e = map(node.e);
    if (node.kids) for (let i = 0; i < node.kids.length; i++) fixOffsets(node.kids[i], map);
  }

  function lineStartOf(src, pos) { return src.lastIndexOf('\n', pos - 1) + 1; }

  function stmtSpan(src, node) {
    let s = lineStartOf(src, node.s);
    let e = node.e;
    while (e < src.length) {
      const c = src[e];
      if (c === ';') { e++; break; }
      if (c === '\n' || c === '}') break;
      e++;
    }
    while (e < src.length && (src[e] === ' ' || src[e] === '\t')) e++;
    if (src[e] === '\n') e++;
    return [s, e];
  }

  /* ---------------- 编辑器 ---------------- */
  function BlockEditor(host, opts) {
    define();
    this.host = host;
    this.opts = opts || {};
    this.suppress = false;
    this.pending = null;
    this.baseline = '';
    this.src = '';
    this.workspace = Blockly.inject(host, {
      toolbox: buildToolbox(),
      renderer: 'zelos',
      media: '/vendor/media/',
      theme: buildTheme(),
      grid: { spacing: 24, length: 3, colour: '#20242c', snap: true },
      zoom: { controls: true, wheel: true, startScale: 0.9, minScale: 0.4, maxScale: 2 },
      trashcan: true,
      move: { scrollbars: true, drag: true, wheel: true },
      sounds: false
    });
    const self = this;
    this.workspace.addChangeListener(function (ev) {
      if (self.suppress) return;
      if (ev.type === Blockly.Events.UI) return;
      if (self.pending) clearTimeout(self.pending);
      self.pending = setTimeout(function () { self.flush(); }, 350);
    });
    // 首屏给一点内容，避免空白
    if (!this.workspace.getAllBlocks().length) {
      const ws = this.workspace;
      self.suppress = true;
      try {
        const b = ws.newBlock('g_setup');
        b.initSiblingXY ? b.initSiblingXY() : b.initSvg();
        b.moveBy(40, 40);
        const l = ws.newBlock('g_loop');
        l.initSiblingXY ? l.initSiblingXY() : l.initSvg();
        l.moveBy(40, 200);
      } finally { self.suppress = false; }
    }
  }

  BlockEditor.prototype.flush = function () {
    this.pending = null;
    const code = this.generate();
    // 没有真正的编辑（只是加载 / 重排 / 视图变化）就不要回写代码，
    // 否则「看一眼积木」就会把源码的注释和排版冲掉
    if (code === this.baseline) return;
    this.baseline = code;
    if (this.opts.onCode) this.opts.onCode(code);
  };

  BlockEditor.prototype.generate = function () {
    const roots = this.workspace.getTopBlocks(true);
    const out = [];
    for (let i = 0; i < roots.length; i++) {
      const t = this.emitRoot(roots[i]);
      if (t) out.push(t);
    }
    return out.join('\n\n') + (out.length ? '\n' : '');
  };

  BlockEditor.prototype.emitRoot = function (b) {
    const t = b.type;
    if (t === 'g_setup') return 'setup() {\n' + this.emitBody(b, 'BODY', 1) + '}';
    if (t === 'g_loop') return 'loop() {\n' + this.emitBody(b, 'BODY', 1) + '}';
    if (t === 'g_func') {
      const name = (b.getFieldValue('NAME') || 'myFunc').trim();
      const params = (b.getFieldValue('PARAMS') || '').trim();
      const async = b.getFieldValue('ASYNC') === 'TRUE';
      return (async ? 'async ' : '') + name + '(' + params + ') {\n' + this.emitBody(b, 'BODY', 1) + '}';
    }
    if (t === 'g_scene') {
      const name = (b.getFieldValue('NAME') || 'scene1').trim();
      return 'scene "' + name.replace(/"/g, '\\"') + '" {\n' + this.emitBody(b, 'BODY', 1) + '}';
    }
    // 顶层散语句是连成一串的（多个 let / 注释 / 表达式语句），必须整条输出，
    // 只输出链头会把后面所有顶层声明弄丢。
    const out = [];
    let cur = b;
    while (cur) {
      const line = this.emitStmt(cur, 0);
      if (line) out.push(line);
      cur = cur.getNextBlock();
    }
    return out.join('\n');
  };

  BlockEditor.prototype.emitBody = function (b, input, depth) {
    const target = b.getInputTargetBlock(input);
    if (!target) return '';
    const ind = '    '.repeat(depth);
    let out = '';
    let cur = target;
    while (cur) {
      const line = this.emitStmt(cur, depth);
      if (line) out += ind + line + '\n';
      cur = cur.getNextBlock();
    }
    return out;
  };

  BlockEditor.prototype.field = function (b, name, def) {
    const v = b.getFieldValue(name);
    return (v === null || v === undefined) ? (def || '') : v;
  };

  // 读一个「值插槽」：插了积木就生成那个积木的代码，没插就用默认值
  BlockEditor.prototype.exprOf = function (b, name, def) {
    const t = b.getInputTargetBlock ? b.getInputTargetBlock(name) : null;
    if (!t) return (def === undefined ? '' : def);
    const code = this.emitExpr(t);
    return code === '' ? (def === undefined ? '' : def) : code;
  };

  BlockEditor.prototype.prec = function (b) {
    if (!b) return 99;
    switch (b.type) {
      case 'g_ternary': return 1;
      case 'g_bin': return PREC[b.getFieldValue('OP')] || 6;
      case 'g_awaitexpr': case 'g_wakeexpr': return 8;
      case 'g_unary': return String(b.getFieldValue('OP')).indexOf('post') === 0 ? 9 : 8;
      default: return 99;
    }
  };

  // 按优先级决定要不要补括号：子表达式比父表达式松，或同级出现在右侧（左结合），都要包
  BlockEditor.prototype.atom = function (b, minPrec, side) {
    if (!b) return '';
    const code = this.emitExpr(b);
    if (!code) return '';
    const p = this.prec(b);
    const need = p < minPrec || (side === 'right' && p === minPrec && p < 99);
    return need ? '(' + code + ')' : code;
  };

  BlockEditor.prototype.atomOf = function (b, name, minPrec, side, def) {
    const t = b.getInputTargetBlock ? b.getInputTargetBlock(name) : null;
    return this.atom(t, minPrec, side) || (def === undefined ? '' : def);
  };

  // 遍历「参数 / 数组元素 / 对象键值对」的语句链
  BlockEditor.prototype.itemsOf = function (b, name) {
    const out = [];
    let cur = b.getInputTargetBlock ? b.getInputTargetBlock(name) : null;
    while (cur) {
      if (cur.type === 'g_arg' || cur.type === 'g_item') {
        const t = cur.getInputTargetBlock ? cur.getInputTargetBlock('V') : null;
        out.push(this.atom(t, 0, 'left') || 'null');
      } else if (cur.type === 'g_pair') {
        const k = (cur.getFieldValue('K') || 'key').trim();
        const t = cur.getInputTargetBlock ? cur.getInputTargetBlock('V') : null;
        out.push(JSON.stringify(k) + ': ' + (this.atom(t, 0, 'left') || 'null'));
      }
      cur = cur.getNextBlock();
    }
    return out;
  };

  BlockEditor.prototype.emitExpr = function (b) {
    if (!b) return '';
    const f = this.field.bind(this, b);
    const A = (name, p, side, def) => this.atomOf(b, name, p, side, def);
    switch (b.type) {
      case 'g_expr': return f('CODE', '');
      case 'g_num': return f('V', '0');
      case 'g_str': return JSON.stringify(f('V', ''));
      case 'g_bool': return f('B', 'TRUE') === 'FALSE' ? 'false' : 'true';
      case 'g_null': return 'null';
      case 'g_ident': return f('NAME', 'x');
      case 'g_me': return 'me';
      case 'g_key': return 'key("' + f('KEY', 'space') + '")';
      case 'g_keypressed': return 'keyPressed("' + f('KEY', 'space') + '")';
      case 'g_collide': return 'collide(' + A('A', 0, 'left', 'me') + ', ' + A('B', 0, 'left', 'other') + ')';
      case 'g_random': return 'randomInt(' + A('MIN', 0, 'left', '0') + ', ' + A('MAX', 0, 'left', '10') + ')';
      case 'g_callon': {
        const a = f('ARGS', '').trim();
        return 'callOn(' + A('NODE', 0, 'left', 'me') + ', "' + f('FN', 'hit') + '"' +
          (a ? ', ' + a : '') + ')';
      }
      case 'g_field': return A('NODE', 9, 'left', 'me') + '.' + f('ATTR', 'x');
      case 'g_index': return A('OBJ', 9, 'left', 'arr') + '[' + A('IDX', 0, 'left', '0') + ']';
      case 'g_bin': {
        const op = f('OP', '+');
        const p = PREC[op] || 6;
        return A('A', p, 'left', '0') + ' ' + op + ' ' + A('B', p, 'right', '0');
      }
      case 'g_unary': {
        const op = f('OP', '-');
        if (String(op).indexOf('post') === 0) {
          return A('V', 9, 'left', 'x') + (op === 'post--' ? '--' : '++');
        }
        return op + A('V', 8, 'right', 'x');
      }
      case 'g_group': return '(' + A('V', 0, 'left', 'x') + ')';
      case 'g_ternary':
        return A('C', 2, 'left', 'true') + ' ? ' + A('A', 2, 'left', 'x') +
          ' : ' + A('B', 1, 'right', 'y');
      case 'g_awaitexpr': return 'await ' + A('V', 8, 'right', 'f()');
      case 'g_wakeexpr': return 'wake ' + A('V', 8, 'right', 'f()');
      case 'g_callv': return f('NAME', 'f') + '(' + this.itemsOf(b, 'ARGS').join(', ') + ')';
      case 'g_methodv':
        return A('NODE', 9, 'left', 'me') + '.' + f('FN', 'hit') + '(' +
          this.itemsOf(b, 'ARGS').join(', ') + ')';
      case 'g_array': return '[' + this.itemsOf(b, 'ITEMS').join(', ') + ']';
      case 'g_obj': return '{' + this.itemsOf(b, 'ITEMS').join(', ') + '}';
      default: {
        // 其它块当表达式用：能生成语句就去掉结尾分号
        const st = this.emitStmt(b, 0);
        return st ? st.replace(/;\s*$/, '') : '';
      }
    }
  };

  BlockEditor.prototype.emitStmt = function (b, depth) {
    const f = this.field.bind(this, b);
    const x = this.exprOf.bind(this, b);
    const ind = '    '.repeat(depth);
    switch (b.type) {
      case 'g_if':
        return 'if (' + x('COND', 'true') + ') {\n' + this.emitBody(b, 'BODY', depth + 1) + ind + '}';
      case 'g_ifelse': {
        const eh = b.getInputTargetBlock('ELSE');
        let s = 'if (' + x('COND', 'true') + ') {\n' + this.emitBody(b, 'BODY', depth + 1) + ind + '}';
        if (!eh) return s;
        // else 后面只有一条 if 时直接生成 else if，不必多包一层 { }
        if (!eh.getNextBlock() && (eh.type === 'g_if' || eh.type === 'g_ifelse')) {
          return s + ' else ' + this.emitStmt(eh, depth);
        }
        return s + ' else {\n' + this.emitBody(b, 'ELSE', depth + 1) + ind + '}';
      }
      case 'g_while':
        return 'while (' + x('COND', 'true') + ') {\n' + this.emitBody(b, 'BODY', depth + 1) + ind + '}';
      case 'g_for':
        return 'for (' + f('INIT') + '; ' + f('COND') + '; ' + f('STEP') + ') {\n' +
          this.emitBody(b, 'BODY', depth + 1) + ind + '}';
      case 'g_forin':
        return 'for (let ' + f('VAR', 'item') + ' in ' + f('ITER', 'list') + ') {\n' +
          this.emitBody(b, 'BODY', depth + 1) + ind + '}';
      case 'g_return': {
        const v = x('VALUE', null);
        return 'return' + (v === null || !v.trim() ? '' : ' ' + v.trim()) + ';';
      }
      case 'g_break': return 'break;';
      case 'g_continue': return 'continue;';
      case 'g_wait': return 'wait(' + f('SEC', '1') + ');';
      case 'g_wake': return 'wake ' + f('NAME') + '(' + f('ARGS').trim() + ');';
      case 'g_await': return 'await ' + f('NAME') + '(' + f('ARGS').trim() + ');';
      case 'g_call': return f('NAME') + '(' + f('ARGS').trim() + ');';
      case 'g_callstmt':
        return f('NAME', 'f') + '(' + this.itemsOf(b, 'ARGS').join(', ') + ');';
      case 'g_let': {
        const v = x('VALUE', null);
        return f('KIND', 'let') + ' ' + f('NAME', 'value') +
          (v === null ? '' : ' = ' + (v.trim() || 'null')) + ';';
      }
      case 'g_assign':
        return f('TARGET') + ' ' + f('OP', '=') + ' ' + (x('VALUE', 'null').trim() || 'null') + ';';
      case 'g_incdec':
        return f('TARGET', 'i') + (f('OP', 'post++') === 'post--' ? '--' : '++') + ';';
      case 'g_exprstmt': return (x('VALUE', '').trim() || 'null') + ';';
      case 'g_comment': return f('TEXT', '//');
      case 'g_block': return '{\n' + this.emitBody(b, 'BODY', depth + 1) + ind + '}';
      case 'g_raw': return f('CODE');
      case 'g_setup': case 'g_loop': case 'g_func': case 'g_scene':
        return '';   // 嵌套定义不合法，直接忽略
      default:
        return '';
    }
  };

  /* ---------------- 源码 → 积木 ---------------- */
  BlockEditor.prototype.load = function (ast, src) {
    if (ast && !ast.__fixed && src) {
      fixOffsets(ast, byteMap(src));
      ast.__fixed = true;
    }
    this.src = src || '';
    const ws = this.workspace;
    this.suppress = true;
    try {
      ws.clear();
      const state = this.buildState(ast);
      if (state && state.blocks.blocks.length) {
        Blockly.serialization.workspaces.load(state, ws);
      }
      this.layout();
    } finally {
      this.suppress = false;
      if (this.pending) { clearTimeout(this.pending); this.pending = null; }
      // 记下「刚加载完的样子」，后面用它判断用户是否真的动过积木
      this.baseline = this.generate();
    }
  };

  // 顶层块的竖向排布：按创建顺序（= 源码顺序）一行行往下放
  BlockEditor.prototype.layout = function () {
    try { if (Blockly.svgResize) Blockly.svgResize(this.workspace); } catch (e) {}
    const tops = this.workspace.getTopBlocks(false);
    let y = 30;
    for (let i = 0; i < tops.length; i++) {
      const b = tops[i];
      const p = b.getRelativeToSurfaceXY();
      b.moveBy(30 - p.x, y - p.y);
      let h = 100;
      try { h = b.getHeightWidth().height; } catch (e) {}
      y += Math.max(60, h) + 40;
    }
    try { this.workspace.scroll(0, 0); } catch (e) {}
  };

  /* AST → Blockly 序列化状态。
     走官方 serialization 而不是手工 newBlock + connect：手工连出来的块模型是对的，
     但 SVG 不会按新结构重算尺寸（父块仍是一行高），必须走官方的加载路径才会正常渲染。 */
  BlockEditor.prototype.buildState = function (ast) {
    if (!ast || !ast.kids) {
      const blocks = [];
      if (ast === null) {
        blocks.push({ type: 'g_raw', fields: { CODE: '// 代码有语法错误，修好后点“从代码刷新”' } });
      }
      return { blocks: { languageVersion: 0, blocks: blocks } };
    }
    const states = this.statementsToStates(ast.kids, 0, this.src.length, false);
    const blocks = [];
    let run = [];
    for (let i = 0; i < states.length; i++) {
      const st = states[i];
      if (st.__top) {
        if (run.length) { blocks.push(this.linkAll(run)); run = []; }
        delete st.__top;
        blocks.push(st);
      } else run.push(st);
    }
    if (run.length) blocks.push(this.linkAll(run));
    return { blocks: { languageVersion: 0, blocks: blocks } };
  };

  // 把一批块状态串成一条语句链，返回链头
  BlockEditor.prototype.linkAll = function (list) {
    let head = null, prev = null;
    for (let i = 0; i < list.length; i++) {
      const st = list[i];
      if (!st) continue;
      if (!head) head = st; else prev.next = { block: st };
      prev = st;
    }
    return head;
  };

  // 取 AST 节点对应的源码片段（偏移已在 load 里换算成 UTF-16）
  BlockEditor.prototype.text = function (node) {
    if (!node) return '';
    return this.src.slice(node.s, node.e);
  };

  /* 把一段源码里的注释抽成 g_comment 块。
     只认「整行都是注释」和 /* … *\/ 块注释，不会把字符串里的 // 当注释。 */
  BlockEditor.prototype.commentsBetween = function (from, to) {
    const out = [];
    if (to <= from) return out;
    const seg = this.src.slice(from, to);
    let i = 0;
    while (i < seg.length) {
      let end = seg.indexOf('\n', i);
      if (end < 0) end = seg.length;
      const line = seg.slice(i, end);
      const lead = line.length - line.replace(/^[ \t]*/, '').length;
      const trim = line.slice(lead);
      if (trim.indexOf('//') === 0) {
        out.push({ type: 'g_comment', fields: { TEXT: trim } });
      } else if (trim.indexOf('/*') === 0) {
        let j = seg.indexOf('*/', i + lead);
        j = j < 0 ? Math.min(end, seg.length) : j + 2;
        out.push({ type: 'g_comment', fields: { TEXT: seg.slice(i + lead, j).trim() } });
        i = j + 1;
        continue;
      }
      i = end + 1;
    }
    return out;
  };

  // 语句同一行末尾的 // 注释（跳过字符串里的 //）
  BlockEditor.prototype.lineCommentAfter = function (n) {
    if (!n || typeof n.e !== 'number') return [];
    let end = this.src.indexOf('\n', n.e);
    if (end < 0) end = this.src.length;
    const tail = this.src.slice(n.e, end);
    const idx = tail.indexOf('//');
    if (idx < 0) return [];
    let quotes = 0;
    for (let i = 0; i < idx; i++) {
      if (tail[i] === '"' && (i === 0 || tail[i - 1] !== '\\')) quotes++;
    }
    if (quotes % 2 === 1) return [];
    return [{ type: 'g_comment', fields: { TEXT: tail.slice(idx).trim() } }];
  };

  /* 语句节点序列 → 块状态数组（顺带插入注释块）。
     defAsRaw=true 用于函数体/场景体：内嵌定义不能接进语句链，用原文块保住代码。 */
  BlockEditor.prototype.statementsToStates = function (list, from, to, defAsRaw) {
    const out = [];
    let cursor = Math.max(0, from);
    for (let i = 0; i < list.length; i++) {
      const n = list[i];
      if (!n) continue;
      const cs = this.commentsBetween(cursor, n.s);
      for (let j = 0; j < cs.length; j++) out.push(cs[j]);
      let st;
      if ((n.k === 'Func' || n.k === 'Scene') && defAsRaw) {
        st = { type: 'g_raw', fields: { CODE: this.src.slice(n.s, n.e).trim() } };
      } else {
        st = this.stmtState(n);
      }
      if (st) out.push(st);
      const tail = this.lineCommentAfter(n);
      for (let j = 0; j < tail.length; j++) out.push(tail[j]);
      cursor = stmtSpan(this.src, n)[1];
      if (tail.length) {
        // 行尾注释已经变成块了，游标要跳过整行，否则末尾的注释扫描会再收一次
        let le = this.src.indexOf('\n', n.e);
        if (le < 0) le = this.src.length;
        cursor = Math.max(cursor, Math.min(le + 1, this.src.length));
      }
    }
    const cs = this.commentsBetween(cursor, to);
    for (let j = 0; j < cs.length; j++) out.push(cs[j]);
    return out;
  };

  // 把一段表达式放进「值插槽」（生成真正的积木，而不是影子文本）
  BlockEditor.prototype.slot = function (st, name, node, defText) {
    st.inputs = st.inputs || {};
    const e = node ? this.exprState(node) : null;
    st.inputs[name] = { block: e || { type: 'g_expr', fields: { CODE: defText || '' } } };
    return st;
  };

  BlockEditor.prototype.withBody = function (st, name, blockNode) {
    const body = this.bodyState(blockNode);
    if (body) { st.inputs = st.inputs || {}; st.inputs[name] = { block: body }; }
    return st;
  };

  /* 语句体既可能是 { … } 块，也可能是「不带大括号的单条语句」或 else if。
     以前只认 Block，导致 physics / snake 里大量代码被当成表达式拆错。 */
  BlockEditor.prototype.bodyState = function (node) {
    if (!node) return null;
    if (node.k === 'Block') {
      return this.linkAll(this.statementsToStates(node.kids || [], node.s, node.e, true));
    }
    return this.stmtState(node);
  };

  BlockEditor.prototype.defState = function (f) {
    if (f.k === 'Scene') {
      const st = { type: 'g_scene', fields: { NAME: f.v || 'scene1' } };
      const chain = this.linkAll(this.statementsToStates(f.kids || [], f.s, f.e, true));
      if (chain) { st.inputs = { BODY: { block: chain } }; }
      return st;
    }
    const isSetup = f.v === 'setup';
    const isLoop = f.v === 'loop';
    const st = isSetup || isLoop
      ? { type: isSetup ? 'g_setup' : 'g_loop' }
      : { type: 'g_func', fields: { NAME: f.v, PARAMS: (f.names || []).join(', '),
          ASYNC: f.f ? 'TRUE' : 'FALSE' } };
    return this.withBody(st, 'BODY', f.kids && f.kids[0]);
  };

  // 表达式序列 → 语句链（参数 / 数组元素 / 对象键值对）
  BlockEditor.prototype.seqState = function (nodes, kind, keys) {
    let head = null, prev = null;
    for (let i = 0; i < nodes.length; i++) {
      const n = nodes[i];
      const st = { type: kind, fields: {} };
      if (kind === 'g_pair') st.fields.K = (keys && keys[i]) || 'key';
      st.inputs = { V: { block: this.exprState(n) } };
      if (!head) head = st; else prev.next = { block: st };
      prev = st;
    }
    return head;
  };

  BlockEditor.prototype.withSeq = function (st, name, nodes, kind, keys) {
    const seq = this.seqState(nodes || [], kind, keys);
    if (seq) { st.inputs = st.inputs || {}; st.inputs[name] = { block: seq }; }
    return st;
  };

  // AST 表达式 → 积木状态（递归）；不认识的写法退回「值 <原文>」，绝不丢代码
  BlockEditor.prototype.exprState = function (n) {
    if (!n) return { type: 'g_expr', fields: { CODE: '' } };
    const T = this.text(n);
    const raw = function () { return { type: 'g_expr', fields: { CODE: T } }; };
    const kids = n.kids || [];
    const E = this.exprState.bind(this);
    switch (n.k) {
      case 'Num': return { type: 'g_num', fields: { V: T } };
      case 'Str': return { type: 'g_str', fields: { V: n.v === undefined ? '' : n.v } };
      case 'Bool': return { type: 'g_bool', fields: { B: n.nval ? 'TRUE' : 'FALSE' } };
      case 'Null': return { type: 'g_null' };
      case 'Ident': return n.v === 'me' ? { type: 'g_me' } :
        { type: 'g_ident', fields: { NAME: n.v || T } };
      case 'BINOP': {
        if (!PREC[n.v]) return raw();
        const st = { type: 'g_bin', fields: { OP: n.v } };
        st.inputs = { A: { block: E(kids[0]) }, B: { block: E(kids[1]) } };
        return st;
      }
      case 'Unary': {
        const allowed = { '-': 1, '+': 1, '!': 1, 'post++': 1, 'post--': 1 };
        if (!allowed[n.v]) return raw();
        return { type: 'g_unary', fields: { OP: n.v },
          inputs: { V: { block: E(kids[0]) } } };
      }
      case 'Ternary': return { type: 'g_ternary', fields: {},
        inputs: { C: { block: E(kids[0]) }, A: { block: E(kids[1]) }, B: { block: E(kids[2]) } } };
      case 'Index': return { type: 'g_index', fields: {},
        inputs: { OBJ: { block: E(kids[0]) }, IDX: { block: E(kids[1]) } } };
      case 'Field': return { type: 'g_field', fields: { ATTR: n.v || 'x' },
        inputs: { NODE: { block: E(kids[0]) } } };
      case 'Await': return { type: 'g_awaitexpr', fields: {},
        inputs: { V: { block: E(kids[0]) } } };
      case 'Wake': return { type: 'g_wakeexpr', fields: {},
        inputs: { V: { block: E(kids[0]) } } };
      case 'Array': return this.withSeq({ type: 'g_array', fields: {} }, 'ITEMS', kids, 'g_item');
      case 'Obj': return this.withSeq({ type: 'g_obj', fields: {} }, 'ITEMS', kids, 'g_pair', n.names);
      case 'Method': return this.withSeq({ type: 'g_methodv', fields: { FN: n.v || 'f' },
        inputs: { NODE: { block: E(kids[0]) } } }, 'ARGS', kids.slice(1), 'g_arg');
      case 'Call': {
        const callee = kids[0];
        const args = kids.slice(1);
        const nm = callee && callee.k === 'Ident' ? callee.v : null;
        // 几个高频内置函数映射成专用积木，看起来更接近自然语言
        if (nm === 'key' && args.length === 1 && args[0].k === 'Str' && KEY_OPTS.some(o => o[1] === args[0].v)) {
          return { type: 'g_key', fields: { KEY: args[0].v } };
        }
        if (nm === 'keyPressed' && args.length === 1 && args[0].k === 'Str' && KEY_OPTS.some(o => o[1] === args[0].v)) {
          return { type: 'g_keypressed', fields: { KEY: args[0].v } };
        }
        if (nm === 'randomInt' && args.length === 2) {
          return { type: 'g_random', fields: {},
            inputs: { MIN: { block: E(args[0]) }, MAX: { block: E(args[1]) } } };
        }
        if (nm === 'collide' && args.length === 2) {
          return { type: 'g_collide', fields: {},
            inputs: { A: { block: E(args[0]) }, B: { block: E(args[1]) } } };
        }
        if (nm === 'callOn' && args.length >= 2 && args[1].k === 'Str') {
          return { type: 'g_callon', fields: {
            FN: args[1].v, ARGS: args.slice(2).map(this.text, this).join(', ') },
            inputs: { NODE: { block: E(args[0]) } } };
        }
        const name = nm || (callee ? this.text(callee) : 'f');
        return this.withSeq({ type: 'g_callv', fields: { NAME: name } }, 'ARGS', args, 'g_arg');
      }
      default: return raw();
    }
  };

  // 语句 AST → 积木状态
  BlockEditor.prototype.stmtState = function (n) {
    const T = this.text.bind(this);
    const kids = n.kids || [];
    const call = function (e) {
      if (!e) return { NAME: '', ARGS: '' };
      let nm;
      if (e.k === 'Method') nm = T(e.kids[0]) + '.' + e.v;
      else if (e.k === 'Call') nm = T(e.kids[0]);
      else nm = T(e);
      const args = (e.k === 'Call' || e.k === 'Method') ? e.kids.slice(1) : [];
      return { NAME: nm, ARGS: args.map(T).join(', ') };
    };
    switch (n.k) {
      case 'Func': case 'Scene': {
        const st = this.defState(n);
        st.__top = true;
        return st;
      }
      case 'Block': return this.withBody({ type: 'g_block', fields: {} }, 'BODY', n);
      case 'Let': {
        const st = { type: 'g_let', fields: { KIND: n.f ? 'const' : 'let', NAME: n.v || '' } };
        if (kids[0]) this.slot(st, 'VALUE', kids[0], 'null');
        return st;
      }
      case 'Assign': {
        const st = { type: 'g_assign', fields: {
          TARGET: T(kids[0]), OP: n.v || '=' } };
        return this.slot(st, 'VALUE', kids[1], 'null');
      }
      case 'If': {
        const hasElse = !!kids[2];
        const st = this.withBody(this.slot({ type: hasElse ? 'g_ifelse' : 'g_if', fields: {} },
          'COND', kids[0], 'true'), 'BODY', kids[1]);
        if (hasElse) this.withBody(st, 'ELSE', kids[2]);
        return st;
      }
      case 'While':
        return this.withBody(this.slot({ type: 'g_while', fields: {} }, 'COND', kids[0], 'true'),
          'BODY', kids[1]);
      case 'For': {
        // init 可能是 let / 赋值 / 空；以前错取成 kids[0].kids[0]，把 "let i = 0" 变成 "0"
        const st = { type: 'g_for', fields: {
          INIT: kids[0] ? T(kids[0]) : '',
          COND: kids[1] ? T(kids[1]) : '',
          STEP: kids[2] ? T(kids[2]) : '' } };
        return this.withBody(st, 'BODY', kids[3]);
      }
      case 'ForIn': return this.withBody({ type: 'g_forin', fields: {
        ITER: T(kids[0]), VAR: n.v || 'item' } }, 'BODY', kids[1]);
      case 'Return': {
        const st = { type: 'g_return', fields: {} };
        if (kids[0]) this.slot(st, 'VALUE', kids[0], '');
        return st;
      }
      case 'Break': return { type: 'g_break' };
      case 'Continue': return { type: 'g_continue' };
      case 'Wake': {
        const c = kids[0];
        if (c && c.k === 'Call') return { type: 'g_wake', fields: call(c) };
        return { type: 'g_wake', fields: { NAME: T(c), ARGS: '' } };
      }
      case 'ExprStmt': {
        const e = kids[0];
        if (!e) return null;
        if (e.k === 'Call' || e.k === 'Method') {
          // wait(秒) 用专用块；其余调用走「结构化参数」语句块
          if (e.k === 'Call' && e.kids[0] && e.kids[0].k === 'Ident' &&
              e.kids[0].v === 'wait' && e.kids[1]) {
            return { type: 'g_wait', fields: { SEC: T(e.kids[1]) } };
          }
          const nm = e.k === 'Method' ? T(e.kids[0]) + '.' + e.v : T(e.kids[0]);
          return this.withSeq({ type: 'g_callstmt', fields: { NAME: nm } },
            'ARGS', e.kids.slice(1), 'g_arg');
        }
        if (e.k === 'Await') {
          const c = e.kids[0];
          if (c && c.k === 'Call') return { type: 'g_await', fields: call(c) };
          return { type: 'g_await', fields: { NAME: T(c), ARGS: '' } };
        }
        if (e.k === 'Assign') return this.stmtState(e);
        if (e.k === 'Unary' && (e.v === 'post++' || e.v === 'post--')) {
          return { type: 'g_incdec', fields: { TARGET: T(e.kids[0]), OP: e.v } };
        }
        return this.slot({ type: 'g_exprstmt', fields: {} }, 'VALUE', e, T(e));
      }
      default: break;
    }
    // 兜底：这段语句积木表达不了，原样保留源码
    const span = stmtSpan(this.src, n);
    return { type: 'g_raw', fields: { CODE: this.src.slice(span[0], span[1]).trim() } };
  };

  /* ---------------- 工具箱 / 主题 ---------------- */
  // 给工具箱里的块预设一个影子（不插也会显示成灰色小积木，直接就能改）
  function withShadow(entry, input, text) {
    entry.inputs = entry.inputs || {};
    entry.inputs[input] = { shadow: { type: 'g_expr', fields: { CODE: text } } };
    return entry;
  }

  function callEntry(name, args, label) {
    return {
      kind: 'block', type: 'g_call',
      fields: { NAME: name, ARGS: args === undefined ? '' : args },
      tooltip: label || name
    };
  }

  function buildToolbox() {
    return {
      kind: 'categoryToolbox',
      contents: [
        {
          kind: 'category', name: '事件', colour: C.events, contents: [
            { kind: 'block', type: 'g_setup' },
            { kind: 'block', type: 'g_loop' },
            { kind: 'block', type: 'g_func' },
            { kind: 'block', type: 'g_scene' }
          ]
        },
        {
          kind: 'category', name: '流程', colour: C.flow, contents: [
            withShadow({ kind: 'block', type: 'g_if' }, 'COND', 'true'),
            withShadow({ kind: 'block', type: 'g_ifelse' }, 'COND', 'true'),
            withShadow({ kind: 'block', type: 'g_while' }, 'COND', 'true'),
            { kind: 'block', type: 'g_for' },
            { kind: 'block', type: 'g_forin' },
            withShadow({ kind: 'block', type: 'g_return' }, 'VALUE', ''),
            { kind: 'block', type: 'g_break' },
            { kind: 'block', type: 'g_continue' },
            { kind: 'block', type: 'g_wait' },
            { kind: 'block', type: 'g_wake' },
            { kind: 'block', type: 'g_await' },
            { kind: 'block', type: 'g_block' },
            { kind: 'block', type: 'g_exprstmt' },
            { kind: 'block', type: 'g_incdec' },
            { kind: 'block', type: 'g_comment' }
          ]
        },
        {
          kind: 'category', name: '取值', colour: C.op, contents: [
            { kind: 'block', type: 'g_num', fields: { V: '10' } },
            { kind: 'block', type: 'g_str', fields: { V: '你好' } },
            { kind: 'block', type: 'g_bool' },
            { kind: 'block', type: 'g_null' },
            { kind: 'block', type: 'g_ident' },
            { kind: 'block', type: 'g_me' },
            withShadow({ kind: 'block', type: 'g_bin' }, 'A', '1'),
            withShadow({ kind: 'block', type: 'g_unary' }, 'V', 'x'),
            withShadow({ kind: 'block', type: 'g_ternary' }, 'C', 'true'),
            withShadow({ kind: 'block', type: 'g_group' }, 'V', 'x'),
            { kind: 'block', type: 'g_expr' }
          ]
        },
        {
          kind: 'category', name: '运算', colour: C.op, contents: [
            { kind: 'block', type: 'g_key' },
            { kind: 'block', type: 'g_keypressed' },
            withShadow({ kind: 'block', type: 'g_field' }, 'NODE', 'me'),
            withShadow({ kind: 'block', type: 'g_index' }, 'OBJ', 'arr'),
            withShadow({ kind: 'block', type: 'g_collide' }, 'A', 'me'),
            withShadow({ kind: 'block', type: 'g_callon' }, 'NODE', 'me'),
            withShadow({ kind: 'block', type: 'g_random' }, 'MIN', '0')
          ]
        },
        {
          kind: 'category', name: '容器', colour: C.data, contents: [
            { kind: 'block', type: 'g_array' },
            { kind: 'block', type: 'g_obj' },
            { kind: 'block', type: 'g_item' },
            { kind: 'block', type: 'g_arg' },
            { kind: 'block', type: 'g_pair' },
            { kind: 'block', type: 'g_callv' },
            { kind: 'block', type: 'g_methodv' },
            { kind: 'block', type: 'g_awaitexpr' },
            { kind: 'block', type: 'g_wakeexpr' }
          ]
        },
        {
          kind: 'category', name: '角色', colour: C.action, contents: [
            callEntry('automove', 'me, 280', '方向键控制角色移动'),
            callEntry('setMoveKeys', '"j", "l", "i", "k"', '改自动移动的键'),
            { kind: 'block', type: 'g_assign', fields: { TARGET: 'me.x', VALUE: 'me.x + 4' } },
            callEntry('findActor', '"coin"'),
            callEntry('onCollision', 'me, other, onHit'),
            callEntry('autoCamera', 'me, 0.1'),
            callEntry('shake', '6, 0.3')
          ]
        },
        {
          kind: 'category', name: '绘制', colour: C.draw, contents: [
            callEntry('clear', '24, 26, 36'),
            callEntry('fillRect', '100, 100, 120, 60, 90, 160, 240'),
            callEntry('fillCircle', '300, 200, 40, 255, 180, 60'),
            callEntry('uiText', '"文字", 20, 20, 20, 255, 255, 255'),
            callEntry('text', '"文字", 100, 200, 24, 255, 255, 255'),
            callEntry('image', '"hero.png", 200, 200'),
            callEntry('particles', '300, 300, 12, 255, 220, 80')
          ]
        },
        {
          kind: 'category', name: '数据', colour: C.data, contents: [
            withShadow({ kind: 'block', type: 'g_let' }, 'VALUE', '0'),
            withShadow({ kind: 'block', type: 'g_assign' }, 'VALUE', '0'),
            callEntry('setShared', '"hits", 0', '跨脚本共享数据'),
            callEntry('getShared', '"hits", 0'),
            callEntry('save', '"key", value'),
            callEntry('load', '"key", 0')
          ]
        },
        {
          kind: 'category', name: '声音', colour: C.sound, contents: [
            callEntry('sound', '"coin.wav"'),
            callEntry('music', '"bgm.wav", 0.6'),
            callEntry('stopMusic', '')
          ]
        },
        {
          kind: 'category', name: '系统', colour: C.system, contents: [
            callEntry('createWindow', '960, 600, "我的游戏"'),
            callEntry('setBackground', '"bg.png"'),
            callEntry('bgMode', '"repeat", 0.6'),
            callEntry('setFPS', '60'),
            callEntry('goScene', '"level1"'),
            callEntry('quit', ''),
            { kind: 'block', type: 'g_call', fields: { NAME: 'print', ARGS: '"调试信息"' } }
          ]
        },
        {
          kind: 'category', name: '其它', colour: C.raw, contents: [
            { kind: 'block', type: 'g_raw' },
            { kind: 'block', type: 'g_callstmt' },
            { kind: 'block', type: 'g_call', fields: { NAME: 'myFunc', ARGS: '' } }
          ]
        }
      ]
    };
  }

  function buildTheme() {
    if (!Blockly.Theme || !Blockly.Theme.defineTheme) return undefined;
    return Blockly.Theme.defineTheme('ggs', {
      name: 'ggs',
      base: Blockly.Themes.Zelos || Blockly.Themes.Classic,
      componentStyles: {
        workspaceBackgroundColour: '#16181d',
        toolboxBackgroundColour: '#1b1e24',
        toolboxForegroundColour: '#9aa4b8',
        flyoutBackgroundColour: '#1e222a',
        flyoutForegroundColour: '#c9d2e3',
        flyoutOpacity: 1,
        scrollbarColour: '#3a4150',
        insertionMarkerColour: '#ffffff',
        insertionMarkerOpacity: 0.4,
        cursorColour: '#4f8cff'
      },
      fontStyle: { family: '"Segoe UI", "Microsoft YaHei", sans-serif', size: 11 }
    });
  }

  BlockEditor.prototype.resize = function () {
    if (Blockly.svgResize) Blockly.svgResize(this.workspace);
  };

  global.GGSBlockly = { create: function (host, opts) { return new BlockEditor(host, opts); }, C: C };
})(window);
