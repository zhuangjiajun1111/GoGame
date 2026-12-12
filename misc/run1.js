// 验证"运行"按钮：进程启动、控制台实时输出、退出码、控制台面板渲染
const { connectPage } = require('./cdp');
const wait = ms => new Promise(r => setTimeout(r, ms));

(async () => {
  const c = await connectPage();
  await c.send('Page.reload', { ignoreCache: true });
  await wait(2600);
  await c.eval(`window.__ggs.openProject('runtest2')`);
  await wait(1500);

  const btn = await c.eval(`(function(){
    const b = document.getElementById('btnRun');
    const r = b.getBoundingClientRect();
    return { x: Math.round(r.left + r.width/2), y: Math.round(r.top + r.height/2) };
  })()`);
  await c.click(btn.x, btn.y);

  const snaps = [];
  for (let i = 0; i < 10; i++) {
    await wait(180);
    snaps.push(await c.eval(`(async function(){
      const r = await fetch('/api/console?since=0');
      const j = await r.json();
      return { running: j.running, exit: j.exit, n: j.lines.length, lines: j.lines };
    })()`));
    if (!snaps[snaps.length - 1].running && snaps.length > 1) break;
  }
  console.log('轮询:', JSON.stringify(snaps.map(s => ({ run: s.running, exit: s.exit, n: s.n }))));
  const last = snaps[snaps.length - 1];
  console.log('最终输出:', JSON.stringify(last.lines));
  const text = await c.eval(`document.getElementById('consoleBody').textContent`);
  console.log('控制台面板:', JSON.stringify(text.slice(0, 200)));
  const running0 = snaps[0].running || snaps[1].running;
  console.log('① 进程启动:', running0 ? 'PASS' : 'FAIL');
  console.log('② 实时流式输出:', (snaps[1].n > 0 && snaps[1].n < last.n) ? 'PASS' : 'INFO(未捕捉到中间态)');
  console.log('③ 三条日志齐全:', last.lines.join('|') === '游戏启动|运行中…|正常退出' ? 'PASS' : 'FAIL');
  console.log('④ 退出码 0:', last.exit === 0 ? 'PASS' : 'FAIL ' + last.exit);
  console.log('⑤ 面板显示日志:', /游戏启动/.test(text) ? 'PASS' : 'FAIL');
  await c.shot('run1.png');
  process.exit(0);
})().catch(e => { console.error('ERR', e.message); process.exit(1); });
