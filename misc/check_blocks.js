/* 积木往返回归：源码 -> AST -> 积木 -> 源码
   用法： node misc/check_blocks.js [项目目录]
   在 Node 里用内置 Blockly 的无头 Workspace，绕过浏览器 DOM。
*/
'use strict';
const fs = require('fs');
const path = require('path');
const cp = require('child_process');

const ROOT = path.resolve(__dirname, '..');
const PLAYER = path.join(ROOT, 'engine', 'bin', 'ggplayer.exe');
const BLOCKLY = path.join(ROOT, 'editor', 'web', 'vendor', 'blockly_compressed.js');
const EDITOR = path.join(ROOT, 'editor', 'web', 'js', 'blockly_editor.js');

const B = require(BLOCKLY);
B.Events.disable();
B.Theme = null;                       // 跳过主题（需要 DOM）
B.Block.prototype.initSvg = function () {};
B.Block.prototype.moveBy = function () {};
B.Block.prototype.getRelativeToSurfaceXY = function () { return { x: 0, y: 0 }; };
B.Block.prototype.getHeightWidth = function () { return { width: 100, height: 60 }; };

// 用「手工建块 + 连接」代替 serialization.workspaces.load（后者需要 XML DOM）
function buildBlock(ws, st, errors, where) {
  let b;
  try { b = ws.newBlock(st.type); }
  catch (e) { errors.push(where + ' newBlock ' + st.type + ': ' + e.message); return null; }
  if (st.fields) {
    for (const k in st.fields) {
      try { b.setFieldValue(String(st.fields[k]), k); }
      catch (e) { errors.push(where + ' field ' + st.type + '.' + k + '=' + st.fields[k] + ': ' + e.message); }
    }
  }
  if (st.inputs) {
    for (const name in st.inputs) {
      const spec = st.inputs[name];
      const child = buildBlock(ws, spec.block || spec.shadow, errors, where + '>' + name);
      if (!child) continue;
      const inp = b.getInput(name);
      if (!inp || !inp.connection) { errors.push(where + ' ' + st.type + ' 没有输入 ' + name); continue; }
      try {
        if (child.outputConnection) child.outputConnection.connect(inp.connection);
        else if (child.previousConnection) child.previousConnection.connect(inp.connection);
        else errors.push(where + ' 子块 ' + child.type + ' 无法接到 ' + name);
      } catch (e) { errors.push(where + ' connect ' + name + ': ' + e.message); }
    }
  }
  if (st.next && st.next.block) {
    const nx = buildBlock(ws, st.next.block, errors, where + '>next');
    if (nx && b.nextConnection && nx.previousConnection) {
      try { nx.previousConnection.connect(b.nextConnection); }
      catch (e) { errors.push(where + ' connect next: ' + e.message); }
    } else if (nx) errors.push(where + ' ' + st.type + ' 无法接下一块 ' + nx.type);
  }
  return b;
}

function applyState(ws, state, errors, where) {
  const list = (state.blocks && state.blocks.blocks) || [];
  for (let i = 0; i < list.length; i++) buildBlock(ws, list[i], errors, where + '#' + i);
}

B.serialization.workspaces.load = function (state, ws) { applyState(ws, state, CURRENT_ERRORS, CURRENT_WHERE); };
let CURRENT_ERRORS = [], CURRENT_WHERE = '';
B.inject = function () { return new B.Workspace(); };

global.window = global;
global.Blockly = B;
require(EDITOR);

function astOf(srcOrFile, isFile) {
  let out;
  if (isFile) out = cp.execFileSync(PLAYER, ['--ast', srcOrFile], { encoding: 'buffer' });
  else {
    const tmp = path.join(ROOT, 'build', '_blockcheck_tmp.ggs');
    fs.writeFileSync(tmp, srcOrFile, 'utf8');
    out = cp.execFileSync(PLAYER, ['--ast', tmp], { encoding: 'buffer' });
  }
  const s = out.toString('utf8').trim();
  if (!s || s[0] !== '{') return null;
  return JSON.parse(s);
}

function checkSyntax(code) {
  const tmp = path.join(ROOT, 'build', '_blockcheck_gen.ggs');
  fs.writeFileSync(tmp, code, 'utf8');
  const r = cp.spawnSync(PLAYER, ['--check', tmp], { encoding: 'buffer' });
  return ((r.stdout || Buffer.alloc(0)).toString('utf8') + (r.stderr || Buffer.alloc(0)).toString('utf8')).trim();
}

function roundTrip(src, label) {
  const errors = [];
  CURRENT_ERRORS = errors; CURRENT_WHERE = label;
  const ast = astOf(src, false);
  if (!ast) return { ok: false, why: 'AST 解析失败（原脚本就有语法错误）' };
  const ed = global.GGSBlockly.create(null, {});
  ed.load(ast, src);
  const types = {};
  ed.workspace.getAllBlocks().forEach(b => { types[b.type] = (types[b.type] || 0) + 1; });
  const code = ed.generate();
  const syntax = checkSyntax(code);
  // 二次往返：生成的代码再走一遍，结果应完全一致（幂等）
  const ast2 = astOf(code, false);
  let stable = null;
  if (ast2) {
    const ed2 = global.GGSBlockly.create(null, {});
    CURRENT_WHERE = label + '(2)';
    ed2.load(ast2, code);
    stable = (ed2.generate() === code);
  }
  return {
    ok: syntax === 'OK' && errors.length === 0 && stable === true,
    syntax: syntax, errors: errors, stable: stable, types: types, code: code
  };
}

const dir = process.argv[2] || path.join(ROOT, 'projects');
const files = [];
function walk(d) {
  for (const f of fs.readdirSync(d)) {
    const p = path.join(d, f);
    const st = fs.statSync(p);
    if (st.isDirectory()) { if (f !== 'dist') walk(p); }
    else if (f.endsWith('.ggs')) files.push(p);
  }
}
walk(dir);
files.sort();

let pass = 0, fail = 0;
const allTypes = {};
for (const f of files) {
  const src = fs.readFileSync(f, 'utf8');
  const rel = path.relative(ROOT, f).replace(/\\/g, '/');
  let r;
  try { r = roundTrip(src, rel); }
  catch (e) { r = { ok: false, why: '异常 ' + e.message }; }
  if (r.ok) {
    pass++;
    for (const k in r.types) allTypes[k] = (allTypes[k] || 0) + r.types[k];
    console.log('PASS ' + rel + '  (' + Object.keys(r.types).length + ' 种积木 / ' +
      (r.types.g_raw || 0) + ' raw)');
  } else {
    fail++;
    console.log('FAIL ' + rel);
    if (r.why) console.log('     ' + r.why);
    if (r.syntax && r.syntax !== 'OK') console.log('     编译: ' + r.syntax.split('\n')[0]);
    if (r.stable === false) console.log('     二次往返不幂等');
    if (r.errors && r.errors.length) console.log('     ' + r.errors.slice(0, 4).join('\n     '));
    if (r.stable === false && r.code) {
      fs.writeFileSync(path.join(ROOT, 'build', '_blockcheck_fail.txt'), r.code, 'utf8');
    }
  }
}
console.log('\n合计 ' + pass + ' PASS / ' + fail + ' FAIL');
console.log('积木使用统计:', JSON.stringify(allTypes));
process.exit(fail ? 1 : 0);
