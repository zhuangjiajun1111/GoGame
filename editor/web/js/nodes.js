/* 节点树工具：查找、路径、世界变换、碰撞箱几何、命中测试
   编辑器里「场景树 / 视口 / 检查器」三个面板共用这一份逻辑，
   保证画出来的位置、改出来的数值、拖出来的坐标是同一套。
   变换规则和引擎 nodeWorldTransform / shapeWorld 完全一致。 */
(function (global) {
  const U = {};

  /* ---------------- 默认值与编号 ---------------- */
  let seq = 0;
  U.uid = function (prefix) {
    seq++;
    return (prefix || 'n') + Date.now().toString(36).slice(-3) + seq;
  };

  U.NODE_DEFAULTS = {
    id: '', name: '', type: 'actor',
    x: 0, y: 0, angle: 0, z: 0, alpha: 1, scale: 1,
    visible: true, fixedScreen: false,
    image: '', script: '', tag: '', w: 0, h: 0,
    body: '', mass: 1, restitution: 0, friction: 0.2,
    gravityScale: 1, solid: false, speed: 0,
    text: '', textSize: 16, textColor: '',
    shapes: [], children: [], scene: ''
  };

  U.SHAPE_DEFAULTS = {
    id: '', name: 'body', kind: 'rect',
    w: 32, h: 32, r: 16, ox: 0, oy: 0, angle: 0,
    enabled: true, solid: true, trigger: false,
    layer: 1, mask: 2147483647
  };

  U.TYPES = [
    { k: 'actor', label: '角色', color: '#5aa0f0', hint: '能显示图片、能挂物理体' },
    { k: 'node', label: '节点', color: '#8b93a7', hint: '空的容器，用来分组或当锚点' },
    { k: 'area', label: '区域', color: '#26c6da', hint: '不推挤的触发区，默认触发箱' },
    { k: 'label', label: '文字', color: '#e0b050', hint: '显示一段文字' },
    { k: 'camera', label: '摄像机', color: '#b07cf0', hint: '跟随节点用的镜头锚点' },
    { k: 'collision', label: '碰撞容器', color: '#ff9f5a', hint: '把下面的碰撞箱子节点汇总给父节点' },
    { k: 'shape', label: '碰撞箱', color: '#ffd166', hint: '一个矩形或圆形碰撞箱，命中时能报出它的名字' },
    { k: 'anim', label: '动画', color: '#f06fb0', hint: '挂在节点下面，自动驱动那个节点的帧动画' },
    { k: 'tilemap', label: '瓦片地图', color: '#4fd1a5', hint: '用图集拼地图，可以设哪些瓦片是实体' }
  ];

  U.typeInfo = function (t) {
    for (let i = 0; i < U.TYPES.length; i++) if (U.TYPES[i].k === t) return U.TYPES[i];
    return U.TYPES[1];
  };

  U.normShape = function (s) {
    const out = Object.assign({}, U.SHAPE_DEFAULTS, s || {});
    if (!out.id) out.id = U.uid('s');
    out.w = +out.w || 0;
    out.h = +out.h || 0;
    out.r = +out.r || 0;
    out.ox = +out.ox || 0;
    out.oy = +out.oy || 0;
    out.angle = +out.angle || 0;
    out.layer = out.layer === undefined ? 1 : (+out.layer || 0);
    out.mask = out.mask === undefined ? 2147483647 : (+out.mask || 0);
    return out;
  };

  U.normNode = function (n) {
    const out = Object.assign({}, U.NODE_DEFAULTS, n || {});
    if (!out.id) out.id = U.uid('n');
    ['x', 'y', 'angle', 'z', 'alpha', 'scale', 'w', 'h', 'mass', 'restitution',
      'friction', 'gravityScale', 'speed', 'textSize'].forEach(function (k) {
      out[k] = +out[k] || 0;
    });
    if (out.type === 'actor' && !out.scale) out.scale = 1;
    out.shapes = (out.shapes || []).map(U.normShape);
    out.children = (out.children || []).map(U.normNode);
    return out;
  };

  /* ---------------- 树遍历 ---------------- */
  U.walk = function (nodes, cb, parent, depth) {
    (nodes || []).forEach(function (n) {
      cb(n, parent || null, depth || 0);
      U.walk(n.children, cb, n, (depth || 0) + 1);
    });
  };

  U.index = function (nodes) {
    const byId = {};        // id -> { node, parentId }
    const order = [];       // 深度优先顺序（绘制顺序）
    (function walk(list, parent, depth, pxf) {
      (list || []).forEach(function (n) {
        const xf = childXf(pxf, n);
        const rec = { node: n, parent: parent, parentId: parent ? parent.id : '', depth: depth, xf: xf };
        byId[n.id] = rec;
        order.push(rec);
        walk(n.children, n, depth + 1, xf);
      });
    })(nodes, null, 0, null);
    return { byId: byId, order: order };
  };

  function scaleOf(n) {
    const v = +n.scale;
    return v === 0 ? 1 : (isNaN(v) ? 1 : v);
  }

  function childXf(pxf, n) {
    const s = scaleOf(n);
    if (!pxf) return { x: +n.x || 0, y: +n.y || 0, angle: +n.angle || 0, sx: s, sy: s };
    const rad = (pxf.angle || 0) * Math.PI / 180;
    const lx = (+n.x || 0) * pxf.sx;
    const ly = (+n.y || 0) * pxf.sy;
    return {
      x: pxf.x + lx * Math.cos(rad) - ly * Math.sin(rad),
      y: pxf.y + lx * Math.sin(rad) + ly * Math.cos(rad),
      angle: pxf.angle + (+n.angle || 0),
      sx: pxf.sx * s,
      sy: pxf.sy * s
    };
  }
  U.childXf = childXf;

  U.find = function (nodes, id) {
    let hit = null;
    U.walk(nodes, function (n) { if (n.id === id) hit = n; });
    return hit;
  };

  U.parentOf = function (nodes, id) {
    let parent = null;
    (function walk(list, p) {
      (list || []).forEach(function (n) {
        if (n.id === id) parent = p;
        walk(n.children, n);
      });
    })(nodes, null);
    return parent;
  };

  U.pathOf = function (nodes, id) {
    const parts = [];
    (function walk(list, trail) {
      (list || []).forEach(function (n) {
        const t = trail.concat(n.name || '?');
        if (n.id === id) parts.push.apply(parts, t);
        walk(n.children, t);
      });
    })(nodes, []);
    return parts.join('/');
  };

  U.listOf = function (nodes, id) {
    let res = null;
    (function walk(list) {
      for (let i = 0; i < list.length; i++) {
        if (list[i].id === id) { res = { list: list, index: i }; return; }
        if (list[i].children && list[i].children.length) {
          walk(list[i].children);
          if (res) return;
        }
      }
    })(nodes || []);
    return res;
  };

  U.removeNode = function (nodes, id) {
    const loc = U.listOf(nodes, id);
    if (loc) loc.list.splice(loc.index, 1);
    return !!loc;
  };

  // 判断 maybeChild 是不是 node 自己或它的子孙（拖拽换父时防成环）
  U.isSelfOrDescendant = function (node, maybeChild) {
    if (!node || !maybeChild) return false;
    if (node.id === maybeChild.id) return true;
    let hit = false;
    U.walk(node.children, function (n) { if (n.id === maybeChild.id) hit = true; });
    return hit;
  };

  U.uniqueName = function (siblings, base) {
    const names = {};
    (siblings || []).forEach(function (n) { names[n.name] = true; });
    let name = base || 'node', k = 2;
    while (names[name]) { name = base + k; k++; }
    return name;
  };

  U.cloneNode = function (n) {
    const c = JSON.parse(JSON.stringify(n));
    (function reid(x) {
      x.id = U.uid('n');
      x.shapes = (x.shapes || []).map(function (s) { const s2 = Object.assign({}, s); s2.id = U.uid('s'); return s2; });
      (x.children || []).forEach(reid);
    })(c);
    return c;
  };

  U.countNodes = function (nodes) {
    let n = 0;
    U.walk(nodes, function () { n++; });
    return n;
  };

  /* ---------------- 尺寸 ---------------- */
  U.sizeOf = function (n, img) {
    let w = +n.w || 0, h = +n.h || 0;
    if ((!w || !h) && img && img.naturalWidth) {
      w = w || img.naturalWidth;
      h = h || img.naturalHeight;
    }
    if (!w) w = 32;
    if (!h) h = 32;
    return { w: w, h: h };
  };

  // 图集切块：返回 { cols, rows, count }，瓦片编号从 1 开始，按行优先
  U.sheetGrid = function (imgW, imgH, tw, th) {
    const cols = Math.max(1, Math.floor((imgW || 0) / (tw || 1)));
    const rows = Math.max(1, Math.floor((imgH || 0) / (th || 1)));
    return { cols: cols, rows: rows, count: cols * rows };
  };

  // 一个瓦片编号在图集里的源矩形
  U.tileRect = function (idx, sheetCols, tw, th) {
    const i = Math.max(0, (idx | 0) - 1);
    return { sx: (i % sheetCols) * tw, sy: Math.floor(i / sheetCols) * th, sw: tw, sh: th };
  };

  // ---- 自动拼接（terrain）：4 位掩码 1=上 2=右 4=下 8=左 ----
  // 只关心「同一块地形」的邻居：非空就算连着。mask → 图块序号 的映射表存在节点上。
  U.terrainMask = function (n, col, row) {
    const cols = +n.cols || 0, rows = +n.rows || 0;
    const data = n.data || [];
    const at = function (c, r) {
      if (c < 0 || r < 0 || c >= cols || r >= rows) return 0;
      return data[r * cols + c] | 0;
    };
    let m = 0;
    if (at(col, row - 1) > 0) m |= 1;   // 上
    if (at(col + 1, row) > 0) m |= 2;   // 右
    if (at(col, row + 1) > 0) m |= 4;   // 下
    if (at(col - 1, row) > 0) m |= 8;   // 左
    return m;
  };

  // 按掩码取应该显示哪块瓦片；没有配置这项就返回 0（保持原样）
  U.terrainTile = function (n, mask) {
    const map = n.terrain || {};
    const v = map[String(mask)];
    return (v === undefined || v === null) ? 0 : (v | 0);
  };

  // 碰撞容器：算出包住所有 shape 子节点的局部包围盒（用于画虚线框）
  U.collisionBounds = function (n) {
    let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, hit = false;
    (n.children || []).forEach(function (k) {
      if (k.type !== 'shape') return;
      const w = +k.w || 32, h = +k.h || w;
      const isCircle = (k.kind || 'rect') === 'circle';
      const bw = isCircle ? w : w, bh = isCircle ? w : h;
      const cx = +k.x || 0, cy = +k.y || 0;
      x0 = Math.min(x0, cx - bw / 2); x1 = Math.max(x1, cx + bw / 2);
      y0 = Math.min(y0, cy - bh / 2); y1 = Math.max(y1, cy + bh / 2);
      hit = true;
    });
    if (!hit) return { w: 8, h: 8 };
    return { w: x1 - x0, h: y1 - y0, cx: (x0 + x1) / 2, cy: (y0 + y1) / 2 };
  };

  /* ---------------- 碰撞箱世界几何 ---------------- */
  U.shapeXf = function (xf, s) {
    const rad = (xf.angle || 0) * Math.PI / 180;
    const ca = Math.cos(rad), sa = Math.sin(rad);
    const ox = (+s.ox || 0) * xf.sx;
    const oy = (+s.oy || 0) * xf.sy;
    const out = {
      cx: xf.x + ox * ca - oy * sa,
      cy: xf.y + ox * sa + oy * ca,
      ang: (xf.angle || 0) + (+s.angle || 0),
      hw: 0, hh: 0, r: 0,
      circle: s.kind === 'circle'
    };
    if (out.circle) {
      out.r = (+s.r || 0) * Math.min(Math.abs(xf.sx), Math.abs(xf.sy));
      out.hw = out.hh = out.r;
    } else {
      out.hw = (+s.w || 0) * 0.5 * Math.abs(xf.sx);
      out.hh = (+s.h || 0) * 0.5 * Math.abs(xf.sy);
    }
    return out;
  };

  U.shapeContains = function (sx, wx, wy) {
    const dx = wx - sx.cx, dy = wy - sx.cy;
    if (sx.circle) return (dx * dx + dy * dy) <= sx.r * sx.r;
    const rad = -sx.ang * Math.PI / 180;
    const ca = Math.cos(rad), sa = Math.sin(rad);
    const lx = dx * ca - dy * sa;
    const ly = dx * sa + dy * ca;
    return Math.abs(lx) <= sx.hw && Math.abs(ly) <= sx.hh;
  };

  // 世界点 -> 节点局部坐标（拖拽时把鼠标位置换算成 x/y）
  U.worldToLocal = function (idx, id, wx, wy) {
    const rec = idx.byId[id];
    if (!rec) return { x: wx, y: wy };
    const p = rec.parent ? idx.byId[rec.parent.id] : null;
    if (!p) return { x: wx, y: wy };
    const dx = wx - p.xf.x, dy = wy - p.xf.y;
    const rad = -(p.xf.angle || 0) * Math.PI / 180;
    const ca = Math.cos(rad), sa = Math.sin(rad);
    const lx = dx * ca - dy * sa;
    const ly = dx * sa + dy * ca;
    return {
      x: lx / (p.xf.sx || 1),
      y: ly / (p.xf.sy || 1)
    };
  };

  // 命中测试：返回最上面的节点（后绘制的优先）
  U.hitTest = function (idx, wx, wy, getImg) {
    const order = idx.order;
    for (let i = order.length - 1; i >= 0; i--) {
      const rec = order[i];
      const n = rec.node;
      if (n.visible === false) continue;
      // 先看碰撞箱
      const shapes = n.shapes || [];
      for (let k = shapes.length - 1; k >= 0; k--) {
        const s = shapes[k];
        if (s.enabled === false) continue;
        const sx = U.shapeXf(rec.xf, s);
        if (U.shapeContains(sx, wx, wy)) return { node: n, shape: s, shapeId: s.id };
      }
      // 再看节点本体（图片尺寸或 w/h）
      const size = U.sizeOf(n, getImg && getImg(n.image));
      const dx = wx - rec.xf.x, dy = wy - rec.xf.y;
      const rad = -(rec.xf.angle || 0) * Math.PI / 180;
      const ca = Math.cos(rad), sa = Math.sin(rad);
      const lx = (dx * ca - dy * sa);
      const ly = (dx * sa + dy * ca);
      const hw = size.w * 0.5 * Math.abs(rec.xf.sx);
      const hh = size.h * 0.5 * Math.abs(rec.xf.sy);
      if (Math.abs(lx) <= hw && Math.abs(ly) <= hh) return { node: n, shape: null, shapeId: '' };
    }
    return null;
  };

  /* ---------------- 场景文件 / 节点 JSON ---------------- */
  // 只取节点自身字段（发给 /api/node 用，避免把整棵子树回传）
  U.nodePayload = function (n) {
    const out = {};
    Object.keys(U.NODE_DEFAULTS).forEach(function (k) {
      if (k === 'children' || k === 'shapes') return;
      if (n[k] !== undefined) out[k] = n[k];
    });
    // 后来新增的字段（tileset/tileW/cols/rows/data、anims、shape 的 kind/mask…）
    // 也要一起带上，否则存盘时会被白名单吞掉
    Object.keys(n).forEach(function (k) {
      if (k === 'children' || k === 'shapes') return;
      if (k in out) return;
      if (n[k] === undefined || typeof n[k] === 'function') return;
      out[k] = n[k];
    });
    return out;
  };

  U.shapePayload = function (s) {
    const out = {};
    Object.keys(U.SHAPE_DEFAULTS).forEach(function (k) {
      if (s[k] !== undefined) out[k] = s[k];
    });
    return out;
  };

  global.GGSNode = U;
})(window);
