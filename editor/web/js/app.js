/* GoGame Studio 主程序：把各个面板拼起来
   数据模型是一棵节点树：所有东西都是节点，角色只是 type=actor 的节点。
   节点树可以来自 project.json 的 nodes，也可以来自 scenes/xxx.scene。 */
(function (global) {
  const GGS = global.GGS;
  const U = global.GGSNode;
  const state = GGS.state;
  const $ = function (id) { return document.getElementById(id); };

  let saveTimer = null;
  let nodeSaveTimer = null;
  let astTimer = null;
  let checkTimer = null;
  let pollTimer = null;
  let shotUrl = null;
  let dragNodeId = '';

  /* ================= 初始化 ================= */
  function boot() {
    initCode();
    initBlocks();
    initViewport();
    initInspector();
    initPanels();
    initMenus();
    initSplitters();
    initShortcuts();
    initDockTabs();
    initButtons();
    loadProjects();
    loadSymbols();
    GGS.consoleWrite('GoGame Studio 已就绪。节点树 / 多碰撞箱 / 物理 / 场景文件都可用。F5 运行，Ctrl+S 保存。', 'ln-dim');
  }

  function initCode() {
    state.code = global.GGSCode.create($('monacoHost'), {
      onChange: onCodeChange,
      onCursor: function (l, c) { $('stPos').textContent = '行 ' + l + ', 列 ' + c; },
      onSave: function () { saveActive().then(function () { GGS.toast('已保存', 'ok', 900); }); },
      onRun: runProject
    });
  }

  function initBlocks() {
    try {
      state.blockly = global.GGSBlockly.create($('blocklyDiv'), { onCode: onBlocksCode });
    } catch (e) {
      $('blocklyDiv').innerHTML = '<div style="padding:16px;color:#ef6b6b">积木编辑器初始化失败：' +
        GGS.escape(e.message) + '</div>';
    }
  }

  function initViewport() {
    state.viewport = global.GGSViewport.create($('vpCanvas'), {
      onSelect: function (id, shapeId) { selectNode(id, shapeId, { fromViewport: true }); },
      onMove: function (id) {
        // 视口里已经改好了本地坐标，这里只做轻量同步（不重建面板）
        renderSceneTreeSoon();
        if (state.inspector && state.selectedNodeId === id) state.inspector.syncTransform();
      },
      onMoveEnd: function (id) {
        const n = U.find(state.nodes, id);
        if (n) sendUpdate(n);
      },
      onShapeMove: function () {
        state.inspector.syncShapeInputs();
      },
      onShapeMoveEnd: function (id, shapeId) {
        const n = U.find(state.nodes, id);
        if (!n) return;
        const sh = (n.shapes || []).filter(function (x) { return x.id === shapeId; })[0];
        if (sh) sendShapeUpdate(n, sh);
      },
      onOpenScript: function (id) {
        const n = U.find(state.nodes, id);
        if (n && n.script) openFile(n.script);
        else GGS.toast('这个节点还没有绑定脚本', 'err');
      },
      onPaintTile: onPaintTile,
      onPaintEnd: function () { saveActive(); }
    });
  }

  function initInspector() {
    state.inspector = global.GGSInspector.create($('inspector'), {
      onChange: function (node) { renderSceneTreeSoon(); syncBindActor(); sendUpdate(node); },
      onShapeChange: function (node, shape) { sendShapeUpdate(node, shape); },
      onShapeAdd: function (node, kind) { shapeAdd(node, kind); },
      onShapeDelete: function (node, shape) { shapeDelete(node, shape); },
      onDelete: function (node) { nodeDelete(node); },
      onDuplicate: function (node) { nodeDuplicate(node); },
      onAddChild: function (node, type) { nodeNew(node.id, type); },
      onSelect: function (id, shapeId) { selectNode(id, shapeId); },
      onOpenScript: function (node) {
        if (node.script) openFile(node.script);
        else GGS.toast('这个节点还没有绑定脚本', 'err');
      },
      onPreview: function () { state.viewport.refresh(); },
      onManifestChange: function (m, key) { onManifestField(m, key); },
      onPaintTilePick: function (tile) {
        if (state.viewport.paint) state.viewport.paint.tile = tile || 1;
        else startPaint(tile);
      },
      onPaintStart: function (node, tile) { startPaint(tile, node.id); },
      onPaintStop: function () { stopPaint(); }
    });
  }

  // 项目设置改了：重新按 manifest 刷新视口背景 / 尺寸，再存盘
  let manifestSaveTimer = null;
  function onManifestField(m, key) {
    if (key === 'background.image' || key === 'background.mode' ||
        key === 'background.width' || key === 'background.height' ||
        key === 'window.width' || key === 'window.height') {
      state.viewport.setManifest(m);
    }
    clearTimeout(manifestSaveTimer);
    manifestSaveTimer = setTimeout(function () {
      GGS.api.post('/api/manifest', { project: state.project, manifest: m }).then(function (r) {
        if (r && r.error) GGS.toast(r.error, 'err');
      });
    }, 350);
  }

  /* ================= 瓦片画笔 ================= */
  let paintNodeId = '';

  function startPaint(tile, nodeId) {
    const node = nodeId ? U.find(state.nodes, nodeId)
      : (paintNodeId ? U.find(state.nodes, paintNodeId) : (state.nodes || []).filter(function (n) { return n.type === 'tilemap'; })[0]);
    if (!node) { GGS.toast('先选中一个瓦片地图节点', 'err'); return; }
    paintNodeId = node.id;
    state.inspector.paintNode = node.id;
    state.viewport.setPaint({ nodeId: node.id, tile: tile || 1, autotile: !!node.autoTile });
    GGS.toast('画笔已开启：左键画瓦片 ' + (tile || 1) + '，右键擦除' +
      (node.autoTile ? '，自动拼接已开' : ''), 'ok', 2500);
  }

  function stopPaint() {
    state.viewport.setPaint(null);
    state.inspector.paintNode = '';
    state.inspector.render();
  }

  // 画了一格：原地更新节点并存盘（不等待，连点也不卡）
  let paintSaveTimer = null;
  function onPaintTile(node, col, row, idx) {
    void col; void row; void idx;
    sendUpdate(node);
    clearTimeout(paintSaveTimer);
    paintSaveTimer = setTimeout(function () { saveActive(); }, 700);
  }

  function initPanels() {
    global.GGSPanels.initLibrary();
    global.GGSPanels.initGit();
    global.GGSPanels.fillHelp();
    global.GGSPanels.initFunctions([], function (name) {
      if (state.activeTab !== 'viewport') state.code.insert(name + '()');
      else GGS.toast('先打开一个脚本，再插入函数', 'err');
    });
  }

  /* ================= 项目 ================= */
  function loadProjects() {
    GGS.api.get('/api/projects').then(function (list) {
      const host = $('projectList');
      if (!list || !list.length) {
        host.innerHTML = '<div class="pl-row" style="color:#6f7889">还没有项目，点 + 新建</div>';
        return;
      }
      host.innerHTML = list.map(function (p) {
        const label = p.label || p.name;
        return '<div class="pl-row' + (state.project === p.name ? ' active' : '') + '" data-p="' + GGS.escape(p.name) + '"' +
          (p.external ? ' title="' + GGS.escape(p.path || '') + '（磁盘上的外部项目）"' : '') + '>' +
          '<svg class="ico" viewBox="0 0 24 24" width="13" height="13"><path d="M3 7h6l2 2h10v10H3z" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round"/></svg>' +
          '<span>' + GGS.escape(label) + (p.external ? '<i class="pl-ext">外</i>' : '') + '</span>' +
          '<span class="sub">' + p.scripts + ' 脚本 / ' + p.actors + ' 节点</span>' +
          (p.external ? '<button class="pl-x" title="从列表移出（不删磁盘文件）">×</button>' : '') +
          '</div>';
      }).join('');
      Array.prototype.forEach.call(host.querySelectorAll('.pl-row'), function (row) {
        row.onclick = function () { openProject(row.getAttribute('data-p')); };
      });
      Array.prototype.forEach.call(host.querySelectorAll('.pl-x'), function (btn) {
        btn.onclick = function (ev) {
          ev.stopPropagation();
          detachProject(btn.parentNode.getAttribute('data-p'));
        };
      });
      if (!state.project || !list.some(function (p) { return p.name === state.project; })) {
        openProject(list[0].name);
      }
    });
  }

  function detachProject(name) {
    GGS.api.post('/api/detach', { project: name }).then(function () {
      GGS.toast('已从列表移出（磁盘文件还在）', 'ok');
      if (state.project === name) state.project = '';
      loadProjects();
    });
  }

  function openProject(name) {
    state.project = name;
    state.tabs = [];
    state.activeTab = 'viewport';
    state.selectedNodeId = '';
    state.selectedShapeId = '';
    state.editScene = '';
    state.collapsed = {};
    $('projPillName').textContent = name;
    $('stProj').textContent = name;
    loadProjects();
    GGS.api.get('/api/manifest?project=' + encodeURIComponent(name)).then(function (m) {
      if (!m || m.error) { GGS.toast((m && m.error) || '项目读取失败', 'err'); return; }
      state.manifest = m;
      state.viewport.setProject(name, m);
      state.nodes = m.nodes || [];
      state.scenes = m.sceneNames || [];
      reloadFiles().then(function () {
        refreshAll();
        renderTabs();
        global.GGSPanels.refreshGit(name);
        showView('viewport');
        const first = pickMainScript();
        if (first) openFile(first, true);
      });
    });
  }

  function pickMainScript() {
    const files = state.manifest && state.manifest.files ? state.manifest.files : [];
    if (files.some(function (f) { return f.path === 'main.ggs'; })) return 'main.ggs';
    return files.length ? files[0].path : null;
  }

  function reloadFiles() {
    return GGS.api.get('/api/files?project=' + encodeURIComponent(state.project)).then(function (list) {
      state.files = list || [];
      renderFileTree();
      return list;
    });
  }

  GGS.reloadProjectFiles = function () {
    return reloadFiles().then(function () { refreshAll(); });
  };

  function reloadManifest() {
    return GGS.api.get('/api/manifest?project=' + encodeURIComponent(state.project)).then(function (m) {
      if (!m || m.error) return;
      state.manifest = m;
      state.scenes = m.sceneNames || [];
      if (!state.editScene) state.nodes = m.nodes || [];
      refreshAll();
    });
  }

  function reloadScenes() {
    return GGS.api.get('/api/scenes?project=' + encodeURIComponent(state.project)).then(function (list) {
      state.scenes = list || [];
      if (state.manifest) state.manifest.sceneNames = state.scenes;
      renderSceneBar();
      if (state.inspector) state.inspector.setContext(inspectorCtx());
    });
  }

  /* ================= 场景 ================= */
  function openScene(name) {
    name = name || '';
    state.editScene = name;
    state.selectedNodeId = '';
    state.selectedShapeId = '';
    state.collapsed = {};
    if (!name) {
      state.nodes = (state.manifest && state.manifest.nodes) || [];
      refreshAll();
      return Promise.resolve();
    }
    return GGS.api.get('/api/scene?project=' + encodeURIComponent(state.project) +
      '&name=' + encodeURIComponent(name)).then(function (doc) {
      if (!doc || doc.error) {
        GGS.toast((doc && doc.error) || '场景读取失败', 'err');
        // 读取失败要退回项目根节点树，否则后续编辑会写进不存在的场景
        state.editScene = '';
        state.nodes = (state.manifest && state.manifest.nodes) || [];
        refreshAll();
        return;
      }
      state.nodes = doc.nodes || [];
      refreshAll();
    });
  }

  function refreshAll() {
    renderSceneBar();
    renderSceneTree();
    state.viewport.setNodes(state.nodes, state.editScene);
    state.viewport.select(state.selectedNodeId, state.selectedShapeId);
    state.inspector.setContext(inspectorCtx());
    state.inspector.select(state.selectedNodeId, state.selectedShapeId);
    syncBindActor();
    syncStatus();
  }

  function inspectorCtx() {
    return {
      manifest: state.manifest,
      files: state.files,
      scenes: state.scenes,
      nodes: state.nodes,
      sceneName: state.editScene,
      project: state.project
    };
  }

  function sceneTarget() {
    return { project: state.project, scene: state.editScene || '' };
  }

  function renderSceneBar() {
    const sel = $('sceneSelect');
    if (!sel) return;
    const opts = ['<option value="">项目根节点树</option>'];
    (state.scenes || []).forEach(function (s) {
      opts.push('<option value="' + GGS.escape(s) + '"' + (state.editScene === s ? ' selected' : '') + '>' +
        GGS.escape(s) + '.scene</option>');
    });
    sel.innerHTML = opts.join('');
    sel.value = state.editScene || '';
  }

  /* ================= 节点树 ================= */
  function renderSceneTree() {
    const host = $('sceneTree');
    if (!host) return;
    if (!state.manifest) { host.innerHTML = ''; return; }
    const scroll = host.scrollTop;
    const rows = [];
    (function walk(list, depth, parent) {
      (list || []).forEach(function (n) {
        rows.push({ n: n, depth: depth, parent: parent });
        if (!state.collapsed[n.id]) walk(n.children, depth + 1, n);
      });
    })(state.nodes, 0, null);

    let html = '';
    html += '<div class="tgroup">' +
      (state.editScene ? '场景 ' + GGS.escape(state.editScene) : '根节点') +
      '（' + U.countNodes(state.nodes) + '）</div>';
    if (!rows.length) {
      html += '<div class="tnode" style="color:#6f7889;cursor:default">空场景，点下面「+ 节点」</div>';
    }
    rows.forEach(function (r) {
      const n = r.n;
      const info = U.typeInfo(n.type);
      const hasKids = (n.children || []).length > 0;
      const collapsed = !!state.collapsed[n.id];
      const shapes = (n.shapes || []).length;
      html += '<div class="tnode nrow' + (state.selectedNodeId === n.id ? ' active' : '') + '"' +
        ' data-id="' + GGS.escape(n.id) + '" draggable="true"' +
        ' style="padding-left:' + (6 + r.depth * 13) + 'px">' +
        '<span class="arrow' + (hasKids ? '' : ' none') + '">' + (hasKids ? (collapsed ? '▸' : '▾') : '') + '</span>' +
        '<span class="ntype" style="color:' + info.color + '">' + typeGlyph(n.type) + '</span>' +
        '<span class="nname">' + GGS.escape(n.name || n.type) + '</span>' +
        (shapes ? '<span class="nbadge" title="碰撞箱数量">' + shapes + '箱</span>' : '') +
        (n.script ? '<span class="ndot" title="' + GGS.escape(n.script) + '"></span>' : '') +
        (n.scene ? '<span class="nbadge scene" title="内嵌场景 ' + GGS.escape(n.scene) + '">⊂</span>' : '') +
        '</div>';
    });
    html += '<div class="tgroup">脚本（' + (state.manifest.files || []).length + '）</div>';
    (state.manifest.files || []).forEach(function (f) {
      const owner = findNodeByScript(f.path);
      html += '<div class="tnode' + (state.activeTab === f.path ? ' active' : '') + '" data-script="' + GGS.escape(f.path) + '">' +
        '<svg class="ico" viewBox="0 0 24 24"><path d="M6 3h8l4 4v14H6z" fill="none" stroke="currentColor" stroke-width="1.6"/><path d="M14 3v4h4" fill="none" stroke="currentColor" stroke-width="1.6"/></svg>' +
        '<span>' + GGS.escape(f.path) + '</span>' +
        '<span class="sub">' + (owner ? GGS.escape(owner.name) : '独立') + '</span></div>';
    });
    host.innerHTML = html;
    host.scrollTop = scroll;

    // 行交互
    Array.prototype.forEach.call(host.querySelectorAll('.nrow'), function (el) {
      const id = el.getAttribute('data-id');
      el.onclick = function (e) {
        if (e.target.classList.contains('arrow')) {
          state.collapsed[id] = !state.collapsed[id];
          renderSceneTree();
          return;
        }
        selectNode(id, '');
      };
      el.ondblclick = function () {
        const n = U.find(state.nodes, id);
        if (n && n.script) openFile(n.script);
        else if (n) openRenameNode(n);
      };
      el.oncontextmenu = function (e) {
        e.preventDefault();
        selectNode(id, '');
        nodeContextMenu(e.clientX, e.clientY, id);
      };
      el.addEventListener('dragstart', function (e) {
        dragNodeId = id;
        e.dataTransfer.effectAllowed = 'move';
        try { e.dataTransfer.setData('text/plain', id); } catch (err) { /* 老浏览器 */ }
      });
      el.addEventListener('dragover', function (e) {
        if (!dragNodeId || dragNodeId === id) return;
        e.preventDefault();
        el.classList.add('drop');
      });
      el.addEventListener('dragleave', function () { el.classList.remove('drop'); });
      el.addEventListener('drop', function (e) {
        e.preventDefault();
        e.stopPropagation();
        el.classList.remove('drop');
        if (dragNodeId && dragNodeId !== id) nodeReparent(dragNodeId, id);
        dragNodeId = '';
      });
    });
    Array.prototype.forEach.call(host.querySelectorAll('[data-script]'), function (el) {
      el.onclick = function () { openFile(el.getAttribute('data-script')); };
    });

    // 拖到空白处 = 挂到根上
    host.ondragover = function (e) { e.preventDefault(); };
    host.ondrop = function (e) {
      e.preventDefault();
      if (dragNodeId) nodeReparent(dragNodeId, '');
      dragNodeId = '';
    };
  }

  function typeGlyph(t) {
    if (t === 'actor') return '▣';
    if (t === 'area') return '◌';
    if (t === 'label') return 'T';
    if (t === 'camera') return '◎';
    return '◇';
  }

  let treeTimer = null;
  function renderSceneTreeSoon() {
    if (treeTimer) return;
    treeTimer = setTimeout(function () { treeTimer = null; renderSceneTree(); }, 120);
  }

  function findNodeByScript(path) {
    let hit = null;
    U.walk(state.nodes, function (n) { if (n.script === path && !hit) hit = n; });
    return hit;
  }

  function findAnyNode(id) {
    return U.find(state.nodes, id) || (state.manifest ? U.find(state.manifest.nodes, id) : null);
  }

  /* ================= 选中 ================= */
  function selectNode(id, shapeId) {
    state.selectedNodeId = id || '';
    state.selectedShapeId = shapeId || '';
    state.viewport.select(state.selectedNodeId, state.selectedShapeId);
    state.inspector.select(state.selectedNodeId, state.selectedShapeId);
    renderSceneTree();
    syncStatus();
  }

  function syncStatus() {
    const n = state.selectedNodeId ? U.find(state.nodes, state.selectedNodeId) : null;
    const el = $('stActor');
    if (!el) return;
    if (!n) { el.textContent = '未选中节点'; return; }
    el.textContent = '节点：' + U.pathOf(state.nodes, n.id);
  }

  /* ================= 保存节点改动 ================= */
  function sendUpdate(node) {
    if (!state.project || !node) return Promise.resolve();
    const body = sceneTarget();
    body.op = 'update';
    body.nodeId = node.id;
    body.node = U.nodePayload(node);
    return GGS.api.post('/api/node', body).then(function (r) {
      if (r && r.error) { GGS.toast(r.error, 'err'); return; }
      if (r && r.manifest) {
        // 只取脚本绑定表这类边缘信息，节点树以本地为准
        state.manifest.files = r.manifest.files || state.manifest.files;
        syncBindActor();
      }
    });
  }

  function queueUpdate(node) {
    if (!node) return;
    if (nodeSaveTimer) clearTimeout(nodeSaveTimer);
    nodeSaveTimer = setTimeout(function () { nodeSaveTimer = null; sendUpdate(node); }, 260);
  }

  function sendShapeUpdate(node, shape) {
    if (!state.project || !node || !shape) return Promise.resolve();
    const body = sceneTarget();
    body.op = 'shape';
    body.nodeId = node.id;
    body.shapeOp = 'update';
    body.shapeId = shape.id;
    body.shape = U.shapePayload(shape);
    const r = GGS.api.post('/api/node', body);
    state.viewport.draw();
    return r;
  }

  // 结构变化（增删节点/换父/碰撞箱增删）后，用服务器返回的树覆盖本地
  function structOp(body, opts) {
    const target = sceneTarget();
    Object.keys(body).forEach(function (k) { target[k] = body[k]; });
    return GGS.api.post('/api/node', target).then(function (r) {
      if (!r || r.error) { GGS.toast((r && r.error) || '操作失败', 'err'); return null; }
      if (r.manifest) {
        state.manifest = r.manifest;
        state.scenes = r.manifest.sceneNames || state.scenes;
      }
      state.nodes = state.editScene ? (r.nodes || []) : ((state.manifest && state.manifest.nodes) || []);
      if (opts && opts.selectId) {
        state.selectedNodeId = U.find(state.nodes, opts.selectId) ? opts.selectId : '';
        state.selectedShapeId = opts.shapeId || '';
      } else if (state.selectedNodeId && !U.find(state.nodes, state.selectedNodeId)) {
        state.selectedNodeId = '';
        state.selectedShapeId = '';
      }
      refreshAll();
      if (opts && opts.after) opts.after(r);
      return r;
    });
  }

  /* ================= 节点增删改 ================= */
  function nodeNew(parentId, presetType) {
    if (!state.project) return;
    const imgs = state.files.filter(function (f) { return f.kind === 'image'; });
    const imgOpts = ['<option value="">（无图片）</option>'].concat(imgs.map(function (f) {
      return '<option value="' + GGS.escape(f.path) + '">' + GGS.escape(f.path) + '</option>';
    })).join('');
    const keep = function (t) {
      if (presetType) return t.k === presetType;
      return false;
    };
    const typeOpts = U.TYPES.map(function (t) {
      const sel = presetType ? keep(t) : (t.k === 'actor');
      return '<option value="' + t.k + '"' + (sel ? ' selected' : '') + '>' + t.label + '（' + t.k + '）</option>';
    }).join('');
    const parent = parentId ? U.find(state.nodes, parentId) : null;
    const scripts = (state.manifest.files || []).map(function (f) { return f.path; });
    const scrOpts = ['<option value="">（不绑定脚本）</option>'].concat(scripts.map(function (p) {
      return '<option value="' + GGS.escape(p) + '">' + GGS.escape(p) + '</option>';
    })).join('');

    GGS.modal('新建节点',
      '<p>所有东西都是节点，角色只是 type=actor 的那种。' +
      (parent ? '会挂在「' + GGS.escape(parent.name) + '」下面。' : '会挂在根节点下。') + '</p>' +
      '<input type="text" id="ndName" placeholder="player">' +
      '<div class="field"><label>类型</label><select id="ndType">' + typeOpts + '</select></div>' +
      '<div class="field"><label>图片</label><select id="ndImg">' + imgOpts + '</select></div>' +
      '<div class="field"><label>脚本</label><select id="ndScr">' + scrOpts + '</select></div>',
      function (host) {
        const name = host.querySelector('#ndName').value.trim();
        if (!name) { GGS.toast('节点名不能为空', 'err'); return false; }
        const type = host.querySelector('#ndType').value;
        const image = host.querySelector('#ndImg').value;
        const script = host.querySelector('#ndScr').value;
        const w = state.viewport.world.w / 2;
        const h = state.viewport.world.h / 2;
        structOp({
          op: 'add',
          parentId: parentId || '',
          node: {
            name: name, type: type, image: image, script: script,
            x: Math.round(w), y: Math.round(h),
            w: type === 'area' ? 120 : (type === 'shape' ? 32 : 0),
            h: type === 'area' ? 80 : (type === 'shape' ? 16 : 0),
            body: type === 'area' ? 'area' : '',
            text: type === 'label' ? '文字' : '',
            kind: type === 'shape' ? 'rect' : undefined,
            solid: type === 'shape' ? true : undefined,
            trigger: type === 'shape' ? false : undefined,
            enabled: type === 'shape' ? true : undefined,
            layer: type === 'shape' ? 1 : undefined,
            mask: type === 'shape' ? 2147483647 : undefined
          }
        }, {
          after: function (r) { if (r.id) selectNode(r.id, ''); }
        });
      }, '创建');
    const h2 = $('modalHost');
    if (imgs.length) h2.querySelector('#ndImg').value = imgs[0].path;
  }

  function openRenameNode(node) {
    GGS.modal('重命名节点', '<p>改名后脚本绑定会自动跟着走。</p>' +
      '<input type="text" id="rnName" value="' + GGS.escape(node.name) + '">',
      function (host) {
        const v = host.querySelector('#rnName').value.trim();
        if (!v) return false;
        node.name = v;
        sendUpdate(node);
        renderSceneTree();
        state.inspector.render();
      }, '改名');
  }

  function nodeDelete(node) {
    if (!node) return;
    GGS.modal('删除节点', '<p>确定删除「' + GGS.escape(node.name) + '」吗？' +
      ((node.children || []).length ? '它的 ' + node.children.length + ' 个子节点会一起删除。' : '') +
      '<br>脚本文件不会被删除。</p>',
      function () {
        structOp({ op: 'delete', nodeId: node.id });
        GGS.toast('已删除', 'ok');
      }, '删除');
  }

  function nodeDuplicate(node) {
    if (!node) return;
    structOp({ op: 'duplicate', nodeId: node.id }, {
      after: function (r) { if (r.id) selectNode(r.id, ''); }
    });
    GGS.toast('已复制节点', 'ok', 1000);
  }

  function nodeReparent(id, parentId) {
    if (!state.project) return;
    if (id === parentId) return;
    const node = U.find(state.nodes, id);
    const parent = parentId ? U.find(state.nodes, parentId) : null;
    if (node && parent && U.isSelfOrDescendant(node, parent)) {
      GGS.toast('不能把节点挂到它自己的子节点下', 'err');
      return;
    }
    structOp({ op: 'reparent', nodeId: id, parentId: parentId || '' }, {
      after: function () { renderSceneTree(); }
    });
  }

  function nodeContextMenu(x, y, id) {
    const node = U.find(state.nodes, id);
    if (!node) return;
    const items = [
      ['添加子节点…', function () { nodeNew(id); }],
      ['复制节点', function () { nodeDuplicate(node); }],
      ['重命名…', function () { openRenameNode(node); }],
      ['-'],
      ['加矩形碰撞箱', function () { shapeAdd(node, 'rect'); }],
      ['加圆形碰撞箱', function () { shapeAdd(node, 'circle'); }],
      ['-'],
      ['打开脚本', function () {
        if (node.script) openFile(node.script);
        else GGS.toast('这个节点还没有绑定脚本', 'err');
      }],
      ['挂到根节点', function () { nodeReparent(id, ''); }],
      ['-'],
      ['删除节点', function () { nodeDelete(node); }]
    ];
    showPopupMenu(x, y, items);
  }

  function showPopupMenu(x, y, items) {
    const layer = $('menuLayer');
    layer.classList.remove('hidden');
    layer.innerHTML = '<div class="menu-pop" style="left:' + x + 'px;top:' + y + 'px">' +
      items.map(function (it, i) {
        if (it[0] === '-') return '<div class="msep"></div>';
        return '<div class="mi" data-i="' + i + '"><span>' + GGS.escape(it[0]) + '</span></div>';
      }).join('') + '</div>';
    Array.prototype.forEach.call(layer.querySelectorAll('.mi'), function (mi) {
      mi.onclick = function () {
        const it = items[parseInt(mi.getAttribute('data-i'), 10)];
        layer.classList.add('hidden');
        layer.innerHTML = '';
        if (it && it[1]) it[1]();
      };
    });
    layer.onclick = function () { layer.classList.add('hidden'); layer.innerHTML = ''; };
    const close = function (e) {
      if (layer.contains(e.target)) return;
      layer.classList.add('hidden');
      layer.innerHTML = '';
      document.removeEventListener('mousedown', close);
    };
    setTimeout(function () { document.addEventListener('mousedown', close); }, 0);
  }

  /* ================= 碰撞箱 ================= */
  function shapeAdd(node, kind) {
    if (!node) return;
    const size = U.sizeOf(node, null);
    const shape = {
      name: (node.shapes || []).length ? 'box' + ((node.shapes || []).length + 1) : 'body',
      kind: kind,
      w: Math.max(8, Math.round(size.w)), h: Math.max(8, Math.round(size.h)),
      r: Math.max(4, Math.round(Math.min(size.w, size.h) / 2)),
      solid: node.type !== 'area',
      trigger: node.type === 'area'
    };
    structOp({ op: 'shape', nodeId: node.id, shapeOp: 'add', shape: shape }, {
      selectId: node.id,
      after: function (r) { if (r.shapeId) selectNode(node.id, r.shapeId); }
    });
  }

  function shapeDelete(node, shape) {
    if (!node || !shape) return;
    structOp({ op: 'shape', nodeId: node.id, shapeOp: 'delete', shapeId: shape.id }, {
      selectId: node.id,
      after: function () { state.selectedShapeId = ''; }
    });
  }

  /* ================= 文件树 ================= */
  function renderFileTree() {
    const host = $('fileTree');
    const groups = { text: '脚本 / 文本', image: '图片', audio: '音频', other: '其它' };
    let html = '';
    Object.keys(groups).forEach(function (k) {
      const items = state.files.filter(function (f) { return f.kind === k; });
      if (!items.length) return;
      html += '<div class="tgroup">' + groups[k] + '（' + items.length + '）</div>';
      items.forEach(function (f) {
        const icon = k === 'image'
          ? '<img class="ico" src="/api/file?project=' + encodeURIComponent(state.project) + '&path=' + encodeURIComponent(f.path) + '">'
          : '<svg class="ico" viewBox="0 0 24 24"><path d="M6 3h8l4 4v14H6z" fill="none" stroke="currentColor" stroke-width="1.6"/></svg>';
        html += '<div class="tnode' + (state.activeTab === f.path ? ' active' : '') + '" data-file="' + GGS.escape(f.path) + '">' +
          icon + '<span>' + GGS.escape(f.name) + '</span>' +
          '<span class="sub">' + (f.size > 1024 ? Math.round(f.size / 1024) + 'k' : f.size + 'B') + '</span></div>';
      });
    });
    host.innerHTML = html || '<div class="tnode" style="color:#6f7889;cursor:default">项目是空的</div>';
    Array.prototype.forEach.call(host.querySelectorAll('[data-file]'), function (el) {
      el.onclick = function () {
        const p = el.getAttribute('data-file');
        if (/\.(png|bmp|tga|jpg|jpeg|gif)$/i.test(p)) insertAssetRef(p);
        else openFile(p);
      };
    });
  }

  function insertAssetRef(path) {
    if (state.activeTab === 'viewport') {
      // 直接在场景里用这张图建一个角色节点
      const w = state.viewport.world.w / 2, h = state.viewport.world.h / 2;
      let name = path.split('/').pop().replace(/\.[^.]+$/, '');
      if (!name) name = 'sprite';
      structOp({
        op: 'add',
        parentId: state.selectedNodeId || '',
        node: { name: name, type: 'actor', image: path, x: Math.round(w), y: Math.round(h) }
      }, { after: function (r) { if (r.id) selectNode(r.id, ''); } });
      return;
    }
    const ext = path.split('.').pop().toLowerCase();
    state.code.insert(ext === 'wav' ? 'sound("' + path + '");' : 'image("' + path + '", 200, 200);');
  }

  /* ================= 标签 ================= */
  function renderTabs() {
    const bar = $('tabbar');
    Array.prototype.forEach.call(bar.querySelectorAll('.ctab:not([data-tab=viewport])'), function (el) { el.remove(); });
    const spacer = bar.querySelector('.spacer');
    state.tabs.forEach(function (t) {
      const el = document.createElement('div');
      el.className = 'ctab' + (state.activeTab === t.path ? ' active' : '');
      el.setAttribute('data-tab', t.path);
      const name = t.path.split('/').pop();
      el.innerHTML = '<span>' + GGS.escape(t.path === 'project.json' ? '项目设置' : name) + '</span>' +
        (t.dirty ? '<span class="dirty"></span>' : '') +
        '<span class="x">×</span>';
      el.onclick = function (e) {
        if (e.target.classList.contains('x')) { closeTab(t.path); return; }
        activateTab(t.path);
      };
      bar.insertBefore(el, spacer);
    });
    const vpTab = bar.querySelector('[data-tab=viewport]');
    if (vpTab) vpTab.classList.toggle('active', state.activeTab === 'viewport');
  }

  function openFile(path, silent) {
    const exist = state.tabs.filter(function (t) { return t.path === path; })[0];
    if (exist) { if (!silent) activateTab(path); else renderTabs(); return; }
    GGS.api.get('/api/file?project=' + encodeURIComponent(state.project) + '&path=' + encodeURIComponent(path))
      .then(function (res) {
        if (res.error) { GGS.toast(res.error, 'err'); return; }
        state.tabs.push({ path: path, content: res.content || '', dirty: false, mode: 'code' });
        if (silent) renderTabs(); else activateTab(path);
      });
  }

  function activateTab(path) {
    state.activeTab = path;
    renderTabs();
    renderSceneTree();
    if (path === 'viewport') { showView('viewport'); return; }
    const t = state.tabs.filter(function (x) { return x.path === path; })[0];
    if (!t) { showView('viewport'); state.activeTab = 'viewport'; return; }
    showView('script');
    state.code.setValue(t.content, true);
    $('stFile').textContent = t.path;
    setMode(t.mode || 'code', true);
    syncBindActor();
    checkSyntax(true);
  }

  function closeTab(path) {
    state.tabs = state.tabs.filter(function (t) { return t.path !== path; });
    if (state.activeTab === path) {
      state.activeTab = state.tabs.length ? state.tabs[state.tabs.length - 1].path : 'viewport';
      activateTab(state.activeTab);
    }
    renderTabs();
  }

  function showView(which) {
    $('viewViewport').classList.toggle('hidden', which !== 'viewport');
    $('viewScript').classList.toggle('hidden', which !== 'script');
    if (which === 'viewport') {
      state.activeTab = 'viewport';
      renderTabs();
      state.viewport.resize();
    } else {
      state.code.layout();
    }
  }

  function setMode(mode, silent) {
    const t = activeTabData();
    if (t) t.mode = mode;
    Array.prototype.forEach.call($('modeSeg').querySelectorAll('button'), function (b) {
      b.classList.toggle('on', b.getAttribute('data-mode') === mode);
    });
    const showCode = mode === 'code' || mode === 'split';
    const showBlocks = mode === 'blocks' || mode === 'split';
    $('monacoHost').style.display = showCode ? '' : 'none';
    $('blocklyHost').style.display = showBlocks ? 'flex' : 'none';
    $('splitE').style.display = mode === 'split' ? '' : 'none';
    if (showBlocks) {
      setTimeout(function () {
        if (state.blockly) state.blockly.resize();
        if (!silent) refreshBlocks(true);
        else markBlocksStale();
      }, 30);
    } else {
      state.code.layout();
    }
  }

  function activeTabData() {
    if (state.activeTab === 'viewport') return null;
    return state.tabs.filter(function (t) { return t.path === state.activeTab; })[0] || null;
  }

  /* ================= 代码 ↔ 积木 ================= */
  let blocksStale = true;
  function markBlocksStale() { blocksStale = true; }

  function onCodeChange(text) {
    const t = activeTabData();
    if (!t) return;
    t.content = text;
    if (!t.dirty) { t.dirty = true; renderTabs(); }
    markBlocksStale();
    if (saveTimer) clearTimeout(saveTimer);
    saveTimer = setTimeout(saveActive, 900);
    if (astTimer) clearTimeout(astTimer);
    astTimer = setTimeout(function () {
      const blocksVisible = $('blocklyHost').style.display !== 'none';
      if (blocksVisible && blocksStale) refreshBlocks(false);
      checkSyntax(true);
    }, 900);
  }

  function onBlocksCode(code) {
    const t = activeTabData();
    if (!t) return;
    if (code === t.content) return;
    t.content = code;
    t.dirty = true;
    renderTabs();
    state.code.setValue(code, true);
    if (saveTimer) clearTimeout(saveTimer);
    saveTimer = setTimeout(saveActive, 900);
    if (checkTimer) clearTimeout(checkTimer);
    checkTimer = setTimeout(function () { checkSyntax(true); }, 700);
  }

  function refreshBlocks(force) {
    const t = activeTabData();
    if (!t || !state.blockly) return;
    const seq = t.path;
    GGS.api.get('/api/ast?project=' + encodeURIComponent(state.project) + '&path=' + encodeURIComponent(t.path))
      .then(function (r) {
        if (state.activeTab !== seq) return;
        const ast = (r && r.k) ? r : null;
        state.blockly.load(ast, t.content);
        blocksStale = false;
        const names = ast ? (ast.kids || []).filter(function (x) { return x.k === 'Func'; })
          .map(function (x) { return x.v; }) : [];
        const vars = extractVars(t.content);
        $('scriptState').textContent = ast
          ? (names.length + ' 个函数 · ' + vars.length + ' 个变量')
          : '语法有错，积木暂时无法生成';
      })
      .catch(function () {});
  }

  function extractVars(src) {
    const out = [];
    const re = /\b(?:let|const)\s+([A-Za-z_\u0080-\uffff][\w\u0080-\uffff]*)/g;
    let m;
    while ((m = re.exec(src))) if (out.indexOf(m[1]) < 0) out.push(m[1]);
    return out;
  }

  /* ================= 保存 / 检查 ================= */
  function saveActive() {
    const t = activeTabData();
    if (!t || !state.project) return Promise.resolve();
    return GGS.api.post('/api/save', {
      project: state.project, path: t.path, content: t.content
    }).then(function () {
      t.dirty = false;
      renderTabs();
    });
  }

  function checkSyntax(quiet) {
    const t = activeTabData();
    if (!t) return;
    GGS.api.get('/api/check?project=' + encodeURIComponent(state.project) + '&path=' + encodeURIComponent(t.path))
      .then(function (r) {
        const st = $('stCheck');
        if (r.ok) {
          st.textContent = '语法正常';
          st.className = 'ok';
          state.code.setErrorLine(0);
          $('problemBody').innerHTML = '<div class="ln-info">✓ 编译通过，没有发现问题</div>';
        } else {
          const msg = r.message || '未知错误';
          st.textContent = '有错误';
          st.className = 'bad';
          const m = /第\s*(\d+)\s*行/.exec(msg);
          state.code.setErrorLine(m ? parseInt(m[1], 10) : 0);
          $('problemBody').innerHTML = '<div class="ln-err">' + GGS.escape(msg) + '</div>';
          if (!quiet) GGS.toast(msg, 'err', 4000);
        }
      });
  }

  /* ================= 脚本 ↔ 节点绑定 ================= */
  function syncBindActor() {
    const sel = $('bindActor');
    const t = activeTabData();
    if (!sel) return;
    const opts = ['<option value="">（不绑定）</option>'];
    (function walk(list, depth) {
      (list || []).forEach(function (n) {
        opts.push('<option value="' + GGS.escape(n.id) + '">' +
          new Array(depth + 1).join('· ') + GGS.escape(n.name || n.type) + '</option>');
        walk(n.children, depth + 1);
      });
    })((state.manifest && state.manifest.nodes) || [], 0);
    sel.innerHTML = opts.join('');
    if (!t) return;
    const owner = findNodeByScript(t.path);
    sel.value = owner ? owner.id : '';
  }

  function bindActorToFile(nodeId) {
    const t = activeTabData();
    if (!t || !state.manifest) return;
    const nodes = state.manifest.nodes || [];
    const prev = (function () {
      let hit = null;
      U.walk(nodes, function (n) { if (n.script === t.path && !hit) hit = n; });
      return hit;
    })();
    if (prev && prev.id !== nodeId) prev.script = '';
    const node = nodeId ? U.find(nodes, nodeId) : null;
    if (node) node.script = t.path;

    const files = state.manifest.files || [];
    let ref = files.filter(function (f) { return f.path === t.path; })[0];
    if (!ref) { ref = { path: t.path, actor: '', bc: '' }; files.push(ref); }
    // 这个文件已经绑了多个节点（files[].actors）：并进去，别把整组覆盖掉
    if (ref.actors && ref.actors.length) {
      const nm = node ? (node.name || '') : '';
      if (nm && ref.actors.indexOf(nm) < 0) ref.actors.push(nm);
      ref.actor = '';
    } else {
      ref.actor = node ? (node.name || '') : '';
    }
    GGS.api.post('/api/manifest', { project: state.project, manifest: state.manifest })
      .then(function () { reloadManifest().then(function () { reloadFiles(); }); });
  }

  /* ================= 新建项目 / 脚本 / 场景 ================= */
  function newScript() {
    GGS.modal('新建脚本', '<p>文件名（自动加 .ggs）</p><input type="text" id="sfName" value="enemy">',
      function (host) {
        let n = host.querySelector('#sfName').value.trim();
        if (!n) return false;
        if (!/\.ggs$/.test(n)) n += '.ggs';
        GGS.api.post('/api/newfile', {
          project: state.project, path: n,
          content: '// ' + n + '\nsetup() {\n}\n\nloop() {\n}\n'
        }).then(function (r) {
          if (r.error) { GGS.toast(r.error, 'err'); return; }
          reloadManifest();
          reloadFiles().then(function () { openFile(n); });
        });
      });
  }

  function newScene() {
    GGS.modal('新建场景', '<p>场景存成 <code>scenes/名字.scene</code>，可以在脚本里用 changeScene("名字") 跳过去。</p>' +
      '<input type="text" id="scName" placeholder="level1">' +
      '<div class="field"><label>从当前复制</label><input type="checkbox" id="scCopy"></div>',
      function (host) {
        let n = host.querySelector('#scName').value.trim();
        if (!n) { GGS.toast('场景名不能为空', 'err'); return false; }
        n = n.replace(/\.scene$/i, '');
        const copy = host.querySelector('#scCopy').checked;
        GGS.api.post('/api/scene', {
          project: state.project, name: n, op: 'create',
          scene: copy ? { nodes: JSON.parse(JSON.stringify(state.nodes)) } : { nodes: [] }
        }).then(function (r) {
          if (r.error) { GGS.toast(r.error, 'err'); return; }
          reloadScenes().then(function () { openScene(n); });
          GGS.toast('场景已创建', 'ok');
        });
      }, '创建');
  }

  function sceneOps(x, y) {
    const name = state.editScene;
    const items = [
      ['新建场景…', newScene],
      ['-'],
      ['复制当前场景为…', function () {
        if (!name) { GGS.toast('先切到一个场景文件', 'err'); return; }
        GGS.modal('复制场景', '<input type="text" id="cpName" value="' + GGS.escape(name) + '2">', function (host) {
          const nn = host.querySelector('#cpName').value.trim().replace(/\.scene$/i, '');
          if (!nn) return false;
          GGS.api.post('/api/scene', { project: state.project, name: nn, op: 'duplicate', from: name })
            .then(function (r) {
              if (r.error) { GGS.toast(r.error, 'err'); return; }
              reloadScenes().then(function () { openScene(nn); });
            });
        }, '复制');
      }],
      ['重命名场景…', function () {
        if (!name) { GGS.toast('先切到一个场景文件', 'err'); return; }
        GGS.modal('重命名场景', '<input type="text" id="rnName" value="' + GGS.escape(name) + '">', function (host) {
          const nn = host.querySelector('#rnName').value.trim().replace(/\.scene$/i, '');
          if (!nn || nn === name) return false;
          GGS.api.post('/api/scene', { project: state.project, name: nn, op: 'rename', from: name })
            .then(function (r) {
              if (r.error) { GGS.toast(r.error, 'err'); return; }
              reloadScenes().then(function () { openScene(nn); });
            });
        }, '改名');
      }],
      ['删除场景', function () {
        if (!name) { GGS.toast('先切到一个场景文件', 'err'); return; }
        GGS.modal('删除场景', '<p>确定删除 ' + GGS.escape(name) + '.scene 吗？</p>', function () {
          GGS.api.post('/api/scene', { project: state.project, name: name, op: 'delete' })
            .then(function () { reloadScenes().then(function () { openScene(''); }); });
        }, '删除');
      }],
      ['-'],
      ['设为启动场景', function () {
        if (!name) { GGS.toast('先切到一个场景文件', 'err'); return; }
        setStartScene(name);
      }],
      ['取消启动场景', function () { setStartScene(''); }],
      ['-'],
      ['打开场景文件', function () {
        if (name) openFile('scenes/' + name + '.scene');
      }]
    ];
    showPopupMenu(x, y, items);
  }

  function setStartScene(name) {
    GGS.api.get('/api/manifest?project=' + encodeURIComponent(state.project)).then(function (m) {
      if (!m || m.error) return;
      m.startScene = name;
      GGS.api.post('/api/manifest', { project: state.project, manifest: m }).then(function (r) {
        if (r.error) { GGS.toast(r.error, 'err'); return; }
        if (state.manifest) state.manifest.startScene = name;
        renderSceneBar();
        GGS.toast(name ? ('启动场景：' + name) : '已取消启动场景', 'ok');
      });
    });
  }

  /* 文件夹选择器：path 空 = 列盘符，否则列子文件夹。
     双击进入文件夹，进到目标文件夹后点右下角按钮确认。 */
  function folderPicker(start, onPick, title, okText) {
    const m = GGS.modal(title || '选择文件夹',
      '<div class="fsp-bar">' +
        '<button class="mini" id="fspUp" title="上一级">↑</button>' +
        '<input type="text" id="fspPath" spellcheck="false" placeholder="粘贴一个路径，或从下面点进去">' +
        '<button class="mini" id="fspGo">转到</button>' +
      '</div>' +
      '<div class="fsp-list" id="fspList"><div class="insp-empty">读取中…</div></div>' +
      '<div class="insp-hint">双击文件夹进入；进到你要的那个文件夹后，点下面的「' +
        GGS.escape(okText || '用这个文件夹') + '」。</div>',
      function (host) {
        const p = (host.querySelector('#fspPath').value || '').trim();
        if (!p) { GGS.toast('先选一个文件夹', 'err'); return false; }
        // 先关掉自己，再交给调用方 —— 调用方可能马上弹出下一个窗
        // （modal 的默认收尾会清空 modalHost，会把新窗一起清掉）
        m.close();
        onPick(p);
        return false;
      }, okText || '用这个文件夹');

    const host = m.host;
    const listEl = host.querySelector('#fspList');
    const pathEl = host.querySelector('#fspPath');
    if (start) pathEl.value = start;

    function bind() {
      Array.prototype.forEach.call(listEl.querySelectorAll('.fsp-row'), function (row) {
        row.ondblclick = function () { load(row.getAttribute('data-p')); };
        row.onclick = function () {
          Array.prototype.forEach.call(listEl.querySelectorAll('.fsp-row'), function (r) { r.classList.remove('sel'); });
          row.classList.add('sel');
          if (row.getAttribute('data-pick') === '1') onPick(row.getAttribute('data-p'));
        };
      });
    }

    function renderDrives(drives) {
      cur = '';
      pathEl.value = '';
      listEl.innerHTML = drives.map(function (d) {
        return '<div class="fsp-row" data-p="' + GGS.escape(d.path) + '">' +
          '<span class="fsp-name">' + GGS.escape(d.name) + '</span></div>';
      }).join('');
      bind();
    }

    let cur = '';

    function load(p) {
      listEl.innerHTML = '<div class="insp-empty">读取中…</div>';
      GGS.api.get('/api/fslist?path=' + encodeURIComponent(p || '')).then(function (r) {
        if (!r || r.error) {
          listEl.innerHTML = '<div class="insp-empty">' + GGS.escape((r && r.error) || '读不了这个目录') + '</div>';
          return;
        }
        if (!p && r.drives) { renderDrives(r.drives); return; }
        cur = r.path;
        pathEl.value = r.path;
        let html = '';
        if (r.parent) {
          html += '<div class="fsp-row up" data-p="' + GGS.escape(r.parent) + '">' +
            '<span class="fsp-name">.. 上一级</span></div>';
        }
        (r.dirs || []).forEach(function (d) {
          html += '<div class="fsp-row' + (d.isProject ? ' isproj' : '') + '" data-p="' + GGS.escape(d.path) + '"' +
            (d.isProject ? ' data-pick="1"' : '') + '>' +
            '<span class="fsp-name">' + GGS.escape(d.name) + '</span>' +
            (d.isProject ? '<span class="fsp-tag">GoGame</span>' : '') + '</div>';
        });
        if (!r.dirs || !r.dirs.length) html += '<div class="insp-empty">这个文件夹里没有子文件夹</div>';
        if (r.isProject) {
          html = '<div class="fsp-row isproj sel" data-p="' + GGS.escape(r.path) + '" data-pick="1">' +
            '<span class="fsp-name">（就是当前这个文件夹）</span><span class="fsp-tag">GoGame</span></div>' + html;
        }
        listEl.innerHTML = html;
        bind();
      });
    }

    host.querySelector('#fspGo').onclick = function () { load(pathEl.value.trim()); };
    host.querySelector('#fspUp').onclick = function () {
      const p = pathEl.value.trim();
      if (!p) return;
      const parts = p.replace(/[\\/]+$/, '').split(/[\\/]/);
      parts.pop();
      let up = parts.join('\\');
      if (up.length <= 2) up = '';
      load(up);
    };
    load(start || '');
  }

  /* 打开磁盘上任意位置的项目 */
  function openProjectFolder() {
    folderPicker('', function (p) {
      GGS.toast('正在打开…');
      GGS.api.post('/api/attach', { path: p }).then(function (r) {
        if (!r || r.error) { GGS.toast((r && r.error) || '打开失败', 'err', 6000); return; }
        loadProjects();
        setTimeout(function () { openProject(r.project); }, 100);
        GGS.toast('已打开 ' + r.path, 'ok', 4000);
      });
    }, '打开哪个项目文件夹', '打开这个项目');
  }

  const npDraft = { name: '', tpl: 'empty', dir: '' };

  function newProject() {
    npDraft.name = '';
    npDraft.tpl = 'empty';
    npDraft.dir = '';
    showNewProject();
  }

  function showNewProject() {
    const m = GGS.modal('新建项目',
      '<p>给项目起个名字，选一个模板：</p><input type="text" id="npName" placeholder="我的游戏">' +
      '<div class="tpl-grid">' +
      '<button class="tpl" data-t="empty"><b>空白</b><span>只有一个窗口</span></button>' +
      '<button class="tpl" data-t="player"><b>角色移动</b><span>方向键控制小人</span></button>' +
      '<button class="tpl" data-t="platform"><b>大世界</b><span>背景滚动</span></button>' +
      '<button class="tpl" data-t="multifile"><b>多脚本</b><span>每个文件管一个角色</span></button>' +
      '</div>' +
      '<div class="field"><label>放在哪个文件夹</label>' +
      '<div class="fsp-bar"><input type="text" id="npDir" spellcheck="false" placeholder="留空 = 编辑器的 projects/">' +
      '<button class="mini" id="npBrowse">浏览…</button></div></div>',
      function (host) {
        const name = host.querySelector('#npName').value.trim();
        const tpl = host.querySelector('.tpl.sel');
        const dir = (host.querySelector('#npDir').value || '').trim();
        if (!name) { GGS.toast('请填写项目名', 'err'); return false; }
        GGS.api.post('/api/newproject', {
          name: name,
          template: tpl ? tpl.getAttribute('data-t') : 'empty',
          dir: dir
        }).then(function (r) {
          if (r.error) { GGS.toast(r.error, 'err'); return; }
          loadProjects();
          setTimeout(function () { openProject(r.name); }, 120);
          GGS.toast('项目已创建', 'ok');
        });
      }, '创建');
    const host = m.host;
    host.querySelector('#npName').value = npDraft.name || ('game' + Math.floor(Math.random() * 900 + 100));
    host.querySelector('#npDir').value = npDraft.dir || '';
    Array.prototype.forEach.call(host.querySelectorAll('.tpl'), function (t) {
      t.onclick = function () {
        Array.prototype.forEach.call(host.querySelectorAll('.tpl'), function (x) { x.classList.remove('sel'); });
        t.classList.add('sel');
      };
      if (t.getAttribute('data-t') === npDraft.tpl) t.classList.add('sel');
    });
    if (!host.querySelector('.tpl.sel')) host.querySelectorAll('.tpl')[0].click();
    host.querySelector('#npBrowse').onclick = function () {
      npDraft.name = host.querySelector('#npName').value.trim();
      const sel = host.querySelector('.tpl.sel');
      npDraft.tpl = sel ? sel.getAttribute('data-t') : 'empty';
      m.close();
      folderPicker(npDraft.dir || '', function (p) {
        npDraft.dir = p;
        showNewProject();
      }, '新项目放在哪个文件夹', '就放这里');
    };
  }

  /* ================= 运行 / 导出 ================= */
  function runProject() {
    if (!state.project) return;
    saveActive().then(function () {
      $('consoleBody').innerHTML = '';
      state.consoleSince = 0;
      GGS.setRunState('正在启动…');
      GGS.consoleWrite('▶ 运行项目 ' + state.project, 'ln-info');
      GGS.api.post('/api/run', { project: state.project }).then(function (r) {
        if (r.error) { GGS.toast(r.error, 'err'); GGS.setRunState('启动失败', 'err'); return; }
        state.running = true;
        GGS.setRunState('运行中', 'on');
        pollConsole();
      });
    });
  }

  function runFile() {
    const t = activeTabData();
    if (!t) { runProject(); return; }
    saveActive().then(function () {
      $('consoleBody').innerHTML = '';
      state.consoleSince = 0;
      GGS.consoleWrite('▶ 只运行 ' + t.path, 'ln-info');
      GGS.api.post('/api/run', { project: state.project, path: t.path, single: true }).then(function (r) {
        if (r.error) { GGS.toast(r.error, 'err'); return; }
        state.running = true;
        GGS.setRunState('运行中', 'on');
        pollConsole();
      });
    });
  }

  function stopRun() {
    GGS.api.post('/api/stop', {}).then(function () {
      state.running = false;
      GGS.setRunState('已停止');
    });
  }

  function pollConsole() {
    if (pollTimer) clearTimeout(pollTimer);
    GGS.api.get('/api/console?since=' + state.consoleSince).then(function (r) {
      if (r.lines && r.lines.length) {
        r.lines.forEach(function (l) {
          let cls = '';
          if (/错误|error|Error|失败/.test(l)) cls = 'ln-err';
          else if (/^OK|成功/.test(l)) cls = 'ln-info';
          GGS.consoleWrite(l, cls);
        });
        state.consoleSince = r.total;
      }
      if (r.running) {
        state.running = true;
        GGS.setRunState('运行中', 'on');
        pollTimer = setTimeout(pollConsole, 350);
      } else if (state.running) {
        state.running = false;
        if (r.exit === 0 || r.exit === null) GGS.setRunState('已结束');
        else {
          GGS.setRunState('异常退出 (' + r.exit + ')', 'err');
          switchBottom('problem');
          checkSyntax(false);
        }
      }
    }).catch(function () { pollTimer = setTimeout(pollConsole, 800); });
  }

  function exportGame(mode) {
    if (!state.project) return;
    saveActive();
    const cslBox = $('ddConsole');
    const consoleOn = cslBox ? cslBox.checked : true;
    GGS.setRunState('正在打包…');
    GGS.toast(mode === 'folder' ? '正在导出文件夹…'
      : (mode === 'ggp' ? '正在导出项目包…'
        : (mode === 'apk' ? '正在打 Android 包（第一次要编译引擎，会慢一些）…' : '正在导出单文件…')),
      undefined, mode === 'apk' ? 6000 : 3000);
    GGS.api.post('/api/export', { project: state.project, mode: mode, console: consoleOn }).then(function (r) {
      GGS.setRunState('就绪');
      switchBottom('out');
      if (r.ok) {
        if (mode === 'folder') {
          GGS.toast('导出成功：' + r.dir + '（' + r.files.length + ' 个文件）', 'ok', 6000);
          GGS.consoleWrite('✓ 已导出文件夹 ' + r.dir + '（exe + game.pak，已加密）', 'ln-info');
        } else if (mode === 'ggp') {
          GGS.toast('导出成功：' + r.file + '（' + (r.size / 1024).toFixed(1) + ' KB）', 'ok', 6000);
          GGS.consoleWrite('✓ 已导出项目包 ' + r.file + '（' + (r.size / 1024).toFixed(1) +
            ' KB，字节码 + 资源已打包）', 'ln-info');
          GGS.consoleWrite('  用 ggplayer.exe 打开它就能玩：ggplayer.exe "' + r.file + '"', 'ln-info');
          GGS.consoleWrite('  换任何平台（Windows / ESP32 移植版）只要实现 GGSPK2 解析器就能跑这份包', 'ln-info');
        } else if (mode === 'apk') {
          GGS.toast('导出成功：' + r.file + '（' + (r.size / 1048576).toFixed(1) + ' MB）', 'ok', 6000);
          GGS.consoleWrite('✓ 已生成 Android 安装包 ' + r.file + '（' + (r.size / 1048576).toFixed(1) + ' MB）', 'ln-info');
          GGS.consoleWrite('  传到手机点开安装即可（调试签名，装之前要在系统里允许「安装未知来源应用」）', 'ln-info');
          GGS.consoleWrite('  单指滑动 = 方向键，单指点按 = 鼠标左键，双指点按 = 空格', 'ln-info');
        } else {
          GGS.toast('导出成功：' + r.file + '（' + (r.size / 1048576).toFixed(1) + ' MB）', 'ok', 6000);
          GGS.consoleWrite('✓ 已导出 ' + r.file + '（' + (r.size / 1048576).toFixed(1) + ' MB，字节码 + 加密' +
            (consoleOn ? '，带控制台' : '，无控制台') + '）', 'ln-info');
        }
      } else {
        GGS.toast('导出失败：' + (r.message || ''), 'err', 6000);
        GGS.consoleWrite('✗ ' + (r.message || '导出失败'), 'ln-err');
      }
    });
  }

  function takeShot() {
    if (!state.project) return;
    saveActive().then(function () {
      const url = '/api/shot?project=' + encodeURIComponent(state.project) + '&t=' + Date.now();
      GGS.toast('正在截取运行画面…');
      fetch(url).then(function (r) {
        if (!r.ok) throw new Error('截图失败');
        return r.blob();
      }).then(function (b) {
        if (shotUrl) URL.revokeObjectURL(shotUrl);
        shotUrl = URL.createObjectURL(b);
        const img = new Image();
        img.onload = function () {
          state.viewport.setScreenshot(img);
          showView('viewport');
          GGS.toast('这是游戏第 30 帧的画面（再点一次可取消）', 'ok', 3000);
        };
        img.src = shotUrl;
      }).catch(function (e) {
        GGS.toast('截图失败：' + e.message, 'err');
      });
    });
  }

  /* ================= 菜单 ================= */
  function menuDefs() {
    return {
      file: [
        ['新建项目…', newProject],
        ['打开磁盘上的项目…', openProjectFolder],
        ['新建脚本…', newScript],
        ['新建节点…', function () { nodeNew(state.selectedNodeId || ''); }],
        ['新建场景…', newScene],
        ['-'],
        ['保存', function () { saveActive().then(function () { GGS.toast('已保存', 'ok', 900); }); }, 'Ctrl+S'],
        ['打开项目文件夹', function () { GGS.api.post('/api/openfolder', { project: state.project }); }],
        ['-'],
        ['关闭当前标签', function () { if (state.activeTab !== 'viewport') closeTab(state.activeTab); }]
      ],
      edit: [
        ['撤销', function () { state.code.editor && state.code.editor.trigger('menu', 'undo', null); }, 'Ctrl+Z'],
        ['重做', function () { state.code.editor && state.code.editor.trigger('menu', 'redo', null); }, 'Ctrl+Y'],
        ['-'],
        ['查找', function () { state.code.editor && state.code.editor.trigger('menu', 'actions.find', null); }, 'Ctrl+F'],
        ['格式化（按缩进重排）', formatCode]
      ],
      project: [
        ['新建节点…', function () { nodeNew(state.selectedNodeId || ''); }],
        ['新建脚本…', newScript],
        ['新建场景…', newScene],
        ['-'],
        ['复制选中节点', function () {
          const n = state.selectedNodeId ? U.find(state.nodes, state.selectedNodeId) : null;
          if (n) nodeDuplicate(n);
        }, 'Ctrl+D'],
        ['删除选中节点', function () {
          const n = state.selectedNodeId ? U.find(state.nodes, state.selectedNodeId) : null;
          if (n) nodeDelete(n);
        }, 'Del'],
        ['-'],
        ['刷新项目', function () { openProject(state.project); }],
        ['导出单文件 exe', function () { exportGame('single'); }],
        ['导出文件夹', function () { exportGame('folder'); }]
      ],
      run: [
        ['运行项目', runProject, 'F5'],
        ['只运行当前脚本', runFile, 'Ctrl+F5'],
        ['停止', stopRun],
        ['-'],
        ['预览截图到视口', takeShot],
        ['检查语法', function () { checkSyntax(false); switchBottom('problem'); }]
      ],
      help: [
        ['帮助面板', function () { switchBottom('help'); }],
        ['函数库', function () { switchBottom('assets'); }],
        ['-'],
        ['关于 GoGame Studio', function () {
          GGS.modal('关于', '<p>GoGame Studio 2.0</p><p>节点树引擎 + 多碰撞箱 + 物理求解 + 场景文件。</p>' +
            '<p>引擎：C++11，无第三方依赖；编辑器：Python 标准库 + 原生前端。</p>', null, '知道了');
        }]
      ]
    };
  }

  function initMenus() {
    const layer = $('menuLayer');
    Array.prototype.forEach.call(document.querySelectorAll('.menu'), function (btn) {
      btn.onclick = function (e) {
        e.stopPropagation();
        const key = btn.getAttribute('data-menu');
        const defs = menuDefs()[key] || [];
        const rect = btn.getBoundingClientRect();
        layer.classList.remove('hidden');
        layer.innerHTML = '<div class="menu-pop" style="left:' + rect.left + 'px;top:' + (rect.bottom + 4) + 'px">' +
          defs.map(function (d, i) {
            if (d[0] === '-') return '<div class="msep"></div>';
            return '<div class="mi" data-i="' + i + '"><span>' + d[0] + '</span><em>' + (d[2] || '') + '</em></div>';
          }).join('') + '</div>';
        Array.prototype.forEach.call(layer.querySelectorAll('.mi'), function (mi) {
          mi.onclick = function () {
            const d = defs[parseInt(mi.getAttribute('data-i'), 10)];
            layer.classList.add('hidden');
            layer.innerHTML = '';
            if (d && d[1]) d[1]();
          };
        });
        layer.onclick = function () { layer.classList.add('hidden'); layer.innerHTML = ''; };
      };
    });
  }

  function formatCode() {
    const t = activeTabData();
    if (!t) return;
    let depth = 0;
    const out = [];
    t.content.split('\n').forEach(function (line) {
      const s = line.trim();
      if (!s) { out.push(''); return; }
      if (s.indexOf('}') === 0) depth = Math.max(0, depth - 1);
      out.push('    '.repeat(depth) + s);
      const opens = (s.match(/\{/g) || []).length;
      const closes = (s.match(/\}/g) || []).length;
      depth += opens - closes;
      if (depth < 0) depth = 0;
    });
    const next = out.join('\n');
    t.content = next;
    t.dirty = true;
    state.code.setValue(next, true);
    renderTabs();
    saveActive();
    GGS.toast('已按缩进整理', 'ok', 1200);
  }

  /* ================= 停靠标签 / 按钮 ================= */
  function switchBottom(name) {
    Array.prototype.forEach.call(document.querySelectorAll('#bottomTabs .dt'), function (b) {
      b.classList.toggle('active', b.getAttribute('data-btab') === name);
    });
    ['out', 'problem', 'assets', 'lib', 'git', 'help'].forEach(function (k) {
      const el = $(k + 'View');
      if (el) el.classList.toggle('hidden', k !== name);
    });
    if (name === 'git') global.GGSPanels.refreshGit(state.project);
    if (name === 'help') global.GGSPanels.fillHelp();
  }

  function initDockTabs() {
    Array.prototype.forEach.call(document.querySelectorAll('#bottomTabs .dt'), function (b) {
      b.onclick = function () { switchBottom(b.getAttribute('data-btab')); };
    });
    Array.prototype.forEach.call(document.querySelectorAll('#leftTabs .dt'), function (b) {
      b.onclick = function () {
        Array.prototype.forEach.call(document.querySelectorAll('#leftTabs .dt'), function (x) {
          x.classList.toggle('active', x === b);
        });
        const k = b.getAttribute('data-ltab');
        $('sceneView').classList.toggle('hidden', k !== 'scene');
        $('filesView').classList.toggle('hidden', k !== 'files');
      };
    });
    const vp = document.querySelector('[data-tab=viewport]');
    if (vp) {
      vp.onclick = function () {
        state.activeTab = 'viewport';
        renderTabs();
        showView('viewport');
      };
    }
    Array.prototype.forEach.call($('modeSeg').querySelectorAll('button'), function (b) {
      b.onclick = function () { setMode(b.getAttribute('data-mode')); };
    });
    $('bindActor').onchange = function () { bindActorToFile(this.value); };
  }

  function initButtons() {
    $('btnRun').onclick = runProject;
    $('btnRunFile').onclick = runFile;
    $('btnStop').onclick = stopRun;
    $('btnCheck').onclick = function () { checkSyntax(false); switchBottom('problem'); };
    $('btnShot').onclick = takeShot;
    $('btnFolder').onclick = function () { GGS.api.post('/api/openfolder', { project: state.project }); };
    $('btnClearOut').onclick = function () { $('consoleBody').innerHTML = ''; state.consoleSince = 0; };
    $('btnNewProject').onclick = newProject;
    if ($('btnOpenProject')) $('btnOpenProject').onclick = openProjectFolder;
    $('btnNewFile').onclick = newScript;
    $('btnAddNode').onclick = function () { nodeNew(state.selectedNodeId || ''); };
    $('btnAddScript').onclick = newScript;
    $('btnSceneAdd').onclick = newScene;
    $('btnSceneOps').onclick = function (e) {
      e.stopPropagation();
      const r = this.getBoundingClientRect();
      sceneOps(r.left, r.bottom + 4);
    };
    $('sceneSelect').onchange = function () { openScene(this.value); };
    $('btnCloseAllTabs').onclick = function () {
      state.tabs = [];
      state.activeTab = 'viewport';
      renderTabs();
      showView('viewport');
    };
    $('btnBlockReload').onclick = function () { refreshBlocks(true); };
    $('blockSearch').addEventListener('keydown', function (e) {
      if (e.key !== 'Enter' || !state.blockly) return;
      const q = this.value.trim();
      if (!q) return;
      // 顶层散语句是一条链，只看顶层块会漏掉链里的变量声明；改为在所有块里搜
      const found = state.blockly.workspace.getAllBlocks(false).filter(function (b) {
        const hay = ['NAME', 'TEXT', 'CODE', 'V', 'TARGET', 'ATTR', 'FN']
          .map(function (k) { return b.getFieldValue(k) || ''; }).join(' ').toLowerCase();
        return hay.indexOf(q.toLowerCase()) >= 0;
      })[0];
      if (found) {
        state.blockly.workspace.centerOnBlock(found.id);
        state.blockly.workspace.highlightBlock(found.id);
      } else {
        GGS.toast('没找到包含「' + q + '」的积木', 'err', 1800);
      }
    });
    $('vpGrid').onclick = function () {
      this.classList.toggle('on');
      state.viewport.setGrid(this.classList.contains('on'));
    };
    $('vpShapes').onclick = function () {
      this.classList.toggle('on');
      state.viewport.setShapesVisible(this.classList.contains('on'));
    };
    $('vpFit').onclick = function () {
      state.viewport.setScreenshot(null);
      state.viewport.fit();
    };
    const dd = $('ddExport');
    $('btnExport').onclick = function (e) {
      e.stopPropagation();
      if (!dd.classList.contains('open')) {
        // 从 project.json 读回上次的选择
        GGS.api.get('/api/manifest?project=' + encodeURIComponent(state.project)).then(function (m) {
          const box = $('ddConsole');
          if (box && m) box.checked = (m.console !== false);
        }).catch(function () {});
      }
      dd.classList.toggle('open');
    };
    Array.prototype.forEach.call(dd.querySelectorAll('.dd-item'), function (it) {
      it.onclick = function () {
        dd.classList.remove('open');
        exportGame(it.getAttribute('data-mode'));
      };
    });
    document.addEventListener('click', function () { dd.classList.remove('open'); });

    $('btnUpload').onclick = function () { $('uploadInput').click(); };
    $('uploadInput').onchange = function (e) {
      const files = Array.prototype.slice.call(e.target.files);
      let done = 0;
      files.forEach(function (f) {
        const reader = new FileReader();
        reader.onload = function () {
          const b64 = String(reader.result).split(',')[1];
          GGS.api.post('/api/upload', { project: state.project, path: f.name, data: b64 })
            .then(function () {
              done++;
              if (done === files.length) {
                GGS.reloadProjectFiles().then(function () { GGS.toast('已上传 ' + done + ' 个素材', 'ok'); });
              }
            });
        };
        reader.readAsDataURL(f);
      });
      e.target.value = '';
    };
  }

  /* ================= 分隔条 ================= */
  function initSplitters() {
    function dragV(el, apply) {
      el.addEventListener('mousedown', function (e) {
        e.preventDefault();
        const startX = e.clientX;
        function move(ev) { apply(ev.clientX - startX); }
        function up() {
          document.removeEventListener('mousemove', move);
          document.removeEventListener('mouseup', up);
          state.viewport.resize();
          if (state.blockly) state.blockly.resize();
          state.code.layout();
        }
        document.addEventListener('mousemove', move);
        document.addEventListener('mouseup', up);
      });
    }
    let leftW = 268, rightW = 320;
    dragV($('splitL'), function (dx) {
      const w = Math.max(180, Math.min(500, leftW + dx));
      document.documentElement.style.setProperty('--dock-l', w + 'px');
      $('leftDock').style.width = w + 'px';
    });
    $('splitL').addEventListener('mousedown', function () { leftW = $('leftDock').getBoundingClientRect().width; });
    dragV($('splitR'), function (dx) {
      const w = Math.max(240, Math.min(560, rightW - dx));
      document.documentElement.style.setProperty('--dock-r', w + 'px');
      $('rightDock').style.width = w + 'px';
    });
    $('splitR').addEventListener('mousedown', function () { rightW = $('rightDock').getBoundingClientRect().width; });

    $('splitB').addEventListener('mousedown', function (e) {
      e.preventDefault();
      const startY = e.clientY;
      const startH = $('bottomDock').getBoundingClientRect().height;
      function move(ev) {
        const h = Math.max(80, Math.min(window.innerHeight - 260, startH - (ev.clientY - startY)));
        $('bottomDock').style.height = h + 'px';
      }
      function up() {
        document.removeEventListener('mousemove', move);
        document.removeEventListener('mouseup', up);
        state.viewport.resize();
        state.code.layout();
        if (state.blockly) state.blockly.resize();
      }
      document.addEventListener('mousemove', move);
      document.addEventListener('mouseup', up);
    });

    $('splitE').addEventListener('mousedown', function (e) {
      e.preventDefault();
      const parent = $('editorSplit').getBoundingClientRect();
      function move(ev) {
        const k = Math.max(0.2, Math.min(0.8, (ev.clientX - parent.left) / parent.width));
        $('monacoHost').style.flex = String(k);
        $('blocklyHost').style.flex = String(1 - k);
        state.code.layout();
        if (state.blockly) state.blockly.resize();
      }
      function up() {
        document.removeEventListener('mousemove', move);
        document.removeEventListener('mouseup', up);
      }
      document.addEventListener('mousemove', move);
      document.addEventListener('mouseup', up);
    });
  }

  /* ================= 快捷键 ================= */
  function initShortcuts() {
    document.addEventListener('keydown', function (e) {
      const inEditor = e.target && (e.target.closest('.monaco-editor') ||
        e.target.closest('.blocklyWidgetDiv') || e.target.classList.contains('blocklyHtmlInput') ||
        e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA' || e.target.tagName === 'SELECT');
      if (e.key === 'F5') {
        e.preventDefault();
        if (e.ctrlKey) runFile(); else runProject();
      } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') {
        e.preventDefault();
        saveActive().then(function () { GGS.toast('已保存', 'ok', 900); });
      } else if ((e.ctrlKey || e.metaKey) && e.key === 'Enter' && !inEditor) {
        e.preventDefault();
        runProject();
      } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'd' && !inEditor) {
        e.preventDefault();
        const n = state.selectedNodeId ? U.find(state.nodes, state.selectedNodeId) : null;
        if (n) nodeDuplicate(n);
      } else if ((e.key === 'Delete' || e.key === 'Backspace') && !inEditor && state.selectedNodeId) {
        e.preventDefault();
        const n = U.find(state.nodes, state.selectedNodeId);
        if (n) nodeDelete(n);
      } else if (e.key === 'Escape' && !inEditor) {
        const layer = $('menuLayer');
        layer.classList.add('hidden');
        layer.innerHTML = '';
      }
    });
  }

  function loadSymbols() {
    GGS.api.get('/api/symbols').then(function (list) {
      state.symbols = list || [];
      global.GGSCode.setSymbols(state.symbols);
      global.GGSPanels.initFunctions(state.symbols, function (name) {
        if (state.activeTab === 'viewport') { GGS.toast('先打开一个脚本', 'err'); return; }
        state.code.insert(name + '()');
      });
    });
  }

  // 暴露给其它模块（例如文件树里的“新建节点”）
  GGS.selectNode = selectNode;
  GGS.openScene = openScene;
  GGS.newNode = nodeNew;

  document.addEventListener('DOMContentLoaded', boot);
})(window);
