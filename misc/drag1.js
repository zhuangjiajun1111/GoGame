// 积木拖拽落点验证：跨函数、同容器内换序、拖进自己肚子、调色板拖入、单击参数
const { connectPage } = require('./cdp');

const wait = ms => new Promise(r => setTimeout(r, ms));

const BASE = `setup() {
    print("A");
    if (true) {
        print("B1");
        print("B2");
    }
    print("C");
}

helper() {
}`;

async function blocks(c) {
  return c.eval(`(function(){
    const out = [];
    document.querySelectorAll('#blockCanvas .blk.stmt').forEach(function(b){
      const r = b.getBoundingClientRect();
      out.push({ bid: b.getAttribute('data-bid'), lbl: b.getAttribute('data-lbl'),
                 text: (b.querySelector(':scope > .blk-top').textContent || '').trim(),
                 x: Math.round(r.left + Math.min(60, r.width/2)), y: Math.round(r.top + 12) });
    });
    return out; })()`);
}

function pick(list, needle) {
  const b = list.filter(v => v.text.indexOf(needle) >= 0)[0];
  if (!b) throw new Error('找不到积木: ' + needle + ' / ' + JSON.stringify(list.map(v => v.text)));
  return b;
}

async function reset(c) {
  await c.eval(`window.__ggs.write(${JSON.stringify(BASE)})`);
  await wait(1600);
}

(async () => {
  const c = await connectPage();
  await c.send('Page.reload', { ignoreCache: true });
  await wait(2600);
  await c.eval(`window.__ggs.openProject('dragtest')`);
  await wait(1600);
  await reset(c);
  console.log('--- 初始 ---\n' + (await c.eval(`window.__ggs.editor.getValue()`)));

  // 1) print("C") 拖到 helper() 的空身体
  let list = await blocks(c);
  console.log('积木:', JSON.stringify(list.map(v => v.text)));
  const cBlk = pick(list, '"C"');
  const helperBox = await c.eval(`(function(){
    const hs = Array.from(document.querySelectorAll('#blockCanvas .blk.func'));
    const h = hs.filter(function(x){ return x.textContent.indexOf('helper') >= 0; })[0];
    const body = h.querySelector('.blk-body-inner');
    const r = body.getBoundingClientRect();
    return { x: Math.round(r.left + 40), y: Math.round(r.top + Math.min(10, r.height/2)) };
  })()`);
  await c.drag(cBlk.x, cBlk.y, helperBox.x, helperBox.y);
  await wait(1500);
  let src = await c.eval(`window.__ggs.editor.getValue()`);
  console.log('--- ① 拖到 helper 空身体 ---\n' + src);
  console.log('① 结果:', /helper\(\)\s*\{\s*print\("C"\);\s*\}/.test(src) ? 'PASS' : 'FAIL');

  // 2) 同容器内换序：B1 拖到 B2 下方
  list = await blocks(c);
  const b1 = pick(list, '"B1"'), b2 = pick(list, '"B2"');
  await c.drag(b1.x, b1.y, b2.x, b2.y + 16);
  await wait(1500);
  src = await c.eval(`window.__ggs.editor.getValue()`);
  console.log('--- ② B1 下移到 B2 后 ---\n' + src);
  console.log('② 结果:', /print\("B2"\);[\s\S]*print\("B1"\);/.test(src) ? 'PASS' : 'FAIL');

  // 3) 拖进自己肚子应被拒绝
  list = await blocks(c);
  const b2b = pick(list, '"B2"');
  const self = await c.eval(`(function(){
    const b = document.querySelector('[data-bid="${b2b.bid}"]');
    const inner = b.querySelector('.blk-body-inner');
    if (!inner) return null;
    const r = inner.getBoundingClientRect();
    return { x: Math.round(r.left + 20), y: Math.round(r.top + 8) };
  })()`);
  const before3 = src;
  if (self) { await c.drag(b2b.x, b2b.y, self.x, self.y); await wait(1200); }
  src = await c.eval(`window.__ggs.editor.getValue()`);
  console.log('③ 结果:', src === before3 ? 'PASS(未变)' : 'FAIL(被改动)\n' + src);

  // 4) 调色板拖积木进 if 身体
  await reset(c);
  const pal = await c.eval(`(function(){
    const b = Array.from(document.querySelectorAll('#palette .pal-item')).filter(function(x){
      return x.textContent.indexOf('画圆') >= 0; })[0];
    if (!b) return null;
    const r = b.getBoundingClientRect();
    return { x: Math.round(r.left + r.width/2), y: Math.round(r.top + r.height/2) };
  })()`);
  const ifBox = await c.eval(`(function(){
    const bs = Array.from(document.querySelectorAll('#blockCanvas .blk.stmt'));
    const b = bs.filter(function(x){ return x.getAttribute('data-lbl') === '如果'; })[0];
    const inner = b.querySelector('.blk-body-inner');
    const kids = inner.querySelectorAll(':scope > .blk');
    const r = (kids.length ? kids[kids.length-1].getBoundingClientRect() : inner.getBoundingClientRect());
    return { x: Math.round(r.left + 30), y: Math.round(kids.length ? r.bottom - 4 : r.top + 6) };
  })()`);
  if (pal) { await c.drag(pal.x, pal.y, ifBox.x, ifBox.y); await wait(1500); }
  src = await c.eval(`window.__ggs.editor.getValue()`);
  console.log('--- ④ 调色板拖入 if ---\n' + src);
  const n = (src.match(/fillCircle\(300, 200, 40, 255, 180, 60\);/g) || []).length;
  console.log('④ 结果:', (n === 1 && /if \(true\) \{[\s\S]*fillCircle/.test(src)) ? 'PASS' : 'FAIL (' + n + ' 个)');

  // 5) 单击参数 = 就地编辑，不应触发拖动
  const chipBox = await c.eval(`(function(){
    const chip = document.querySelector('#blockCanvas .blk.stmt .chip');
    const r = chip.getBoundingClientRect();
    return { x: Math.round(r.left + r.width/2), y: Math.round(r.top + r.height/2) };
  })()`);
  await c.click(chipBox.x, chipBox.y);
  await wait(400);
  const hasInput = await c.eval(`!!document.querySelector('#blockCanvas .chip.input')`);
  console.log('⑤ 单击参数进入编辑:', hasInput ? 'PASS' : 'FAIL');
  await c.send('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Escape', windowsVirtualKeyCode: 27 });
  await wait(300);

  await c.shot('drag1.png');
  process.exit(0);
})().catch(e => { console.error('ERR', e.message); process.exit(1); });
