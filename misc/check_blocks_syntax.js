/* 针对性语法往返：覆盖以前解析不了的写法，断言关键片段没有丢失/被改写 */
'use strict';
const fs = require('fs');
const path = require('path');
const cp = require('child_process');
const ROOT = path.resolve(__dirname, '..');
const PLAYER = path.join(ROOT, 'engine', 'bin', 'ggplayer.exe');

const B = require(path.join(ROOT, 'editor/web/vendor/blockly_compressed.js'));
B.Events.disable(); B.Theme = null;
B.Block.prototype.initSvg = function () {};
B.Block.prototype.moveBy = function () {};
B.Block.prototype.getRelativeToSurfaceXY = function () { return { x: 0, y: 0 }; };
B.Block.prototype.getHeightWidth = function () { return { width: 100, height: 60 }; };
let ERR = [];
function bb(ws, st) {
  const b = ws.newBlock(st.type);
  if (st.fields) for (const k in st.fields) {
    try { b.setFieldValue(String(st.fields[k]), k); }
    catch (e) { ERR.push(st.type + '.' + k + '=' + st.fields[k]); }
  }
  if (st.inputs) for (const n in st.inputs) {
    const c = bb(ws, st.inputs[n].block || st.inputs[n].shadow);
    const i = b.getInput(n);
    if (i && i.connection) {
      if (c.outputConnection) c.outputConnection.connect(i.connection);
      else if (c.previousConnection) c.previousConnection.connect(i.connection);
    }
  }
  if (st.next && st.next.block) {
    const nx = bb(ws, st.next.block);
    if (nx && b.nextConnection && nx.previousConnection) nx.previousConnection.connect(b.nextConnection);
  }
  return b;
}
B.serialization.workspaces.load = function (s, ws) { s.blocks.blocks.forEach(x => bb(ws, x)); };
B.inject = function () { return new B.Workspace(); };
global.window = global; global.Blockly = B;
require(path.join(ROOT, 'editor/web/js/blockly_editor.js'));

const SRC = [
  '// 顶部注释一',
  '// 顶部注释二',
  'const A = 3;',
  'let B = 4;',
  'let arr = [1, 2, 3];',
  'let obj = {"x": 1, y: 2};',
  'let s = "hi \\"there\\"";',
  'let noInit;',
  '',
  'setup() {',
  '    let x = 1;',
  '    x += 2;',
  '    x -= 1;',
  '    x *= 2;',
  '    arr[0] = 9;',
  '    let t = (A + B) * 2;',
  '    let u = A + B * 2;',
  '    let v = !(x > 2 && B < 9);',
  '    let w = x > 1 ? "yes" : "no";',
  '    if (x > 0) y = 1;',
  '    else if (x < 0) { y = 2; }',
  '    else { y = 3; }',
  '    while (x < 30) x++;',
  '    for (let i = 0; i < 3; i++) {',
  '        print("i=" + i);',
  '    }',
  '    for (let it in arr) { print(it); }',
  '    if (x) { { let z = 1; } }',
  '    print(s, obj.x, arr[1]);',
  '    wait(0.1);   // 行尾注释',
  '}',
  '',
  'async task() {',
  '    await sub();',
  '    wake sub();',
  '}',
  'sub() { return 1; }',
  ''
].join('\n');

const tmp = path.join(ROOT, 'build', '_syn_src.ggs');
const gen = path.join(ROOT, 'build', '_syn_gen.ggs');
fs.writeFileSync(tmp, SRC, 'utf8');
const ast = JSON.parse(cp.execFileSync(PLAYER, ['--ast', tmp], { encoding: 'buffer' }).toString('utf8').trim());
const ed = global.GGSBlockly.create(null, {});
ed.load(ast, SRC);
const code = ed.generate();
fs.writeFileSync(gen, code, 'utf8');
const chk = cp.spawnSync(PLAYER, ['--check', gen], { encoding: 'buffer' });
const out = ((chk.stdout || Buffer.alloc(0)).toString('utf8') + (chk.stderr || Buffer.alloc(0)).toString('utf8')).trim();

const expects = [
  ['顶部注释一', '独立注释行'],
  ['顶部注释二', '第二条独立注释'],
  ['const A = 3;', '顶层 const'],
  ['let B = 4;', '顶层 let'],
  ['let arr = [1, 2, 3];', '数组'],
  ['let obj = {"x": 1, "y": 2};', '对象'],
  ['let s = "hi \\"there\\"";', '字符串转义'],
  ['let noInit;', '无初值声明'],
  ['async task()', 'async 函数标记'],
  ['x += 2;', '复合赋值 +='],
  ['x -= 1;', '复合赋值 -='],
  ['x *= 2;', '复合赋值 *='],
  ['arr[0] = 9;', '下标赋值'],
  ['(A + B) * 2', '括号优先级'],
  ['A + B * 2', '不加多余括号'],
  ['!(x > 2 && B < 9)', '一元取反补括号'],
  ['x > 1 ? "yes" : "no"', '三元'],
  ['else if (x < 0)', 'else if 链'],
  ['for (let i = 0; i < 3; i++)', 'for 的 let init'],
  ['for (let it in arr)', 'for-in'],
  ['x++;', '后置自增'],
  ['行尾注释', '行尾注释'],
  ['await sub();', 'await 语句'],
  ['wake sub();', 'wake 语句']
];
let bad = 0;
for (const [needle, why] of expects) {
  const ok = code.indexOf(needle) >= 0;
  console.log((ok ? 'OK   ' : 'MISS ') + why + '  «' + needle + '»');
  if (!ok) bad++;
}
const dupComment = (code.match(/行尾注释/g) || []).length;
console.log((dupComment === 1 ? 'OK   ' : 'MISS ') + '行尾注释不重复  «出现 ' + dupComment + ' 次»');
if (dupComment !== 1) bad++;
console.log('\n编译: ' + out.split('\n')[0]);
console.log('连接错误: ' + ERR.length + (ERR.length ? ' -> ' + ERR.slice(0, 3).join('; ') : ''));
console.log('g_raw 块: ' + ed.workspace.getAllBlocks().filter(b => b.type === 'g_raw').length);
if (bad || out !== 'OK' || ERR.length) { console.log('\n--- 生成码 ---\n' + code); process.exit(1); }
console.log('\n全部通过');
