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
    this.project = '';
    this.imgSize = {};      // path -> {w,h}
    this.paintTile = 1;
    this.paintNode = '';
    this.clipIndex = 0;     // 当前在改的动画组（帧预览点选要用）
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
    this.project = (ctx && ctx.project) || this.project || '';
    // 记下每张图的像素尺寸：切瓦片、切精灵图都要用
    const self = this;
    this.images.forEach(function (path) {
      if (self.imgSize[path]) return;
      const im = new Image();
      im.onload = function () {
        self.imgSize[path] = { w: im.naturalWidth, h: im.naturalHeight };
        if (self.manifest) self.render();
      };
      im.src = '/api/file?project=' + encodeURIComponent(self.project) + '&path=' + encodeURIComponent(path);
    });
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
      const fr = e.target.closest('[data-fr]');
      if (fr) {
        self.setFrameFrom(parseInt(fr.getAttribute('data-fr'), 10) || 0, e.shiftKey);
        return;
      }
      const card = e.target.closest('[data-clip]');
      if (card && !e.target.closest('input,button,label')) {
        self.clipIndex = parseInt(card.getAttribute('data-clip'), 10) || 0;
        self.render();
        return;
      }
      const tileCell = e.target.closest('[data-tile]');
      if (tileCell && !e.target.closest('[data-act]')) {
        self.paintTile = parseInt(tileCell.getAttribute('data-tile'), 10) || 0;
        self.host.querySelectorAll('.tile-cell').forEach(function (c) { c.classList.remove('on'); });
        tileCell.classList.add('on');
        if (self.opts.onPaintTilePick) self.opts.onPaintTilePick(self.paintTile);
        return;
      }
      const btn = e.target.closest('[data-act]');
      if (!btn) return;
      const act = btn.getAttribute('data-act');
      const node = self.node();
      if (act === 'openScript' && node) { if (self.opts.onOpenScript) self.opts.onOpenScript(node); }
      else if (act === 'delete' && node) { if (self.opts.onDelete) self.opts.onDelete(node); }
      else if (act === 'duplicate' && node) { if (self.opts.onDuplicate) self.opts.onDuplicate(node); }
      else if (act === 'addChild' && node) { if (self.opts.onAddChild) self.opts.onAddChild(node); }
      else if (act === 'addCollider' && node) { if (self.opts.onAddChild) self.opts.onAddChild(node, 'collision'); }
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
      } else if (act === 'addClip' && node) {
        node.anims = node.anims || [];
        const last = node.anims[node.anims.length - 1];
        const from = last ? (+last.to || 0) + 1 : 0;
        node.anims.push({ name: 'anim' + (node.anims.length + 1), from: from, to: from + 1, fps: 8, loop: true });
        if (self.opts.onChange) self.opts.onChange(node);
        self.render();
      } else if (act === 'delClip' && node) {
        const i = parseInt(btn.getAttribute('data-ci'), 10);
        node.anims = (node.anims || []).filter(function (_, k) { return k !== i; });
        if (self.opts.onChange) self.opts.onChange(node);
        self.render();
      } else if (act === 'paintOn' && node) {
        if (self.opts.onPaintStart) self.opts.onPaintStart(node, self.paintTile || 1);
      } else if (act === 'paintOff') {
        if (self.opts.onPaintStop) self.opts.onPaintStop();
      } else if (act === 'pickTile') {
        self.paintTile = parseInt(btn.getAttribute('data-tile'), 10) || 0;
        self.render();
        if (self.opts.onPaintTilePick) self.opts.onPaintTilePick(self.paintTile);
      } else if (act === 'autoSlice' && node) {
        self.autoSlice(node);
      } else if (act === 'clearScene' && node) {
        node.scene = '';
        if (self.opts.onChange) self.opts.onChange(node);
        self.render();
      }
    });
  };

  Inspector.prototype.onField = function (e, isChange) {
    const el = e.target;
    const nk = el.getAttribute('data-nk');
    const sk = el.getAttribute('data-sk');
    const sid = el.getAttribute('data-sid');
    const mk = el.getAttribute('data-mk');
    const rerender = el.getAttribute('data-rerender') === '1';
    const isBool = el.type === 'checkbox';
    const isNum = el.type === 'number' || el.type === 'range';

    let val;
    if (isBool) val = el.checked;
    else if (isNum) val = num(el.value);
    else val = el.value;

    // 自动拼接的 16 个格
    const terrKey = el.getAttribute('data-terr');
    if (terrKey !== null) {
      const node0 = this.node();
      if (node0) {
        node0.terrain = node0.terrain || {};
        const v = num(val);
        if (v > 0) node0.terrain[terrKey] = v;
        else delete node0.terrain[terrKey];
        if (this.opts.onChange) this.opts.onChange(node0);
      }
      return;
    }

    // 动画组的行内字段
    const ck = el.getAttribute('data-ck');
    if (ck) {
      const node0 = this.node();
      if (node0 && node0.anims) {
        const i = parseInt(el.getAttribute('data-ci'), 10);
        const c = node0.anims[i];
        if (c) {
          c[ck] = (ck === 'name') ? val : (isBool ? !!val : num(val));
          if (ck === 'loop') c.loop = !!val;
          if (this.opts.onChange) this.opts.onChange(node0);
        }
      }
      return;
    }

    // 项目设置（没有选中节点时显示）
    if (mk) {
      this.applyManifestField(mk, val, rerender);
      return;
    }

    const node = this.node();
    if (!node) return;

    if (nk) {
      if (nk === 'solidTiles') {
        node.solidTiles = String(val || '').split(',')
          .map(function (x) { return parseInt(x, 10); })
          .filter(function (x) { return !isNaN(x) && x > 0; });
        if (this.opts.onPreview) this.opts.onPreview();
        if (isChange && this.opts.onChange) this.opts.onChange(node);
        return;
      }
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
      // 选完图集顺手切一次块 = 「导入图片自动分割」，空地图会直接把图集摊开
      if (nk === 'tileset' && val && isChange && !(node.cols > 0)) {
        const self = this;
        setTimeout(function () { self.autoSlice(node, true); }, 10);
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

  // ---- 项目设置：没有选中节点时显示 ----
  Inspector.prototype.applyManifestField = function (key, val, rerender) {
    const m = this.manifest;
    if (!m) return;
    const parts = key.split('.');
    if (parts.length === 2) {
      const box = m[parts[0]] = m[parts[0]] || {};
      box[parts[1]] = val;
    } else {
      m[parts[0]] = val;
    }
    // 背景尺寸 0 表示「跟图片一样大」，负数和空值统一归 0
    if (key === 'background.width' || key === 'background.height') {
      m.background[key.split('.')[1]] = Math.max(0, num(val));
    }
    if (key === 'window.width' || key === 'window.height') {
      m.window[key.split('.')[1]] = Math.max(64, Math.round(num(val, 960)));
    }
    if (this.opts.onManifestChange) this.opts.onManifestChange(m, key);
    if (rerender) this.render();
  };

  Inspector.prototype.projectForm = function () {
    const m = this.manifest || {};
    const win = m.window || {};
    const bg = m.background || {};
    const total = U.countNodes(this.nodes);
    const scenes = this.scenes || [];

    const imgOpts = ['<option value="">（无背景图）</option>'].concat(this.images.map(function (p) {
      return '<option value="' + esc(p) + '"' + (bg.image === p ? ' selected' : '') + '>' + esc(p) + '</option>';
    })).join('');
    const modeOpts = [['repeat', 'repeat 平铺'], ['repeat-x', 'repeat-x 横向平铺'],
      ['repeat-y', 'repeat-y 纵向平铺'], ['stretch', 'stretch 拉伸铺满'],
      ['center', 'center 居中不重复']].map(function (p) {
      return '<option value="' + p[0] + '"' + (bg.mode === p[0] ? ' selected' : '') + '>' + p[1] + '</option>';
    }).join('');
    const sceneOpts = ['<option value="">（只用项目根节点树）</option>'].concat(scenes.map(function (s) {
      return '<option value="' + esc(s) + '"' + (m.startScene === s ? ' selected' : '') + '>' + esc(s) + '.scene</option>';
    })).join('');

    let html = '';
    html += '<div class="insp-head"><span class="name">项目设置</span><span class="tag" style="color:#8ea0c8">' +
      esc(m.name || '') + '</span></div>';
    html += '<div class="insp-path">当前' + (this.sceneName ? '场景 ' + esc(this.sceneName) : '项目根节点树') +
      '共 ' + total + ' 个节点。点视口里的节点可以编辑它。</div>';

    html += '<div class="insp-sub">窗口</div>';
    html += '<div class="field"><label>尺寸</label><div class="two">' +
      '<input type="number" data-mk="window.width" value="' + Math.round(win.width || 960) + '">' +
      '<input type="number" data-mk="window.height" value="' + Math.round(win.height || 600) + '"></div></div>';
    html += '<div class="field"><label>标题</label><input type="text" data-mk="window.title" value="' +
      esc(win.title || '') + '" placeholder="游戏窗口标题"></div>';
    html += '<div class="field"><label>帧率</label><input type="number" data-mk="window.fps" value="' +
      Math.round(win.fps || 60) + '"></div>';

    html += '<div class="insp-sub">背景</div>';
    html += '<div class="field"><label>图片</label><select data-mk="background.image" data-rerender="1">' +
      imgOpts + '</select></div>';
    html += '<div class="field"><label>拼接方式</label><select data-mk="background.mode">' + modeOpts + '</select></div>';
    html += '<div class="field"><label>绘制尺寸</label><div class="two">' +
      '<input type="number" data-mk="background.width" value="' + Math.round(bg.width || 0) + '" placeholder="宽">' +
      '<input type="number" data-mk="background.height" value="' + Math.round(bg.height || 0) + '" placeholder="高"></div></div>';
    html += '<div class="insp-hint">宽/高填 0 表示用图片原始尺寸；填了就按这个尺寸平铺或居中，' +
      '可以把 16px 的小图铺成 64px 的格子，也可以把大图缩小当远景。</div>';

    html += '<div class="insp-sub">场景</div>';
    html += '<div class="field"><label>起始场景</label><select data-mk="startScene">' + sceneOpts + '</select></div>';

    html += '<div class="insp-sub">导出</div>';
    html += '<div class="field"><label>加密资源</label><div class="ro">' +
      '<label class="chk"><input type="checkbox" data-mk="encrypt"' + (m.encrypt === false ? '' : ' checked') +
      '> 源码不进包</label></div></div>';
    html += '<div class="field"><label>控制台</label><div class="ro">' +
      '<label class="chk"><input type="checkbox" data-mk="console"' + (m.console === false ? '' : ' checked') +
      '> 导出后显示黑窗口</label></div></div>';
    html += '<div class="insp-hint">关掉「显示黑窗口」，导出的 exe 双击就直接进游戏，不会闪一个命令行窗口。' +
      '出错时会用弹窗提示。</div>';

    return html;
  };


  // 帧预览里点选：单击设起始帧，Shift+单击设结束帧
  Inspector.prototype.setFrameFrom = function (i, shift) {
    const node = this.node();
    if (!node || !node.anims || !node.anims.length) return;
    const k = Math.min(this.clipIndex || 0, node.anims.length - 1);
    const c = node.anims[k];
    if (!c) return;
    if (shift) {
      c.to = i;
      if (+c.from > i) c.from = i;
    } else {
      c.from = i;
      if (+c.to < i) c.to = i;
    }
    if (this.opts.onChange) this.opts.onChange(node);
    this.render();
  };

  // ---- 动画节点表单 ----
  Inspector.prototype.animForm = function (node) {
    const imgOpts = ['<option value="">（无图集）</option>'].concat(this.images.map(function (p) {
      return '<option value="' + esc(p) + '"' + (node.image === p ? ' selected' : '') + '>' + esc(p) + '</option>';
    })).join('');
    const clips = node.anims || [];
    let html = '';
    html += '<div class="insp-sub">动画</div>';
    html += '<div class="field"><label>精灵图</label><select data-nk="image" data-rerender="1">' + imgOpts + '</select></div>';
    html += '<div class="field"><label>列 / 行</label><div class="two">' +
      '<input type="number" data-nk="cols" data-rerender="1" value="' + Math.round(node.cols || 1) + '">' +
      '<input type="number" data-nk="rows" data-rerender="1" value="' + Math.round(node.rows || 1) + '"></div></div>';
    html += '<div class="field"><label>默认帧率</label><input type="number" data-nk="fps" value="' +
      Math.round(node.fps || 8) + '"></div>';
    html += '<div class="field"><label>自动切</label><input type="text" data-nk="auto" value="' +
      esc(node.auto || '') + '" placeholder="run → run_right/_left/_up/_down/_idle"></div>';
    html += '<div class="insp-hint">这块动画挂在父节点下面，帧动画由它驱动父节点。' +
      '填了「自动切」的前缀（比如 <code>run</code>），角色走动时会按速度方向自动换组，' +
      '不用在脚本里判断。</div>';

    const ci = clips.length ? Math.min(this.clipIndex, clips.length - 1) : 0;
    this.clipIndex = ci;
    const cur = clips[ci] || null;

    html += '<div class="insp-sub">动画组（' + clips.length + '）</div>';
    html += '<div class="clip-list">';
    if (!clips.length) {
      html += '<div class="insp-empty" style="padding:2px 4px">还没有动画组，点下面加一组。</div>';
    }
    clips.forEach(function (c, i) {
      html += '<div class="clip-card' + (i === ci ? ' sel' : '') + '" data-clip="' + i + '">' +
        '<input class="cn" type="text" data-ck="name" data-ci="' + i + '" value="' + esc(c.name || '') + '" placeholder="run_right">' +
        '<input type="number" data-ck="from" data-ci="' + i + '" value="' + Math.round(c.from || 0) + '" title="起始帧">' +
        '<input type="number" data-ck="to" data-ci="' + i + '" value="' + Math.round(c.to || 0) + '" title="结束帧">' +
        '<input type="number" data-ck="fps" data-ci="' + i + '" value="' + Math.round(c.fps || 8) + '" title="帧率">' +
        '<label class="chk"><input type="checkbox" data-ck="loop" data-ci="' + i + '"' +
        (c.loop === false ? '' : ' checked') + '>循环</label>' +
        '<button class="mini danger" data-act="delClip" data-ci="' + i + '">×</button>' +
        '</div>';
    });
    html += '</div>';
    html += '<div class="insp-actions"><button class="mini" data-act="addClip">+ 动画组</button></div>';

    // ---- 帧预览：把精灵图按 列/行 切开，点一帧就是选帧 ----
    const sz = this.imgSize[node.image] || null;
    const gcols = Math.max(1, Math.round(node.cols || 1));
    const grows = Math.max(1, Math.round(node.rows || 1));
    html += '<div class="insp-sub">帧预览' + (cur
      ? '（' + esc(cur.name || '未命名') + '  ' + Math.round(cur.from || 0) + '–' + Math.round(cur.to || 0) + '）'
      : '') + '</div>';
    if (!node.image) {
      html += '<div class="insp-empty" style="padding:2px 4px">先选一张精灵图。</div>';
    } else if (!sz) {
      html += '<div class="insp-empty" style="padding:2px 4px">图片还在加载，稍等一下…</div>';
    } else {
      const fw = sz.w / gcols, fh = sz.h / grows;
      const z = Math.max(0.35, Math.min(2, 34 / Math.max(fw, fh, 1)));
      const url = '/api/file?project=' + encodeURIComponent(this.project) + '&path=' + encodeURIComponent(node.image);
      html += '<div class="frame-strip">';
      for (let i = 0; i < gcols * grows; i++) {
        const sx = (i % gcols) * fw, sy = Math.floor(i / gcols) * fh;
        const on = cur && i >= (+cur.from || 0) && i <= (+cur.to || 0);
        html += '<div class="frame-cell' + (on ? ' on' : '') + (cur && i === +(cur.from || 0) ? ' head' : '') +
          '" data-fr="' + i + '" title="第 ' + i + ' 帧">' +
          '<i style="width:' + Math.round(fw * z) + 'px;height:' + Math.round(fh * z) + 'px;' +
          'background-image:url(' + url + ');' +
          'background-position:' + (-sx * z) + 'px ' + (-sy * z) + 'px;' +
          'background-size:' + (sz.w * z) + 'px ' + (sz.h * z) + 'px"></i>' +
          '<span>' + i + '</span></div>';
      }
      html += '</div>';
      html += '<div class="insp-hint">点一帧 = 当前这组的<b>起始帧</b>；按住 <b>Shift</b> 再点 = <b>结束帧</b>。' +
        '想改别的组，先在上面点一下那张卡片（边框会高亮）。</div>';
    }
    html += '<div class="insp-hint">跑图常用的五组：<code>run_idle</code> <code>run_right</code> ' +
      '<code>run_left</code> <code>run_up</code> <code>run_down</code>。脚本里也可以 ' +
      '<code>playAnim(me, "run_up")</code> 手动切。</div>';
    return html;
  };

  // ---- 瓦片地图表单 ----
  // 猜单块尺寸：找能整除图集的常见尺寸里最小的一档（图块最细）
  Inspector.prototype.guessTile = function (w, h) {
    const cand = [8, 16, 24, 32, 48, 64, 128];
    let best = 0;
    for (let i = 0; i < cand.length; i++) {
      const s = cand[i];
      if (w % s || h % s) continue;
      const c = w / s, r = h / s;
      if (c >= 2 && r >= 2 && c <= 64 && r <= 64) { best = s; break; }
    }
    return best || Math.max(1, Math.min(16, w));
  };

  // 按图集自动切块：定单块尺寸、算图集列行，空地图就把整张图集摊上去
  Inspector.prototype.autoSlice = function (node, quiet) {
    const sz = this.imgSize[node.tileset];
    if (!sz || !sz.w || !sz.h) {
      if (!quiet && global.GGS) global.GGS.toast('图集还没加载完，稍等一下再点', 'err');
      return false;
    }
    // 单块尺寸：没填就按最常见的 16，填了但除不尽才去猜
    let tw = Math.round(+node.tileW || 0), th = Math.round(+node.tileH || 0);
    if (tw <= 0) tw = 16;
    if (th <= 0) th = tw;
    if (sz.w % tw || sz.h % th) {
      tw = this.guessTile(sz.w, sz.h);
      th = tw;
    }
    const sc = Math.max(1, Math.floor(sz.w / tw));
    const sr = Math.max(1, Math.floor(sz.h / th));
    node.tileW = tw;
    node.tileH = th;

    const count = sc * sr;
    const had = (node.data || []).some(function (v) { return v > 0; });
    if (!had) {
      node.cols = sc;
      node.rows = sr;
      const data = [];
      for (let i = 1; i <= count; i++) data.push(i);
      node.data = data;
    } else {
      // 已经有画好的地图：只扩不缩，补齐数组长度，不动已画的格子
      node.cols = Math.max(+node.cols || 0, sc);
      node.rows = Math.max(+node.rows || 0, sr);
      node.data = node.data || [];
      const want = node.cols * node.rows;
      while (node.data.length < want) node.data.push(0);
      node.data.length = want;
    }
    if (!this.paintTile || this.paintTile > count) this.paintTile = 1;
    if (this.opts.onChange) this.opts.onChange(node);
    this.render();
    if (global.GGS) {
      global.GGS.toast('切成 ' + sc + '×' + sr + ' 块（单块 ' + tw + '×' + th + '），调色板已更新', 'ok', 2200);
    }
  };

  Inspector.prototype.tilemapForm = function (node) {
    const imgOpts = ['<option value="">（无图集）</option>'].concat(this.images.map(function (p) {
      return '<option value="' + esc(p) + '"' + (node.tileset === p ? ' selected' : '') + '>' + esc(p) + '</option>';
    })).join('');
    const tw = +node.tileW || 16, th = +node.tileH || 16;
    const cols = +node.cols || 0, rows = +node.rows || 0;
    const solid = (node.solidTiles || []).join(', ');
    let html = '';

    html += '<div class="insp-sub">地图</div>';
    html += '<div class="field"><label>图集</label><select data-nk="tileset" data-rerender="1">' + imgOpts + '</select></div>';
    html += '<div class="field"><label>单块 宽/高</label><div class="two">' +
      '<input type="number" data-nk="tileW" value="' + tw + '">' +
      '<input type="number" data-nk="tileH" value="' + th + '"></div></div>';
    html += '<div class="field"><label>列 / 行</label><div class="two">' +
      '<input type="number" data-nk="cols" value="' + cols + '">' +
      '<input type="number" data-nk="rows" value="' + rows + '"></div></div>';
    const sz = this.imgSize[node.tileset] || null;
    html += '<div class="insp-actions"><button class="mini" data-act="autoSlice">按图集自动切块</button></div>';
    if (sz) {
      const sc = node.tileW > 0 ? Math.floor(sz.w / node.tileW) : 0;
      const sr = node.tileH > 0 ? Math.floor(sz.h / node.tileH) : 0;
      html += '<div class="insp-hint">图集 ' + sz.w + '×' + sz.h + ' 像素 → 能切成 ' +
        (sc > 0 ? sc : '?') + ' 列 × ' + (sr > 0 ? sr : '?') + ' 行，共 ' +
        (sc > 0 && sr > 0 ? sc * sr : '?') + ' 块。</div>';
    } else if (node.tileset) {
      html += '<div class="insp-hint">图集还在加载，稍等一下就能自动切。</div>';
    }
    html += '<div class="insp-hint">选好图集就会自动切一次块；「自动切块」按钮可以再算一遍。' +
      '地图还是空的时候，顺手把整张图集按顺序摊到地图上，你再用画笔改；' +
      '已经有内容的地图只会补齐尺寸，不会被覆盖。</div>';
    html += '<div class="field"><label>实体瓦片</label><input type="text" data-nk="solidTiles" value="' +
      esc(solid) + '" placeholder="例如 2, 4"></div>';
    html += '<div class="insp-hint">「实体瓦片」填图块序号（从 1 开始，逗号隔开），' +
      '这些格子会自动生成静态碰撞箱；同一行相邻的会合并成一个，不会拖慢物理。</div>';

    html += '<div class="insp-sub">画笔</div>';
    html += '<div class="insp-actions">' +
      '<button class="mini' + (node.id === this.paintNode ? ' on' : '') + '" data-act="paintOn">开启画笔</button>' +
      '<button class="mini" data-act="paintOff">关闭</button></div>';
    html += '<div class="insp-hint">开启后：<b>左键画</b>当前选中的瓦片，<b>右键擦</b>，' +
      '按住拖可以连续画。要先在下面的调色板里点一块。</div>';

    // 自动拼接
    const terr = node.terrain || {};
    html += '<div class="insp-sub">自动拼接</div>';
    html += '<div class="field"><label>开启</label><input type="checkbox" data-nk="autoTile"' +
      (node.autoTile ? ' checked' : '') + '></div>';
    html += '<div class="insp-hint">开启后画笔会按「四周有没有同地形」自动换成对应的瓦片：' +
      '下面 16 格分别对应 上/右/下/左 四个方向的组合。比如「上下左右都有」用中间那块，' +
      '「只有上」用上边那块。没填的组合保持原样。</div>';
    html += '<div class="terr-grid">';
    const dirName = function (m) {
      const s2 = [];
      if (m & 1) s2.push('上'); if (m & 2) s2.push('右');
      if (m & 4) s2.push('下'); if (m & 8) s2.push('左');
      return s2.length ? s2.join('') : '孤立';
    };
    for (let m = 0; m < 16; m++) {
      html += '<label class="terr-cell" title="' + dirName(m) + '">' +
        '<span>' + (m === 15 ? '内部' : dirName(m)) + '</span>' +
        '<input type="number" data-terr="' + m + '" value="' + (terr[String(m)] || 0) + '"></label>';
    }
    html += '</div>';

    // 调色板
    const img = this.imgUrls && this.imgUrls[node.tileset];
    const sheet = node.tileset ? this.project : '';
    const per = 8;
    html += '<div class="insp-sub">调色板</div>';
    if (!node.tileset) {
      html += '<div class="insp-empty" style="padding:2px 4px">先选一个图集图片。</div>';
    } else {
      const count = Math.max(1, Math.floor((this.imgSize[node.tileset] || {}).w / tw) *
                                 Math.floor((this.imgSize[node.tileset] || {}).h / th));
      const sheetCols = Math.max(1, Math.floor(((this.imgSize[node.tileset] || {}).w || tw) / tw));
      const z = 2;
      const url = '/api/file?project=' + encodeURIComponent(sheet) + '&path=' + encodeURIComponent(node.tileset);
      html += '<div class="tile-pal">';
      html += '<div class="tile-cell" data-tile="0" title="空（擦除）">空</div>';
      for (let i = 1; i <= count; i++) {
        const sx = ((i - 1) % sheetCols) * tw, sy = Math.floor((i - 1) / sheetCols) * th;
        html += '<div class="tile-cell' + (i === this.paintTile ? ' on' : '') + '" data-tile="' + i + '" ' +
          'title="瓦片 ' + i + '" style="width:' + (tw * z) + 'px;height:' + (th * z) + 'px;' +
          'background-image:url(' + url + ');background-position:' + (-sx * z) + 'px ' + (-sy * z) + 'px;' +
          'background-size:' + (tw * sheetCols * z) + 'px auto;"></div>';
      }
      html += '</div>';
      void img;
    }
    return html;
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
      host.innerHTML = this.manifest ? this.projectForm() : '<div class="insp-empty">还没有打开项目。</div>';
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
    const isShape = (node.type === 'shape');
    const isCollision = (node.type === 'collision');
    const isTilemap = (node.type === 'tilemap');
    const noImage = isShape || isCollision || isTilemap || node.type === 'anim';
    html += rowText('名称', 'name', node.name, '1');
    html += rowSelect('类型', 'type', typeOpts, '1');
    if (!isShape && !isCollision) {
      if (!noImage) html += rowSelect('图片', 'image', imgOpts, '1');
      html += rowSelect('脚本', 'script', scrOpts, '1');
      html += rowText('标签', 'tag', node.tag, '0', 'player / enemy');
    }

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
    html += '<div class="insp-sub">' + (isShape ? '碰撞箱尺寸' : '尺寸（0 = 按图片）') + '</div>';
    html += '<div class="field"><label>宽 / 高</label><div class="two">' +
      '<input type="number" data-nk="w" value="' + Math.round(node.w) + '">' +
      '<input type="number" data-nk="h" value="' + Math.round(node.h) + '"></div></div>';

    // ---- 碰撞箱节点专用 ----
    if (isShape) {
      const kindOpts = [['rect', '矩形 rect'], ['circle', '圆形 circle']].map(function (p) {
        return '<option value="' + p[0] + '"' + ((node.kind || 'rect') === p[0] ? ' selected' : '') + '>' + p[1] + '</option>';
      }).join('');
      html += '<div class="insp-sub">这个碰撞箱</div>';
      html += rowSelect('形状', 'kind', kindOpts, '1');
      html += '<div class="field"><label>参与检测</label><input type="checkbox" data-nk="enabled"' +
        (node.enabled === false ? '' : ' checked') + '></div>';
      html += '<div class="field"><label>挡住别人</label><input type="checkbox" data-nk="solid"' +
        (node.solid === false ? '' : ' checked') + '></div>';
      html += '<div class="field"><label>只触发</label><input type="checkbox" data-nk="trigger"' +
        (node.trigger ? ' checked' : '') + '></div>';
      html += rowNum('层 layer', 'layer', node.layer === undefined ? 1 : node.layer, 1, 1);
      html += rowNum('掩码 mask', 'mask', node.mask === undefined ? 2147483647 : node.mask, 1, 1);
      html += '<div class="insp-hint">碰撞箱是「碰撞容器」的子节点，真正走物理的是最近的实体祖先（角色/节点）。' +
        '命中时回调拿到的箱名就是这个节点的名字，所以叫 <code>head</code> / <code>sword</code> 这样的名字最有用。</div>';
    } else if (node.type === 'anim') {
      html += this.animForm(node);
    } else if (node.type === 'tilemap') {
      html += this.tilemapForm(node);
    } else if (isCollision) {
      html += '<div class="insp-sub">碰撞容器</div>';
      html += '<div class="insp-hint">它自己不参与物理，只是把下面的「碰撞箱」子节点汇总给父节点。' +
        '一个角色可以挂多个容器（比如 <code>body</code> 和 <code>hurtbox</code>），也可以不挂容器直接放箱子。</div>';
    }

    // ---- 文字 ----
    if (node.type === 'label') {
      html += '<div class="insp-sub">文字</div>';
      html += rowText('内容', 'text', node.text, '0', '显示的文字');
      html += rowNum('字号', 'textSize', node.textSize || 16, 1, 1);
      html += rowText('颜色', 'textColor', node.textColor, '0', '#ffffff');
    }

    // ---- 物理 ----
    if (!isShape && !isTilemap) {
    html += '<div class="insp-sub">物理</div>';
    html += rowSelect('物理体', 'body', bodyOpts, '0');
    html += rowNum('质量', 'mass', node.mass, 0.1, 0.1);
    html += rowNum('弹性', 'restitution', node.restitution, 0.05, 0.1);
    html += rowNum('摩擦', 'friction', node.friction, 0.05, 0.1);
    html += rowNum('重力倍率', 'gravityScale', node.gravityScale, 0.1, 0.1);
    html += rowNum('自动移动速度', 'speed', node.speed, 10, 10);
    }

    // ---- 碰撞箱（老的 shapes 数组写法）----
    if (!isShape && !isCollision && !isTilemap) {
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
      '<button class="mini" data-act="addShapeCircle">+ 圆形箱</button>' +
      '<button class="mini" data-act="addCollider">+ 碰撞容器</button></div>';
    }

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
