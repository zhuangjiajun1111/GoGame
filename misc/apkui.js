// 验证：1) 导出菜单含 .apk  2) 外部项目：登记后带「外」+ 移出叉  3) 点叉能从列表移除  4) 新建项目弹窗有「放在哪个文件夹」
const { connectPage } = require('./cdp.js');

(async () => {
  const cdp = await connectPage();
  await cdp.send('Runtime.enable');
  const P = [];
  const ok = (name, cond, extra) => P.push((cond ? 'PASS ' : 'FAIL ') + name + (extra ? '  ' + extra : ''));
  const wait = ms => new Promise(r => setTimeout(r, ms));

  // 1) 导出菜单
  const modes = await cdp.eval("Array.from(document.querySelectorAll('.dd-item')).map(e=>e.getAttribute('data-mode')).join(',')");
  ok('导出菜单含 apk', modes.split(',').includes('apk'), modes);

  // 2) 用接口登记一个外部项目（模拟「打开磁盘上的项目」）
  const base = 'D:\\GoGame\\build';
  const dir = base + '\\exttest';
  const created = await cdp.eval(`fetch('/api/newproject',{method:'POST',headers:{'Content-Type':'application/json'},
      body:JSON.stringify({name:'exttest',template:'empty',dir:${JSON.stringify(base)}})}).then(r=>r.json())`);
  ok('在新目录建项目', created && created.ok === true, JSON.stringify(created).slice(0, 120));
  const key = created.project || created.name;

  const attached = await cdp.eval(`fetch('/api/attach',{method:'POST',headers:{'Content-Type':'application/json'},
      body:JSON.stringify({path:${JSON.stringify(dir)}})}).then(r=>r.json())`);
  ok('登记外部项目', attached && attached.ok === true, JSON.stringify(attached).slice(0, 120));

  // 3) 前端列表：外部标记 + 移出按钮
  await cdp.eval("(function(){ if (window.__reload) window.__reload(); else location.reload(); })()");
  await wait(2200);
  const row = await cdp.eval(`(function(){
      const r = document.querySelector('#projectList .pl-row[data-p="${key}"]');
      if (!r) return 'no-row';
      return (r.querySelector('.pl-ext') ? 'ext ' : '') + (r.querySelector('.pl-x') ? 'x' : '');
  })()`);
  ok('行上有「外」和移出按钮', row === 'ext x', row);

  // 4) 点叉 -> 从列表消失
  await cdp.eval(`(function(){
      const r = document.querySelector('#projectList .pl-row[data-p="${key}"]');
      if (!r) return 0;
      r.querySelector('.pl-x').click();
      return 1;
  })()`);
  await wait(1500);
  const gone = await cdp.eval(`!document.querySelector('#projectList .pl-row[data-p="${key}"]')`);
  ok('移出后从列表消失', gone === true);

  // 5) 新建项目弹窗里有文件夹选择
  await cdp.eval("document.getElementById('btnNewProject').click(); 1");
  await wait(700);
  const np = await cdp.eval("document.querySelector('.modal') ? document.querySelector('.modal').textContent : ''");
  ok('新建弹窗有「放在哪个文件夹」', /放在哪个文件夹/.test(np));
  ok('新建弹窗有「浏览」', /浏览/.test(np));

  console.log(P.join('\n'));
  process.exit(P.some(l => l.startsWith('FAIL')) ? 1 : 0);
})();
