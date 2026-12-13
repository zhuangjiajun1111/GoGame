/* 底部面板：函数库 / 联网素材库 / Git / 帮助 */
(function (global) {
  const api = function () { return global.GGS.api; };

  function esc(s) {
    return String(s === undefined || s === null ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }

  /* ---------------- 函数库 ---------------- */
  let fnSymbols = [];
  let fnTarget = null;

  function initFunctions(list, onInsert) {
    fnSymbols = list || [];
    fnTarget = onInsert;
    renderFunctions('');
    const inp = document.getElementById('fnSearch');
    if (inp && !inp.__bound) {
      inp.__bound = true;
      inp.addEventListener('input', function () { renderFunctions(this.value); });
    }
  }

  function renderFunctions(q) {
    const host = document.getElementById('fnList');
    if (!host) return;
    const key = (q || '').trim().toLowerCase();
    const rows = fnSymbols.filter(function (s) {
      if (!key) return true;
      return (s.name + ' ' + (s.sig || '') + ' ' + (s.doc || '')).toLowerCase().indexOf(key) >= 0;
    });
    if (!rows.length) {
      host.innerHTML = '<div style="padding:10px;color:#6f7889">没有匹配的函数</div>';
      return;
    }
    host.innerHTML = rows.map(function (s) {
      return '<div class="fnrow" data-name="' + esc(s.name) + '">' +
        '<code>' + esc(s.sig || (s.name + '()')) + '</code>' +
        '<span>' + esc(s.doc || '') + '</span></div>';
    }).join('');
    Array.prototype.forEach.call(host.querySelectorAll('.fnrow'), function (el) {
      el.onclick = function () {
        if (fnTarget) fnTarget(el.getAttribute('data-name'));
      };
    });
  }

  /* ---------------- 联网素材库 ---------------- */
  function initLibrary() {
    const btn = document.getElementById('libSearch');
    const inp = document.getElementById('libQuery');
    if (!btn || btn.__bound) return;
    btn.__bound = true;
    btn.onclick = doSearch;
    inp.addEventListener('keydown', function (e) { if (e.key === 'Enter') doSearch(); });
    const dl = document.getElementById('libDownload');
    dl.onclick = function () {
      const url = document.getElementById('libUrl').value.trim();
      if (!url) { global.GGS.toast('先粘贴一个文件网址', 'err'); return; }
      download(url, '');
    };
  }

  function doSearch() {
    const q = document.getElementById('libQuery').value.trim();
    const grid = document.getElementById('libGrid');
    if (!q) return;
    grid.innerHTML = '<div style="color:#6f7889;padding:8px">正在联网搜索…</div>';
    api().get('/api/net/search?q=' + encodeURIComponent(q)).then(function (r) {
      if (!r.ok) {
        grid.innerHTML = '<div style="color:#ef6b6b;padding:8px">' + esc(r.message || '搜索失败') + '</div>';
        return;
      }
      if (!r.items.length) {
        grid.innerHTML = '<div style="color:#6f7889;padding:8px">没有结果，换个英文关键词试试（例如 dragon）</div>';
        return;
      }
      grid.innerHTML = r.items.map(function (it, i) {
        return '<div class="libcard" data-i="' + i + '" title="点击下载到项目 assets/">' +
          '<img src="' + esc(it.thumb) + '" loading="lazy" referrerpolicy="no-referrer">' +
          '<div class="ln">' + esc(it.title) + '</div></div>';
      }).join('');
      Array.prototype.forEach.call(grid.querySelectorAll('.libcard'), function (el) {
        el.onclick = function () {
          const it = r.items[parseInt(el.getAttribute('data-i'), 10)];
          let name = (it.title || 'image').replace(/[\\/:*?"<>|]/g, '_');
          if (!/\.(png|jpg|jpeg|gif|bmp)$/i.test(name)) name += '.png';
          download(it.url, 'assets/' + name);
        };
      });
    }).catch(function (e) {
      grid.innerHTML = '<div style="color:#ef6b6b;padding:8px">搜索失败：' + esc(e.message) + '</div>';
    });
  }

  function download(url, path) {
    const project = global.GGS.state.project;
    if (!project) { global.GGS.toast('先打开一个项目', 'err'); return; }
    global.GGS.toast('正在下载…（图片可能有点大）');
    api().post('/api/net/download', { project: project, url: url, path: path }).then(function (r) {
      if (!r.ok) { global.GGS.toast(r.message || '下载失败', 'err', 4000); return; }
      global.GGS.toast('已保存到 ' + r.path, 'ok');
      if (global.GGS.reloadProjectFiles) global.GGS.reloadProjectFiles();
    });
  }

  /* ---------------- Git ---------------- */
  let gitProject = '';

  function refreshGit(project) {
    gitProject = project || gitProject;
    const host = document.getElementById('gitView');
    if (!host || !gitProject) return;
    api().get('/api/git?project=' + encodeURIComponent(gitProject)).then(function (r) {
      const branch = document.getElementById('gitBranch');
      const files = document.getElementById('gitFiles');
      const log = document.getElementById('gitLog');
      const commitBtn = document.getElementById('gitCommit');
      const initBtn = document.getElementById('gitInit');
      if (r.error) {
        branch.textContent = '—';
        files.innerHTML = '<div style="padding:8px;color:#ef6b6b">' + esc(r.error) + '</div>';
        return;
      }
      branch.textContent = r.repo ? ('⎇ ' + (r.branch || 'main')) : '未初始化';
      initBtn.style.display = r.repo ? 'none' : '';
      commitBtn.disabled = !r.repo;
      if (!r.repo) {
        files.innerHTML = '<div style="padding:8px;color:#6f7889">' +
          esc(r.message || '点「初始化仓库」开始用 Git 管理这个项目') + '</div>';
        log.innerHTML = '';
        return;
      }
      files.innerHTML = r.files.length
        ? r.files.map(function (f) {
            return '<div class="grow-line"><b>' + esc(f.code) + '</b><span>' + esc(f.path) + '</span></div>';
          }).join('')
        : '<div style="padding:8px;color:#6f7889">工作区干净，没有未提交的改动</div>';
      log.innerHTML = r.log.length
        ? r.log.map(function (l) {
            return '<div class="grow-line"><span class="h">' + esc(l.hash) + '</span><span>' + esc(l.subject) + '</span></div>';
          }).join('')
        : '<div style="padding:8px;color:#6f7889">还没有提交记录</div>';
    }).catch(function () {});
  }

  function initGit() {
    const r = document.getElementById('gitRefresh');
    if (!r || r.__bound) return;
    r.__bound = true;
    r.onclick = function () { refreshGit(global.GGS.state.project); };
    document.getElementById('gitInit').onclick = function () {
      gitPost({ op: 'init' });
    };
    document.getElementById('gitCommit').onclick = function () {
      const msg = document.getElementById('gitMsg').value.trim();
      gitPost({ op: 'commit', message: msg });
      document.getElementById('gitMsg').value = '';
    };
  }

  function gitPost(body) {
    body.project = global.GGS.state.project;
    api().post('/api/git', body).then(function (r) {
      if (r.ok) {
        global.GGS.toast(r.message || '完成', 'ok', 3000);
        global.GGS.consoleWrite('git: ' + (r.message || 'ok'), 'ln-dim');
      } else {
        global.GGS.toast(r.message || 'Git 操作失败', 'err', 5000);
        global.GGS.consoleWrite('git 失败: ' + (r.message || ''), 'ln-err');
      }
      refreshGit(body.project);
    });
  }

  /* ---------------- 帮助 ---------------- */
  function fillHelp() {
    const host = document.getElementById('helpBody');
    if (!host || host.dataset.filled) return;
    const h = [];
    h.push('<h4>三个视图</h4>');
    h.push('<p><b>视口</b>看得见节点摆在哪；<b>代码</b>是 VS Code 同款编辑器（Monaco）；' +
      '<b>积木</b>用 Blockly，拖一拖就能改结构。三者改的是同一份源码。</p>');
    h.push('<h4>一切皆节点</h4>');
    h.push('<p>所有东西都是节点，角色只是 <code>type=actor</code> 的一种。顶部下拉可以切换' +
      '<code>scenes/*.scene</code> 场景文件；节点可以拖到别的节点下面变成子节点，' +
      '子节点坐标是相对父节点的，父节点动，整棵子树跟着动。</p>');
    h.push('<p>视口里：拖动移动 · <code>Shift</code>+拖动旋转 · <code>Alt</code>+拖动改碰撞箱偏移 · ' +
      '滚轮缩放 · 中键平移。检查器里可以给一个节点加<b>多个</b>矩形或圆形碰撞箱，' +
      '设置物理体、层掩码、实体/触发。</p>');
    h.push('<h4>四种特殊节点</h4>');
    h.push('<p>检查器里除了角色，还能加四种<b>给父节点加能力</b>的节点：</p>');
    h.push('<table><tr><th>节点</th><th>作用</th></tr>' +
      '<tr><td>碰撞容器 collision</td><td>纯分组，里面放多个碰撞箱，删的时候一整组一起删</td></tr>' +
      '<tr><td>碰撞箱 shape</td><td>一个真正的箱子，自动装到最近的实体祖先上。箱子的名字就是节点名，' +
      '回调里 <code>shapePart(箱)</code> 就能说出撞的是「头 / 身体 / 脚」</td></tr>' +
      '<tr><td>动画 anim</td><td>挂在父节点下，精灵图按列×行切帧，动画组指定「什么时候播哪几帧」；' +
      '填了「自动切」前缀，走动时按方向自动换组，不用写判断</td></tr>' +
      '<tr><td>瓦片地图 tilemap</td><td>选图集自动切块、调色板 + 画笔拼图、实体瓦片自动生成碰撞箱、' +
      '16 格自动拼接表（角 / 边 / 内部瓦片，同 Godot terrain）</td></tr>' +
      '</table>');
    h.push('<p>动画编辑器里有<b>帧预览</b>：精灵图切成一格格小图，点一帧设起始帧、' +
      '<code>Shift</code>+点设结束帧。瓦片地图里选完图集就会自动切块，空地图直接把图集铺上去。</p>');
    h.push('<h4>一个项目可以有多个脚本</h4>');
    h.push('<p>每个 <code>.ggs</code> 文件是一个独立脚本，可以在「检查器」里给它绑定一个节点。' +
      '绑定后脚本里用 <code>me</code> 就能拿到自己的节点，互不干扰：</p>');
    h.push('<pre>// player.ggs\nsetup() {\n    automove(me, 280);\n}\n\nloop() {\n    automove(me, 280);\n}</pre>');
    h.push('<p>脚本之间要串数据，用 <code>setShared(键, 值)</code> / <code>getShared(键, 默认值)</code>。' +
      '各自的全局变量是隔离的，这样多个角色不会互相踩。</p>');
    h.push('<h4>一个脚本绑多个节点</h4>');
    h.push('<p>十个一模一样的史莱姆不用写十个脚本。检查器里把绑定节点填成多个（或在 ' +
      '<code>project.json</code> 里写 <code>"actors": ["slime_a", "slime_b"]</code>），' +
      '引擎会为每个节点建<b>独立实例</b>：代码共享，全局变量和 <code>me</code> 各是各的，' +
      '用 <code>me.name</code> 区分行为。</p>');
    h.push('<h4>在别的节点上调函数（callOn）</h4>');
    h.push('<p>要「让别的角色做事」并拿回结果，用 <code>callOn(节点, "函数名", 参数...)</code>，' +
      '等价写法 <code>节点.call("函数名", ...)</code>。它在目标节点的脚本实例里<b>同步</b>执行，' +
      '<code>me</code> 是它自己：</p>');
    h.push('<pre>// player.ggs：撞到史莱姆，扣它 6 点血，读回剩余血量\n' +
      'let m = findNode("slime_a");\nif (m && overlaps(me, m)) {\n' +
      '    let left = callOn(m, "hit", 6);\n    print("还剩 " + left + " 点血");\n}</pre>');
    h.push('<p>查关系：<code>scriptOf(节点)</code> 绑的哪个文件 · <code>hasFunc(节点, "fn")</code> ' +
      '有没有这个函数 · <code>funcsOf(节点)</code> 全部函数名 · ' +
      '<code>nodesWithScript("npc.ggs")</code> 所有绑了它的节点。' +
      '目标不存在 / 没这个函数 / 递归超 32 层都返回 <code>null</code>，不报错。</p>');
    h.push('<h4>一帧是怎么跑的</h4>');
    h.push('<pre>换场景 → 输入 → 节点更新 → 物理求解 → 各脚本 loop() → 画节点树 → 画碰撞箱 → UI 层 → 碰撞事件</pre>');
    h.push('<h4>常用函数</h4>');
    h.push('<table><tr><th>函数</th><th>作用</th></tr>' +
      '<tr><td>node(类型, 名字)</td><td>新建节点（type=actor 就是角色）</td></tr>' +
      '<tr><td>findNode("父/子")</td><td>按路径找节点</td></tr>' +
      '<tr><td>getParent / getChildren</td><td>取父节点 / 子节点</td></tr>' +
      '<tr><td>addBox / addCircle</td><td>给节点加碰撞箱（可加多个）</td></tr>' +
      '<tr><td>setBody(节点, "dynamic")</td><td>设置物理体</td></tr>' +
      '<tr><td>onBodyEnter(节点, 函数)</td><td>碰撞回调带「自己的箱 / 对方的箱」</td></tr>' +
      '<tr><td>changeScene("关卡名")</td><td>跳到另一份 .scene</td></tr>' +
      '<tr><td>automove(节点, 速度)</td><td>方向键控制移动</td></tr>' +
      '<tr><td>me</td><td>本脚本绑定的节点</td></tr>' +
      '<tr><td>callOn(节点, "fn")</td><td>调别的节点脚本里的函数，拿返回值</td></tr>' +
      '<tr><td>nodesWithScript("x.ggs")</td><td>所有绑了这个脚本的节点</td></tr>' +
      '<tr><td>setShared / getShared</td><td>跨脚本共享数据</td></tr>' +
      '<tr><td>every(秒, 函数)</td><td>定时调用</td></tr>' +
      '<tr><td>wake f() / await f()</td><td>并行 / 等待</td></tr>' +
      '<tr><td>bindKey("跳跃", "space")</td><td>自定义按键</td></tr>' +
      '</table>');
    h.push('<h4>导出与加密</h4>');
    h.push('<p>「导出」会把所有 <code>.ggs</code> 编译成字节码，和图片音频一起打成' +
      '<b>加密资源包</b>：单文件模式塞进 exe 尾部，文件夹模式生成 <code>game.pak</code>。' +
      '发布版里没有源码，也不能直接用记事本改数据。</p>');
    h.push('<p>导出下拉里的 <b>「显示控制台窗口」</b>可以关掉：勾着是开发模式（print 都在黑窗口里），' +
      '取消后双击 exe 直接进游戏，出错会弹窗告诉你哪一行。背景大小在没选中节点时的' +
      '<b>项目设置</b>里改（「绘制尺寸 宽/高」，0 = 用图片原始尺寸）。</p>');
    h.push('<h4>快捷键</h4>');
    h.push('<p><code>F5</code> 运行 · <code>Ctrl+S</code> 保存 · <code>Ctrl+Enter</code> 运行 · ' +
      '<code>Ctrl+Z</code> 撤销 · <code>Ctrl+空格</code> 补全</p>');
    h.push('<h4>想看更多</h4>');
    h.push('<p>项目目录的 <code>docs/</code> 下：<br>' +
      '<b>使用说明.md</b> 从零上手（界面、绑定、跨节点调用、大世界示例）<br>' +
      '<b>语言手册.md</b> 语法、协程、多脚本<br>' +
      '<b>函数参考.md</b> 204 个内置函数速查<br>' +
      '示例项目推荐先跑 <code>world</code>（三个场景的大世界）。</p>');
    host.innerHTML = h.join('');
    host.dataset.filled = '1';
  }

  global.GGSPanels = {
    initFunctions: initFunctions,
    initLibrary: initLibrary,
    initGit: initGit,
    refreshGit: refreshGit,
    fillHelp: fillHelp,
    esc: esc
  };
})(window);
