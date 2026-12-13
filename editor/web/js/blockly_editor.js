/* GoGame 积木编程（Blockly）

设计说明（重要）：
  - 语句结构用真正的 Blockly 块（C 形块、拖拽、缩进、复制粘贴、撤销都由 Blockly 负责）；
  - 表达式（条件、数值、参数）用块内的文本槽。这样任何 GoGameScript 代码都能
    无损转成积木再转回来，不会出现“积木表达不了这段代码”的情况；
  - 源码是唯一真相：代码改动 → 重建积木；积木改动 → 回写代码。
    两边通过“生成结果是否与当前代码相同”来避免死循环。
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
    raw: '#4a5160'
  };

  function style(type, colour, hat) {
    return {
      type: type,
      message0: '',
      colour: colour,
      tooltip: '',
      helpUrl: '',
      hat: hat || undefined
    };
  }

  /* ---------------- 积木定义 ---------------- */
  function define() {
    if (Blockly.Blocks.g_setup) return;

    const J = [];

    // 事件
    J.push({
      type: 'g_setup',
      message0: '当游戏开始 setup',
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.events, hat: 'cap', tooltip: '游戏启动时执行一次'
    });
    J.push({
      type: 'g_loop',
      message0: '每一帧 loop',
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.events, hat: 'cap', tooltip: '每一帧执行一次（默认 60 帧/秒）'
    });
    J.push({
      type: 'g_func',
      message0: '定义函数 %1 参数 (%2) %3',
      args0: [
        { type: 'field_input', name: 'NAME', text: 'myFunc' },
        { type: 'field_input', name: 'PARAMS', text: '' },
        { type: 'field_checkbox', name: 'ASYNC', checked: false }
      ],
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.events, tooltip: '勾选后面那个框表示 async（里面可以 wait）'
    });
    J.push({
      type: 'g_scene',
      message0: '场景 %1',
      args0: [{ type: 'field_input', name: 'NAME', text: 'level1' }],
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.events, hat: 'cap'
    });

    // 流程
    J.push({
      type: 'g_if',
      message0: '如果 %1',
      args0: [{ type: 'input_value', name: 'COND', check: 'Expr' }],
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_ifelse',
      message0: '如果 %1',
      args0: [{ type: 'input_value', name: 'COND', check: 'Expr' }],
      message1: '那么 %1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      message2: '否则 %1',
      args2: [{ type: 'input_statement', name: 'ELSE' }],
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_while',
      message0: '只要 %1 就一直重复',
      args0: [{ type: 'input_value', name: 'COND', check: 'Expr' }],
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_for',
      message0: '计数循环 初始化 %1 ; 条件 %2 ; 每轮 %3',
      args0: [
        { type: 'field_input', name: 'INIT', text: 'let i = 0' },
        { type: 'field_input', name: 'COND', text: 'i < 10' },
        { type: 'field_input', name: 'STEP', text: 'i++' }
      ],
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_forin',
      message0: '对 %1 里的每一项 %2',
      args0: [
        { type: 'field_input', name: 'ITER', text: 'list' },
        { type: 'field_input', name: 'VAR', text: 'item' }
      ],
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'BODY' }],
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_return',
      message0: '返回 %1',
      args0: [{ type: 'input_value', name: 'VALUE', check: 'Expr' }],
      colour: C.flow, previousStatement: null, tooltip: '留空表示不返回任何东西'
    });
    J.push({
      type: 'g_break',
      message0: '跳出循环',
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_continue',
      message0: '进入下一轮',
      colour: C.flow, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_wait',
      message0: '等待 %1 秒',
      args0: [{ type: 'field_input', name: 'SEC', text: '1' }],
      colour: C.flow, previousStatement: null, nextStatement: null,
      tooltip: '等价于 wait(秒)；只能在 async 函数里用'
    });
    J.push({
      type: 'g_wake',
      message0: '并行运行 %1 ( %2 )',
      args0: [
        { type: 'field_input', name: 'NAME', text: 'spawn' },
        { type: 'field_input', name: 'ARGS', text: '' }
      ],
      colour: C.flow, previousStatement: null, nextStatement: null,
      tooltip: 'wake：不等待，直接继续往下走'
    });
    J.push({
      type: 'g_await',
      message0: '等待 %1 ( %2 ) 跑完',
      args0: [
        { type: 'field_input', name: 'NAME', text: 'loadLevel' },
        { type: 'field_input', name: 'ARGS', text: '' }
      ],
      colour: C.flow, previousStatement: null, nextStatement: null
    });

    // 动作 / 常用函数
    J.push({
      type: 'g_call',
      message0: '%1 ( %2 )',
      args0: [
        { type: 'field_input', name: 'NAME', text: 'print' },
        { type: 'field_input', name: 'ARGS', text: '"你好"' }
      ],
      colour: C.action, previousStatement: null, nextStatement: null,
      tooltip: '调用任意函数：上面写函数名，括号里写参数'
    });

    // 变量
    J.push({
      type: 'g_let',
      message0: '新建 %1 %2 = %3',
      args0: [
        { type: 'field_dropdown', name: 'KIND', options: [['变量', 'let'], ['常量', 'const']] },
        { type: 'field_input', name: 'NAME', text: 'value' },
        { type: 'input_value', name: 'VALUE', check: 'Expr' }
      ],
      colour: C.data, previousStatement: null, nextStatement: null
    });
    J.push({
      type: 'g_assign',
      message0: '设置 %1 = %2',
      args0: [
        { type: 'field_input', name: 'TARGET', text: 'hero.x' },
        { type: 'input_value', name: 'VALUE', check: 'Expr' }
      ],
      colour: C.data, previousStatement: null, nextStatement: null
    });

    // 原始代码（兜底：积木表达不了的语句原样保留）
    J.push({
      type: 'g_raw',
      message0: '原始代码 %1',
      args0: [{ type: 'field_input', name: 'CODE', text: '// ...' }],
      colour: C.raw, previousStatement: null, nextStatement: null,
      tooltip: '这段代码积木看不懂，原样保留；在代码视图里编辑更方便'
    });


    // ---- 取值积木（能拖进「如果」「设置」的空槽里）----
    J.push({
      type: 'g_expr',
      message0: '值 %1',
      args0: [{ type: 'field_input', name: 'CODE', text: 'true' }],
      output: 'Expr',
      colour: C.op,
      tooltip: '直接写一段表达式。代码刷新后没有被积木覆盖的判断都变成这个块，双击就能改。'
    });
    J.push({
      type: 'g_key',
      message0: '按住 %1',
      args0: [{ type: 'field_dropdown', name: 'KEY', options: [['left','left'],['right','right'],['up','up'],['down','down'],['space','space'],['enter','enter'],['escape','escape'],['shift','shift'],['ctrl','ctrl'],['alt','alt'],['a','a'],['d','d'],['w','w'],['s','s'],['j','j'],['k','k'],['l','l'],['i','i']] }],
      output: 'Expr', colour: C.op,
      tooltip: 'key(键)：这个键是不是一直按着'
    });
    J.push({
      type: 'g_keypressed',
      message0: '刚按下 %1',
      args0: [{ type: 'field_dropdown', name: 'KEY', options: [['left','left'],['right','right'],['up','up'],['down','down'],['space','space'],['enter','enter'],['escape','escape'],['shift','shift'],['ctrl','ctrl'],['alt','alt'],['a','a'],['d','d'],['w','w'],['s','s'],['j','j'],['k','k'],['l','l'],['i','i']] }],
      output: 'Expr', colour: C.op,
      tooltip: 'keyPressed(键)：只在按下的那一帧为真'
    });
    J.push({
      type: 'g_me',
      message0: '我的节点 me',
      output: 'Expr', colour: C.op,
      tooltip: '脚本绑定的那个节点'
    });
    J.push({
      type: 'g_collide',
      message0: '%1 和 %2 相碰',
      args0: [
        { type: 'input_value', name: 'A', check: 'Expr' },
        { type: 'input_value', name: 'B', check: 'Expr' }
      ],
      output: 'Expr', colour: C.op,
      tooltip: 'collide(a, b)：两个节点的碰撞箱是否重叠'
    });
    J.push({
      type: 'g_callon',
      message0: '让 %1 执行 %2 参数 %3',
      args0: [
        { type: 'input_value', name: 'NODE', check: 'Expr' },
        { type: 'field_input', name: 'FN', text: 'hit' },
        { type: 'field_input', name: 'ARGS', text: '6' }
      ],
      output: 'Expr', colour: C.op,
      tooltip: 'callOn(节点, 函数, 参数)：在别的节点脚本里调函数并取回返回值'
    });
    J.push({
      type: 'g_field',
      message0: '%1 的 %2',
      args0: [
        { type: 'input_value', name: 'NODE', check: 'Expr' },
        { type: 'field_dropdown', name: 'ATTR', options: [
          ['x', 'x'], ['y', 'y'], ['角度', 'angle'], ['透明度', 'alpha'], ['缩放', 'scale'],
          ['宽', 'w'], ['高', 'h'], ['速度x', 'vx'], ['速度y', 'vy'], ['可见', 'visible'],
          ['名字', 'name']
        ] }
      ],
      output: 'Expr', colour: C.op,
      tooltip: '读某个节点的属性，比如 me 的 x'
    });
    J.push({
      type: 'g_num',
      message0: '数字 %1',
      args0: [{ type: 'field_input', name: 'V', text: '0' }],
      output: 'Expr', colour: C.op
    });
    J.push({
      type: 'g_random',
      message0: '随机整数 %1 到 %2',
      args0: [
        { type: 'input_value', name: 'MIN', check: 'Expr' },
        { type: 'input_value', name: 'MAX', check: 'Expr' }
      ],
      output: 'Expr', colour: C.op,
      tooltip: 'randomInt(最小, 最大)，含两端'
    });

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
    // 否则“看一眼积木”就会把源码的注释和排版冲掉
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
      return 'scene ' + name + ' {\n' + this.emitBody(b, 'BODY', 1) + '}';
    }
    // 顶层散块：当作一条语句
    const one = this.emitStmt(b, 0);
    return one;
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

  BlockEditor.prototype.emitExpr = function (b) {
    if (!b) return '';
    const f = this.field.bind(this, b);
    const E = this.exprOf.bind(this, b);
    switch (b.type) {
      case 'g_expr': return f('CODE', '');
      case 'g_key': return 'key("' + f('KEY', 'space') + '")';
      case 'g_keypressed': return 'keyPressed("' + f('KEY', 'space') + '")';
      case 'g_me': return 'me';
      case 'g_num': return f('V', '0');
      case 'g_field': return E('NODE', 'me') + '.' + f('ATTR', 'x');
      case 'g_collide': return 'collide(' + E('A', 'me') + ', ' + E('B', 'other') + ')';
      case 'g_random': return 'randomInt(' + E('MIN', '0') + ', ' + E('MAX', '10') + ')';
      case 'g_callon': {
        const a = f('ARGS', '').trim();
        return 'callOn(' + E('NODE', 'me') + ', "' + f('FN', 'hit') + '"' + (a ? ', ' + a : '') + ')';
      }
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
    switch (b.type) {
      case 'g_if':
        return 'if (' + x('COND', 'true') + ') {\n' + this.emitBody(b, 'BODY', depth + 1) + '    '.repeat(depth) + '}';
      case 'g_ifelse': {
        const hasElse = !!b.getInputTargetBlock('ELSE');
        let s = 'if (' + x('COND', 'true') + ') {\n' + this.emitBody(b, 'BODY', depth + 1) + '    '.repeat(depth) + '}';
        if (hasElse) s += ' else {\n' + this.emitBody(b, 'ELSE', depth + 1) + '    '.repeat(depth) + '}';
        return s;
      }
      case 'g_while':
        return 'while (' + x('COND', 'true') + ') {\n' + this.emitBody(b, 'BODY', depth + 1) + '    '.repeat(depth) + '}';
      case 'g_for':
        return 'for (' + f('INIT') + '; ' + f('COND') + '; ' + f('STEP') + ') {\n' +
          this.emitBody(b, 'BODY', depth + 1) + '    '.repeat(depth) + '}';
      case 'g_forin':
        return 'for (let ' + f('VAR') + ' in ' + f('ITER') + ') {\n' +
          this.emitBody(b, 'BODY', depth + 1) + '    '.repeat(depth) + '}';
      case 'g_return': {
        const v = x('VALUE', '').trim();
        return 'return' + (v ? ' ' + v : '') + ';';
      }
      case 'g_break': return 'break;';
      case 'g_continue': return 'continue;';
      case 'g_wait': return 'wait(' + f('SEC') + ');';
      case 'g_wake': {
        const a = f('ARGS').trim();
        return 'wake ' + f('NAME') + '(' + a + ');';
      }
      case 'g_await': {
        const a = f('ARGS').trim();
        return 'await ' + f('NAME') + '(' + a + ');';
      }
      case 'g_call': {
        const a = f('ARGS').trim();
        return f('NAME') + '(' + a + ');';
      }
      case 'g_let': {
        const kind = f('KIND') || 'let';
        return kind + ' ' + f('NAME') + ' = ' + (x('VALUE', 'null').trim() || 'null') + ';';
      }
      case 'g_assign':
        return f('TARGET') + ' = ' + (x('VALUE', 'null').trim() || 'null') + ';';
      case 'g_raw':
        return f('CODE');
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
      // 记下“刚加载完的样子”，后面用它判断用户是否真的动过积木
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
    const blocks = [];
    let chainHead = null, chainPrev = null;
    for (let i = 0; i < ast.kids.length; i++) {
      const f = ast.kids[i];
      if (f.k === 'Func' || f.k === 'Scene') { blocks.push(this.defState(f)); continue; }
      const st = this.stmtState(f);
      if (!st) continue;
      if (!chainHead) { chainHead = st; blocks.push(st); }
      else chainPrev.next = { block: st };   // 顶层散语句按源码顺序连成一串
      chainPrev = st;
    }
    return { blocks: { languageVersion: 0, blocks: blocks } };
  };

  // 把一段源码文本放进「值插槽」的 shadow 里（显示成一个灰色小积木，双击就能改）
  BlockEditor.prototype.slot = function (st, name, text) {
    st.inputs = st.inputs || {};
    st.inputs[name] = { shadow: { type: 'g_expr', fields: { CODE: text } } };
    return st;
  };

  BlockEditor.prototype.withBody = function (st, name, blockNode) {
    const body = this.bodyState(blockNode);
    if (body) { st.inputs = st.inputs || {}; st.inputs[name] = { block: body }; }
    return st;
  };

  BlockEditor.prototype.bodyState = function (blockNode) {
    if (!blockNode || !blockNode.kids) return null;
    let head = null, prev = null;
    for (let i = 0; i < blockNode.kids.length; i++) {
      const st = this.stmtState(blockNode.kids[i]);
      if (!st) continue;
      if (!head) head = st; else prev.next = { block: st };
      prev = st;
    }
    return head;
  };

  BlockEditor.prototype.defState = function (f) {
    const body = f.kids && f.kids[0];
    if (f.k === 'Scene') {
      return this.withBody({ type: 'g_scene', fields: { NAME: f.v } }, 'BODY', body);
    }
    const isSetup = f.v === 'setup';
    const isLoop = f.v === 'loop';
    if (isSetup || isLoop) {
      return this.withBody({ type: isSetup ? 'g_setup' : 'g_loop' }, 'BODY', body);
    }
    return this.withBody({
      type: 'g_func',
      fields: { NAME: f.v, PARAMS: (f.names || []).join(', '), ASYNC: !!f.f }
    }, 'BODY', body);
  };

  // 取 AST 节点对应的源码片段（偏移已在 load 里换算成 UTF-16）
  BlockEditor.prototype.text = function (node) {
    if (!node) return '';
    return this.src.slice(node.s, node.e);
  };

  BlockEditor.prototype.stmtState = function (n) {
    const T = this.text.bind(this);    const call = function (e) {
      const name = e.k === 'Method' ? T(e.kids[0]) + '.' + e.v : T(e.kids[0]);
      return { NAME: name, ARGS: e.kids.slice(1).map(T).join(', ') };
    };
    switch (n.k) {
      case 'Let': {
        const st = { type: 'g_let', fields: { KIND: n.f ? 'const' : 'let', NAME: n.v || '' } };
        return this.slot(st, 'VALUE', n.kids && n.kids[0] ? T(n.kids[0]) : 'null');
      }
      case 'Assign':
        return this.slot({ type: 'g_assign', fields: { TARGET: T(n.kids[0]) } },
          'VALUE', T(n.kids[1]));
      case 'If': {
        const hasElse = !!(n.kids[2] && n.kids[2].kids && n.kids[2].kids.length);
        const st = this.withBody(this.slot({ type: hasElse ? 'g_ifelse' : 'g_if' },
          'COND', T(n.kids[0])), 'BODY', n.kids[1]);
        if (hasElse) this.withBody(st, 'ELSE', n.kids[2]);
        return st;
      }
      case 'While':
        return this.withBody(this.slot({ type: 'g_while' }, 'COND', T(n.kids[0])), 'BODY', n.kids[1]);
      case 'For': {
        const init = n.kids[0] && n.kids[0].kids && n.kids[0].kids[0] ? n.kids[0].kids[0] : n.kids[0];
        return this.withBody({
          type: 'g_for',
          fields: { INIT: T(init), COND: T(n.kids[1]), STEP: T(n.kids[2]) }
        }, 'BODY', n.kids[3]);
      }
      case 'ForIn':
        return this.withBody({
          type: 'g_forin',
          fields: { ITER: T(n.kids[0]), VAR: n.v || 'item' }
        }, 'BODY', n.kids[1]);
      case 'Return':
        return this.slot({ type: 'g_return' }, 'VALUE', n.kids && n.kids[0] ? T(n.kids[0]) : '');
      case 'Break': return { type: 'g_break' };
      case 'Continue': return { type: 'g_continue' };
      case 'Wake': {
        const c = n.kids[0];
        if (c && c.k === 'Call') return { type: 'g_wake', fields: call(c) };
        return { type: 'g_wake', fields: { NAME: T(c), ARGS: '' } };
      }
      case 'ExprStmt': {
        const e = n.kids[0];
        if (!e) return null;
        if (e.k === 'Call' || e.k === 'Method') return { type: 'g_call', fields: call(e) };
        if (e.k === 'Await') {
          const c = e.kids[0];
          if (c && c.k === 'Call') return { type: 'g_await', fields: call(c) };
          return { type: 'g_await', fields: { NAME: T(c), ARGS: '' } };
        }
        if (e.k === 'Assign') return this.stmtState(e);
        break;
      }
      default:
        break;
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
            { kind: 'block', type: 'g_await' }
          ]
        },
        {
          kind: 'category', name: '取值', colour: C.op, contents: [
            { kind: 'block', type: 'g_key' },
            { kind: 'block', type: 'g_keypressed' },
            { kind: 'block', type: 'g_me' },
            withShadow({ kind: 'block', type: 'g_field' }, 'NODE', 'me'),
            withShadow({ kind: 'block', type: 'g_collide' }, 'A', 'me'),
            withShadow({ kind: 'block', type: 'g_callon' }, 'NODE', 'me'),
            withShadow({ kind: 'block', type: 'g_random' }, 'MIN', '0'),
            { kind: 'block', type: 'g_num' },
            { kind: 'block', type: 'g_expr' }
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
