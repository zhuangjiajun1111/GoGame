// 验证「检查」：错误行标记 + 问题面板；以及「导出 exe」
const { connectPage } = require('./cdp');
const fs = require('fs');
const path = require('path');
const wait = ms => new Promise(r => setTimeout(r, ms));

const BAD = `setup() {
    print("开始");
    if (true {
        print("这里少了右括号");
    }
}
`;
const GOOD = `setup() {
    print("正常");
}
`;

(async () => {
  const c = await connectPage();
  await c.send('Page.reload', { ignoreCache: true });
  await wait(2600);
  await c.eval(`window.__ggs.openProject('dragtest')`);
  await wait(1500);

  // 1) 写入有错误的代码 → 检查
  await c.eval(`window.__ggs.write(${JSON.stringify(BAD)})`);
  await wait(500);
  const checkBtn = await c.eval(`(function(){const r=document.getElementById('btnCheck').getBoundingClientRect();return {x:Math.round(r.left+r.width/2),y:Math.round(r.top+r.height/2)};})()`);
  await c.click(checkBtn.x, checkBtn.y);
  await wait(1200);
  const st1 = await c.eval(`document.getElementById('stCheck').textContent`);
  const prob = await c.eval(`document.getElementById('problemBody').textContent`);
  const errTop = await c.eval(`(function(){const e=document.querySelector('#errMarks .errline');return e?e.style.top:'无';})()`);
  console.log('检查状态:', st1);
  console.log('问题面板:', prob.slice(0, 120));
  console.log('错误行标记 top:', errTop);
  console.log('① 报错状态:', st1.indexOf('错误') >= 0 ? 'PASS' : 'FAIL');
  console.log('② 报错信息带行号:', /第\s*3\s*行/.test(prob) ? 'PASS' : 'FAIL');
  console.log('③ 错误行高亮在第3行:', errTop === '40px' ? 'PASS' : 'FAIL(' + errTop + ')');

  // 2) 修正 → 检查
  await c.eval(`window.__ggs.write(${JSON.stringify(GOOD)})`);
  await wait(400);
  await c.click(checkBtn.x, checkBtn.y);
  await wait(1000);
  const st2 = await c.eval(`document.getElementById('stCheck').textContent`);
  console.log('②之后状态:', st2);
  console.log('④ 通过状态:', st2.indexOf('正常') >= 0 ? 'PASS' : 'FAIL');

  // 3) 导出 exe（先清掉旧文件）
  try { fs.unlinkSync('D:/GoGame/projects/dragtest/dragtest.exe'); } catch (e) {}
  const expBtn = await c.eval(`(function(){const r=document.getElementById('btnExport').getBoundingClientRect();return {x:Math.round(r.left+r.width/2),y:Math.round(r.top+r.height/2)};})()`);
  await c.click(expBtn.x, expBtn.y);
  let ok = false, msg = '';
  for (let i = 0; i < 20; i++) {
    await wait(600);
    msg = await c.eval(`document.getElementById('toastHost').textContent`);
    const f = 'D:/GoGame/projects/dragtest/dragtest.exe';
    if (fs.existsSync(f) && fs.statSync(f).size > 500000) { ok = true; break; }
  }
  console.log('导出提示:', (msg || '').slice(0, 100));
  console.log('⑤ 生成单文件 exe:', ok ? 'PASS' : 'FAIL');

  // 4) 数据库里的运行结果也应该能跑起来（用 headless 验一下导出的 exe）
  if (ok) {
    const { execFileSync } = require('child_process');
    try {
      const out = execFileSync('D:/GoGame/projects/dragtest/dragtest.exe', ['--headless', '5'], { encoding: 'utf8', timeout: 20000 });
      console.log('⑥ 导出的 exe 可运行:', /正常/.test(out) ? 'PASS' : 'FAIL ' + out.slice(0, 80));
    } catch (e) {
      console.log('⑥ 导出的 exe 可运行: FAIL ' + e.message.slice(0, 120));
    }
  }

  await c.shot('check1.png');
  process.exit(0);
})().catch(e => { console.error('ERR', e.message); process.exit(1); });
