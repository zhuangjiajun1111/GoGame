/* 检查器：节点属性 + 碰撞箱编辑器 + 层级 + 内嵌场景
   字段直接改在 state.nodes 里的对象上，改完通过回调交给 app.js 存盘。 */
(function (global) {
  const U = global.GGSNode;

  function Inspector(host, opts) {
    this.host = host;
    this.opts = opts || {};
    this.nodes = [];
    this.manifest = null;
    this.files = [];
    this.images = [];
    this.scenes = [];
    this.selectedId = '';
    this.selectedShapeId = '';
    this.sceneName = '';
    this.bindEvents();
  }

  function esc(s) {
    return String(s === undefined || s === null ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  function num(v, d) {
    const n = parseFloat(v);
    return isNaN(n) ? (d === undefined ? 0 : d) : n;
  }

  Inspector.prototype.setContext = function (ctx) {
    this.manifest = ctx.manifest;
    this.files = ctx.files || [];
    this.scenes = ctx.scenes || [];
    this.nodes = ctx.nodes || [];
    this.sceneName = ctx.sceneName || '';
    this.images = (this.files || []).filter(function (f) { return f.kind === 'image'; })
      .map(function (f) { return f.path; });
    this.render();
  };

  Inspector.prototype.setNodes = function (nodes) {
    this.nodes = nodes || [];
    this.render();
  };

  Inspector.prototype.select = function (nodeId, shapeId) {
    this.selectedId = nodeId || '';
    this.selectedShapeId = shapeId || '';
    this.render();
  };

  // 拖动节点时只刷新坐标输入框，避免整块面板重建（那样会打断输入、掉帧）
  Inspector.prototype.syncTransform = function () {
    const node = this.node();
    if (!node) return;
    const host = this.host;
    const xi = host.querySelector('[data-nk=x]');
    const yi = host.querySelector('[data-nk=y]');
    const ai = host.querySelector('[data-nk=angle]');
    if (xi && document.activeElement !== xi) xi.value = Math.round(node.x);
    if (yi && document.activeElement !== yi) yi.value = Math.round(node.y);
    if (ai && document.activeElement !== ai) ai.value = Math.round(node.angle * 10) / 10;
    const ro = host.querySelector('.ro');
    if (ro && ro.parentNode && ro.parentNode.parentNode &&
        ro.parentNode.parentNode.textContent.indexOf('世界坐标') >= 0) {
      const rec = U.index(this.nodes).byId[node.id];
      if (rec) ro.textContent = Math.round(rec.xf.x) + ', ' + Math.round(rec.xf.y);
    }
  };

  Inspector.prototype.node = function () {
    if (!this.selectedId) return null;
    return U.find(this.nodes, this.selectedId);
  };

  Inspector.prototype.bindEvents = function () {
    const self = this;
    const host = this.host;

    host.addEventListener('change', function (e) { self.onField(e, true); });
    host.addEventListener('input', function (e) {
      const el = e.target;
      if (el.tagName === 'INPUT' && el.type === 'checkbox') return;
      self.onField(e, false);
    });
    host.addEventListener('click', function (e) {
      const btn = e.target.closest('[data-act]');
      if (!btn) return;
      const act = btn.getAttribute('data-act');
      const node = self.node();
      if (act === 'openScript' && node) { if (self.opts.onOpenScript) self.opts.onOpenScript(node); }
      else if (act === 'delete' && node) { if (self.opts.onDelete) self.opts.onDelete(node); }
      else if (act === 'duplicate' && node) { if (self.opts.onDuplicate) self.opts.onDuplicate(node); }
      else if (act === 'addChild' && node) { if (self.opts.onAddChild) self.opts.onAddChild(node); }
      else if (act === 'addShapeRect' && node) { if (self.opts.onShapeAdd) self.opts.onShapeAdd(node, 'rect'); }
      else if (act === 'addShapeCircle' && node) { if (self.opts.onShapeAdd) self.opts.onShapeAdd(node, 'circle'); }
      else if (act === 'delShape') {
        const sid = btn.getAttribute('data-sid');
        const sh = (node.shapes || []).filter(function (x) { return x.id === sid; })[0];
        if (sh && self.opts.onShapeDelete) self.opts.onShapeDelete(node, sh);
      } else if (act === 'pick') {
        const id = btn.getAttribute('data-id');
        if (self.opts.onSelect) self.opts.onSelect(id, '');
      } else if (act === 'pickShape') {
        const id = btn.getAttribute('data-id'), sid = btn.getAttribute('data-sid');
        if (self.opts.onSelect) self.opts.onSelect(id, sid);
      } else if (act === 'clearScene' && node) {
        node.scene = '';
        if (self.opts.onChange) self.opts.onChange(node);
        self.render();
      }
    });
  };

  Inspector.prototype.onField = function (e, isChange) {
    const el = e.target;
    const node = this.node();
    if (!node) return;
    const nk = el.getAttribute('data-nk');
    const sk = el.getAttribute('data-sk');
    const sid = el.getAttribute('data-sid');
    const rerender = el.getAttribute('data-rerender') === '1';
    const isBool = el.type === 'checkbox';
    const isNum = el.type === 'number' || el.type === 'range';

    let val;
    if (isBool) val = el.checked;
    else if (isNum) val = num(el.value);
    else val = el.value;

    if (nk) {
      node[nk] = val;
      if (nk === 'name' && !String(val).trim()) node[nk] = 'node';
      if (nk === 'type') {
        if (node[nk] === 'area') {
          (node.shapes || []).forEach(function (s) { s.trigger = true; s.solid = false; });
        }
      }
      if (nk === 'scene' && val) {
        // 换内嵌场景时不重复加子节点，运行时由引擎展开
        node.children = node.children || [];
      }
      if (this.opts.onPreview) this.opts.onPreview();
      if (isChange) {
        if (this.opts.onChange) this.opts.onChange(node);
        if (rerender) this.render();
      }
      return;
    }

    if (sk && sid) {
      const sh = (node.shapes || []).filter(function (x) { return x.id === sid; })[0];
      if (!sh) return;
      sh[sk] = val;
      if (sk === 'kind') {
        if (val === 'circle' && !sh.r) sh.r = Math.max(sh.w, sh.h) / 2 || 16;
        if (val === 'rect' && !sh.w) { sh.w = (sh.r || 16) * 2; sh.h = sh.w; }
      }
      if (this.opts.onPreview) this.opts.onPreview();
      if (isChange) {
        if (this.opts.onShapeChange) this.opts.onShapeChange(node, sh);
        if (rerender) this.render();
      }
    }
  };

  // 拖动碰撞箱时同步它的偏移输入框
  Inspector.prototype.syncShapeInputs = function () {
    const node = this.node();
    if (!node || !this.selectedShapeId) return;
    const sh = (node.shapes || []).filter(function (x) { return x.id === this.selectedShapeId; }, this)[0];
    if (!sh) return;
    const card = this.host.querySelector('[data-card="' + sh.id + '"]');
    if (!card) return;
    ['ox', 'oy'].forEach(function (k) {
      const el = card.querySelector('[data-sk=' + k + ']');
      if (el && document.activeElement !== el) el.value = sh[k];
    });
  };

  /* ---------------- 渲染 ---------------- */
  Inspector.prototype.render = function () {
    const host = this.host;
    const node = this.node();
    if (!node) {
      const total = U.countNodes(this.nodes);
      host.innerHTML = '<div class="insp-empty">' +
        (this.manifest
          ? '没有选中节点。<br>在视口里点一下，或点左侧「场景」里的名字。<br><br>' +
            (this.sceneName ? '当前场景 ' + esc(this.sceneName) + ' 共 ' : '项目根节点树共 ') +
            total + ' 个节点。'
          : '还没有打开项目。') +
        '</div>';
      return;
    }

    const self = this;
    const path = U.pathOf(this.nodes, node.id);
    const parent = U.parentOf(this.nodes, node.id);
    const xf = U.index(this.nodes).byId[node.id];
    const worldXf = xf ? xf.xf : { x: node.x, y: node.y, angle: node.angle, sx: 1, sy: 1 };

    const typeOpts = U.TYPES.map(function (t) {
      return '<option value="' + t.k + '"' + (node.type === t.k ? ' selected' : '') + '>' + t.label + '（' + t.k + '）</option>';
    }).join('');
    const imgOpts = ['<option value="">（无图片）</option>'].concat(this.images.map(function (p) {
      return '<option value="' + esc(p) + '"' + (node.image === p ? ' selected' : '') + '>' + esc(p) + '</option>';
    })).join('');
    const scripts = (this.manifest && this.manifest.files ? this.manifest.files : []).map(function (f) { return f.path; });
    const scrOpts = ['<option value="">（不绑定脚本）</option>'].concat(scripts.map(function (p) {
      return '<option value="' + esc(p) + '"' + (node.script === p ? ' selected' : '') + '>' + esc(p) + '</option>';
    })).join('');
    const bodyOpts = [['', '无（不参与物理）'], ['static', 'static 静态'], ['kinematic', 'kinematic 运动学'],
      ['dynamic', 'dynamic 动态'], ['area', 'area 区域']].map(function (p) {
      return '<option value="' + p[0] + '"' + (node.body === p[0] ? ' selected' : '') + '>' + p[1] + '</option>';
    }).join('');
    const sceneOpts = ['<option value="">（不内嵌场景）</option>'].concat(this.scenes.map(function (s) {
      return '<option value="' + esc(s) + '"' + (node.scene === s ? ' selected' : '') + '>' + esc(s) + '.scene</option>';
    })).join('');

    let html = '';
    html += '<div class="insp-head"><span class="name">' + esc(node.name || '(未命名)') + '</span>' +
      '<span class="tag" style="color:' + U.typeInfo(node.type).color + '">' + esc(U.typeInfo(node.type).label) + '</span></div>';
    html += '<div class="insp-path" title="节点路径">' + esc(path) + '</div>';

    // ---- 基本 ----
    html += '<div class="insp-sub">基本</div>';
    html += rowText('名称', 'name', node.name, '1');
    html += rowSelect('类型', 'type', typeOpts, '1');
    html += rowSelect('图片', 'image', imgOpts, '1');
    html += rowSelect('脚本', 'script', scrOpts, '1');
    html += rowText('标签', 'tag', node.tag, '0', 'player / enemy');

    // ---- 变换 ----
    html += '<div class="insp-sub">变换（相对父节点）</div>';
    html += '<div class="field"><label>局部坐标</label><div class="two">' +
      '<input type="number" data-nk="x" value="' + Math.round(node.x) + '">' +
      '<input type="number" data-nk="y" value="' + Math.round(node.y) + '"></div></div>';
    html += '<div class="field"><label>世界坐标</label><div class="ro">' +
      Math.round(worldXf.x) + ', ' + Math.round(worldXf.y) + '</div></div>';
    html += rowNum('旋转 °', 'angle', node.angle, 1, 1);
    html += rowNum('缩放', 'scale', node.scale || 1, 0.1, 0.1);
    html += rowNum('层级 z', 'z', node.z, 1, 1);
    html += rowNum('透明度', 'alpha', node.alpha, 0.05, 0.1);
    html += '<div class="field"><label>可见</label><input type="checkbox" data-nk="visible"' + (node.visible === false ? '' : ' checked') + '></div>';
    html += '<div class="field"><label>固定屏幕</label><input type="checkbox" data-nk="fixedScreen"' + (node.fixedScreen ? ' checked' : '') + '></div>';

    // ---- 尺寸 ----
    html += '<div class="insp-sub">尺寸（0 = 按图片）</div>';
    html += '<div class="field"><label>宽 / 高</label><div class="two">' +
      '<input type="number" data-nk="w" value="' + Math.round(node.w) + '">' +
      '<input type="number" data-nk="h" value="' + Math.round(node.h) + '"></div></div>';

    // ---- 文字 ----
    if (node.type === 'label') {
      html += '<div class="insp-sub">文字</div>';
      html += rowText('内容', 'text', node.text, '0', '显示的文字');
      html += rowNum('字号', 'textSize', node.textSize || 16, 1, 1);
      html += rowText('颜色', 'textColor', node.textColor, '0', '#ffffff');
    }

    // ---- 物理 ----
    html += '<div class="insp-sub">物理</div>';
    html += rowSelect('物理体', 'body', bodyOpts, '0');
    html += rowNum('质量', 'mass', node.mass, 0.1, 0.1);
    html += rowNum('弹性', 'restitution', node.restitution, 0.05, 0.1);
    html += rowNum('摩擦', 'friction', node.friction, 0.05, 0.1);
    html += rowNum('重力倍率', 'gravityScale', node.gravityScale, 0.1, 0.1);
    html += rowNum('自动移动速度', 'speed', node.speed, 10, 10);

    // ---- 碰撞箱 ----
    const shapes = node.shapes || [];
    html += '<div class="insp-sub">碰撞箱（' + shapes.length + '）</div>';
    html += '<div class="shape-list">';
    if (!shapes.length) {
      html += '<div class="insp-empty" style="padding:2px 4px">还没有碰撞箱。点下面的按钮加一个。</div>';
    }
    shapes.forEach(function (sh, i) {
      html += self.shapeCard(node, sh, i);
    });
    html += '</div>';
    html += '<div class="insp-actions">' +
      '<button class="mini" data-act="addShapeRect">+ 矩形箱</button>' +
      '<button class="mini" data-act="addShapeCircle">+ 圆形箱</button></div>';

    // ---- 层级 ----
    html += '<div class="insp-sub">层级</div>';
    html += '<div class="field"><label>父节点</label><div class="ro">' +
      (parent ? esc(parent.name) : '（根）') + '</div>' +
      (parent ? '<button class="mini ghost" data-act="pick" data-id="' + esc(parent.id) + '">选中</button>' : '') +
      '</div>';
    const kids = node.children || [];
    if (kids.length) {
      html += '<div class="kid-list">' + kids.map(function (k) {
        return '<div class="kid" data-act="pick" data-id="' + esc(k.id) + '">' +
          '<span class="kdot" style="background:' + U.typeInfo(k.type).color + '"></span>' +
          esc(k.name || k.type) + '<em>' + esc(U.typeInfo(k.type).label) + '</em></div>';
      }).join('') + '</div>';
    } else {
      html += '<div class="insp-empty" style="padding:2px 4px">没有子节点。</div>';
    }
    html += '<div class="insp-actions"><button class="mini" data-act="addChild">+ 子节点</button></div>';

    // ---- 场景引用 ----
    html += '<div class="insp-sub">内嵌场景</div>';
    html += '<div class="field"><label>场景文件</label><select data-nk="scene" data-rerender="1">' + sceneOpts + '</select>' +
      (node.scene ? '<button class="mini ghost" data-act="clearScene">×</button>' : '') + '</div>';
    html += '<div class="insp-empty" style="padding:2px 4px">把这个场景的节点当作子节点插进来（运行时展开，最多 8 层）。</div>';

    // ---- 操作 ----
    html += '<div class="insp-actions">' +
      '<button class="mini" data-act="openScript">打开脚本</button>' +
      '<button class="mini" data-act="duplicate">复制节点</button>' +
      '<button class="mini danger" data-act="delete">删除</button></div>';
    html += '<div class="insp-empty" style="padding:8px 2px 0">' +
      '视口里：拖动移动 · Shift+拖动旋转 · Alt+拖动移动碰撞箱 · 滚轮缩放</div>';

    host.innerHTML = html;

    // 选中的碰撞箱高亮：把对应的卡片标记一下
    if (this.selectedShapeId) {
      const card = host.querySelector('[data-card="' + this.selectedShapeId + '"]');
      if (card) card.classList.add('sel');
    }
  };

  Inspector.prototype.shapeCard = function (node, sh, i) {
    const esc2 = esc;
    const isCircle = sh.kind === 'circle';
    let h = '';
    h += '<div class="shape-card' + (sh.enabled === false ? ' off' : '') + '" data-card="' + esc2(sh.id) + '">';
    h += '<div class="sc-head" data-act="pickShape" data-id="' + esc2(node.id) + '" data-sid="' + esc2(sh.id) + '">' +
      '<span class="sc-dot" style="background:' + (sh.trigger ? '#26c6da' : (sh.solid === false ? '#9aa4b8' : '#ffd166')) + '"></span>' +
      '<b>' + esc2(sh.name || ('箱' + (i + 1))) + '</b>' +
      '<em>' + (isCircle ? '圆' : '矩形') + (sh.trigger ? ' · 触发' : (sh.solid === false ? ' · 非实体' : ' · 实体')) + '</em>' +
      '<button class="x" data-act="delShape" data-sid="' + esc2(sh.id) + '" title="删除碰撞箱">×</button></div>';
    h += '<div class="sc-body">';
    h += '<div class="field tight"><label>名称</label><input type="text" data-sk="name" data-sid="' + esc2(sh.id) + '" value="' + esc2(sh.name) + '"></div>';
    h += '<div class="field tight"><label>形状</label><select data-sk="kind" data-sid="' + esc2(sh.id) + '" data-rerender="1">' +
      '<option value="rect"' + (isCircle ? '' : ' selected') + '>矩形</option>' +
      '<option value="circle"' + (isCircle ? ' selected' : '') + '>圆形</option></select></div>';
    if (isCircle) {
      h += '<div class="field tight"><label>半径</label><input type="number" data-sk="r" data-sid="' + esc2(sh.id) + '" value="' + num(sh.r) + '"></div>';
    } else {
      h += '<div class="field tight"><label>宽 / 高</label><div class="two">' +
        '<input type="number" data-sk="w" data-sid="' + esc2(sh.id) + '" value="' + num(sh.w) + '">' +
        '<input type="number" data-sk="h" data-sid="' + esc2(sh.id) + '" value="' + num(sh.h) + '"></div></div>';
    }
    h += '<div class="field tight"><label>偏移</label><div class="two">' +
      '<input type="number" data-sk="ox" data-sid="' + esc2(sh.id) + '" value="' + num(sh.ox) + '">' +
      '<input type="number" data-sk="oy" data-sid="' + esc2(sh.id) + '" value="' + num(sh.oy) + '"></div></div>';
    h += '<div class="field tight"><label>自身角度</label><input type="number" data-sk="angle" data-sid="' + esc2(sh.id) + '" value="' + num(sh.angle) + '"></div>';
    h += '<div class="field tight"><label>层 / 掩码</label><div class="two">' +
      '<input type="number" data-sk="layer" data-sid="' + esc2(sh.id) + '" value="' + num(sh.layer, 1) + '">' +
      '<input type="number" data-sk="mask" data-sid="' + esc2(sh.id) + '" value="' + num(sh.mask, 2147483647) + '"></div></div>';
    h += '<div class="flags">' +
      '<label><input type="checkbox" data-sk="enabled" data-sid="' + esc2(sh.id) + '"' + (sh.enabled === false ? '' : ' checked') + '>启用</label>' +
      '<label><input type="checkbox" data-sk="solid" data-sid="' + esc2(sh.id) + '"' + (sh.solid ? ' checked' : '') + '>实体</label>' +
      '<label><input type="checkbox" data-sk="trigger" data-sid="' + esc2(sh.id) + '"' + (sh.trigger ? ' checked' : '') + '>触发</label>' +
      '</div>';
    h += '</div></div>';
    return h;
  };

  function rowText(label, k, val, rerender, ph) {
    return '<div class="field"><label>' + label + '</label><input type="text" data-nk="' + k + '"' +
      (rerender === '1' ? ' data-rerender="1"' : '') + ' value="' + esc(val || '') + '"' +
      (ph ? ' placeholder="' + esc(ph) + '"' : '') + '></div>';
  }

  function rowNum(label, k, val, step, min) {
    return '<div class="field"><label>' + label + '</label><input type="number" step="' + step +
      '" data-nk="' + k + '" value="' + (Number(val) || 0) + '"></div>';
  }

  function rowSelect(label, k, optsHtml, rerender) {
    return '<div class="field"><label>' + label + '</label><select data-nk="' + k + '"' +
      (rerender === '1' ? ' data-rerender="1"' : '') + '>' + optsHtml + '</select></div>';
  }

  global.GGSInspector = {
    create: function (host, opts) { return new Inspector(host, opts); }
  };
})(window);
