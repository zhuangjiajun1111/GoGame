// 验证新建项目（模板）、新建文件、视图切换、快速上手
const { connectPage } = require('./cdp');
const wait = ms => new Promise(r => setTimeout(r, ms));

(async () => {
  const c = await connectPage();
  await c.send('Page.reload', { ignoreCache: true });
  await wait(2600);

  // 1) 新建项目：角色移动模板
  await c.eval(`document.getElementById('btnNewProject').click()`);
  await wait(400);
  const hasModal = await c.eval(`!document.getElementById('modalHost').classList.contains('hidden')`);
  await c.eval(`(function(){
    document.querySelector('.tpl[data-t="player"]').click();
    document.getElementById('projName').value = 'mygame';
  })()`);
  await c.eval(`document.getElementById('mOk').click()`);
  await wait(1800);
  const proj = await c.eval(`window.__ggs.state.project`);
  const src = await c.eval(`window.__ggs.editor.getValue()`);
  console.log('① 新建项目:', (hasModal && proj === 'mygame') ? 'PASS' : 'FAIL proj=' + proj);
  console.log('  模板代码行数:', src.split('\n').length);
  console.log('  含 setup/loop:', /setup\(\)/.test(src) && /loop\(\)/.test(src) ? 'PASS' : 'FAIL');

  // 2) 检查模板语法
  const cb = await c.eval(`(function(){const r=document.getElementById('btnCheck').getBoundingClientRect();return {x:Math.round(r.left+r.width/2),y:Math.round(r.top+r.height/2)};})()`);
  await c.click(cb.x, cb.y);
  await wait(1200);
  console.log('② 模板语法:', (await c.eval(`document.getElementById('stCheck').textContent`)));

  // 3) 视图切换
  const views = {};
  for (const v of ['blocks', 'code', 'split']) {
    await c.eval(`document.querySelector('.viewtoggle [data-view="${v}"]').click()`);
    await wait(350);
    views[v] = await c.eval(`(function(){
      const cls = document.getElementById('editorHost').className;
      const bp = document.getElementById('blockPane');
      const cs = getComputedStyle(bp);
      return { cls: cls, display: cs.display, width: bp.getBoundingClientRect().width };
    })()`);
  }
  console.log('③ 视图:', JSON.stringify(views));
  console.log('   积木独占:', views.blocks.width > 900 ? 'PASS' : 'FAIL');
  console.log('   代码隐藏积木:', views.code.display === 'none' ? 'PASS' : 'FAIL');
  console.log('   分栏:', views.split.width > 300 && views.split.width < 700 ? 'PASS' : 'FAIL');

  // 4) 快速上手
  await c.eval(`document.querySelector('.ctab[data-tab="help"]').click()`);
  await wait(300);
  const help = await c.eval(`document.getElementById('helpBody') ? document.getElementById('helpBody').textContent.slice(0,60) : document.getElementById('consoleBody').textContent.slice(0,60)`);
  console.log('④ 快速上手:', help && help.length > 10 ? 'PASS' : 'FAIL', '|', String(help).replace(/\s+/g, ' ').slice(0, 50));

  // 5) 新建文件
  await c.eval(`document.getElementById('btnNewFile').click()`);
  await wait(300);
  await c.eval(`(function(){document.getElementById('fn').value='helper';document.getElementById('mOk').click();})()`);
  await wait(1200);
  const tabs = await c.eval(`Array.from(document.querySelectorAll('.tab')).map(function(t){return t.textContent.trim();})`);
  console.log('⑤ 新建文件标签页:', JSON.stringify(tabs));

  await c.shot('newproj.png');
  process.exit(0);
})().catch(e => { console.error('ERR', e.message); process.exit(1); });
