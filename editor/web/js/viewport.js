/* 场景视口：按节点树绘制（父节点带着子节点一起变换），
   画碰撞箱、支持点选 / 拖动 / 旋转 / 改碰撞箱偏移。
   这里的几何换算全部走 GGSNode，和引擎里的实现一致。 */
(function (global) {
  const U = global.GGSNode;

  function Viewport(canvas, opts) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.opts = opts || {};
    this.project = '';
    this.manifest = {};
    this.nodes = [];
    this.sceneName = '';
    this.world = { w: 960, h: 600 };
    this.bg = null;
    this.bgPath = '';
    this.bgW = 0;
    this.bgH = 0;
    this.bgMode = 'repeat';
    this.paint = null;          // { nodeId, tile, erase, autotile } 瓦片画笔
    this.images = {};
    this.selectedNode = '';
    this.selectedShape = '';
    this.showGrid = true;
    this.showShapes = true;
    this.zoom = 1;
    this.panX = 0;
    this.panY = 0;
    this.fitScale = 1;
    this.drag = null;
    this.shot = null;
    this.idx = { byId: {}, order: [] };
    this.bind();
    const self = this;
    global.addEventListener('resize', function () { self.resize(); });
  }

  /* ---------------- 基础 ---------------- */
  Viewport.prototype.resize = function () {
    const box = this.canvas.parentNode.getBoundingClientRect();
    const dpr = global.devicePixelRatio || 1;
    this.canvas.width = Math.max(1, Math.floor(box.width * dpr));
    this.canvas.height = Math.max(1, Math.floor(box.height * dpr));
    this.dpr = dpr;
    this.draw();
  };

  Viewport.prototype.setProject = function (project, manifest) {
    this.project = project;
    this.manifest = manifest || {};
    this.world = {
      w: (manifest.window && manifest.window.width) || 960,
      h: (manifest.window && manifest.window.height) || 600
    };
    this.bgPath = (manifest.background && manifest.background.image) || '';
    this.bg = null;
    this.images = {};
    if (this.bgPath) this.loadImage(this.bgPath, true);
    this.resize();
    this.fit();
    this.syncEmpty();
  };

  Viewport.prototype.setManifest = function (manifest) {
    this.manifest = manifest || {};
    this.world = {
      w: (manifest.window && manifest.window.width) || 960,
      h: (manifest.window && manifest.window.height) || 600
    };
    const bg = manifest.background || {};
    if ((bg.image || '') !== this.bgPath) {
      this.bgPath = bg.image || '';
      this.bg = null;
      if (this.bgPath) this.loadImage(this.bgPath, true);
    }
    this.bgW = bg.width || 0;
    this.bgH = bg.height || 0;
    this.bgMode = bg.mode || 'repeat';
    this.resize();
    this.draw();
  };

  Viewport.prototype.setNodes = function (nodes, sceneName) {
    this.nodes = nodes || [];
    this.sceneName = sceneName || '';
    const self = this;
    U.walk(this.nodes, function (n) {
      if (n.image) self.loadImage(n.image);
      if (n.tileset) self.loadImage(n.tileset);      // 瓦片地图用的是 tileset 字段
    });
    this.rebuild();
    this.draw();
    this.syncEmpty();
  };

  Viewport.prototype.rebuild = function () {
    this.idx = U.index(this.nodes || []);
  };

  // 节点/碰撞箱字段被检查器改动后，重新算一遍世界变换再画
  Viewport.prototype.refresh = function () {
    this.rebuild();
    this.draw();
  };

  Viewport.prototype.imgUrl = function (path) {
    return '/api/file?project=' + encodeURIComponent(this.project) +
      '&path=' + encodeURIComponent(path);
  };

  Viewport.prototype.loadImage = function (path, isBg) {
    const self = this;
    if (this.images[path]) {
      if (isBg && this.images[path].complete) { this.bg = this.images[path]; this.draw(); }
      return this.images[path];
    }
    const img = new Image();
    img.onload = function () { self.draw(); };
    img.onerror = function () { self.images[path] = null; };
    img.src = this.imgUrl(path);
    this.images[path] = img;
    if (isBg) this.bg = img;
    return img;
  };

  Viewport.prototype.syncEmpty = function () {
    const el = document.getElementById('vpEmpty');
    if (!el) return;
    el.style.display = (this.nodes.length || this.shot) ? 'none' : '';
  };

  Viewport.prototype.fit = function () {
    if (!this.world.w || !this.world.h) return;
    const pad = 40;
    const w = this.canvas.width / (this.dpr || 1);
    const h = this.canvas.height / (this.dpr || 1);
    const s = Math.min((w - pad) / this.world.w, (h - pad) / this.world.h);
    this.fitScale = s > 0 ? s : 1;
    this.zoom = 1;
    this.panX = (w - this.world.w * s) / 2;
    this.panY = (h - this.world.h * s) / 2;
    this.syncZoomLabel();
    this.draw();
  };

  Viewport.prototype.syncZoomLabel = function () {
    const el = document.getElementById('vpZoom');
    if (el) el.textContent = Math.round(this.scale() * 100) + '%';
  };

  Viewport.prototype.scale = function () { return this.fitScale * this.zoom; };

  Viewport.prototype.toWorld = function (sx, sy) {
    const s = this.scale();
    return { x: (sx - this.panX) / s, y: (sy - this.panY) / s };
  };

  /* ---------------- 绘制 ---------------- */
  Viewport.prototype.draw = function () {
    const ctx = this.ctx;
    if (!ctx) return;
    const dpr = this.dpr || 1;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    const W = this.canvas.width / dpr, H = this.canvas.height / dpr;
    ctx.clearRect(0, 0, W, H);

    const s = this.scale();
    const x0 = this.panX, y0 = this.panY;
    const ww = this.world.w * s, wh = this.world.h * s;

    ctx.save();
    ctx.shadowColor = 'rgba(0,0,0,.45)';
    ctx.shadowBlur = 18;
    ctx.fillStyle = '#0e1015';
    ctx.fillRect(x0, y0, ww, wh);
    ctx.restore();

    if (this.bg && this.bg.complete && this.bg.naturalWidth) {
      // 与引擎 drawBackground 对齐：支持自定义绘制尺寸与拉伸/居中
      const iw = (this.bgW > 0 ? this.bgW : this.bg.naturalWidth) * s;
      const ih = (this.bgH > 0 ? this.bgH : this.bg.naturalHeight) * s;
      const mode = this.bgMode || 'repeat';
      ctx.save();
      ctx.beginPath();
      ctx.rect(x0, y0, ww, wh);
      ctx.clip();
      if (mode === 'stretch') {
        ctx.drawImage(this.bg, x0, y0, ww, wh);
      } else if (mode === 'center') {
        ctx.drawImage(this.bg, x0 + (ww - iw) / 2, y0 + (wh - ih) / 2, iw, ih);
      } else {
        const repX = (mode === 'repeat' || mode === 'repeat-x');
        const repY = (mode === 'repeat' || mode === 'repeat-y');
        const tw = repX ? iw : ww, th = repY ? ih : wh;
        for (let y = y0; y < y0 + wh; y += th) {
          for (let x = x0; x < x0 + ww; x += tw) {
            ctx.drawImage(this.bg, x, y, tw, th);
          }
        }
      }
      ctx.restore();
    }

    if (this.showGrid) this.drawGrid(x0, y0, ww, wh, s);

    if (this.shot) {
      ctx.drawImage(this.shot, x0, y0, ww, wh);
      ctx.fillStyle = 'rgba(0,0,0,.55)';
      ctx.fillRect(x0 + 8, y0 + 8, 84, 20);
      ctx.fillStyle = '#9ad6ff';
      ctx.font = '11px "Microsoft YaHei", sans-serif';
      ctx.textAlign = 'left';
      ctx.textBaseline = 'middle';
      ctx.fillText('运行画面', x0 + 16, y0 + 19);
      ctx.strokeStyle = 'rgba(120,140,180,.35)';
      ctx.strokeRect(x0 + 0.5, y0 + 0.5, ww - 1, wh - 1);
      return;
    }

    if (this.sceneName) {
      ctx.fillStyle = 'rgba(20,24,34,.78)';
      ctx.fillRect(x0 + 10, y0 + 10, 108, 22);
      ctx.fillStyle = '#8fd0ff';
      ctx.font = '12px "Microsoft YaHei", sans-serif';
      ctx.textAlign = 'left';
      ctx.textBaseline = 'middle';
      ctx.fillText('场景 ' + this.sceneName, x0 + 20, y0 + 22);
    }

    // 瓦片地图先画（当作背景层）
    for (let i = 0; i < this.idx.order.length; i++) this.drawTilemap(this.idx.order[i], s);
    // 节点本体
    for (let i = 0; i < this.idx.order.length; i++) this.drawNode(this.idx.order[i], s);
    // 碰撞箱与层级连线画在本体之上
    if (this.showShapes) {
      for (let i = 0; i < this.idx.order.length; i++) this.drawShapes(this.idx.order[i], s);
    }
    this.drawLinks(s);

    const sel = this.idx.byId[this.selectedNode];
    if (sel) this.drawSelection(sel, s);

    ctx.strokeStyle = 'rgba(120,140,180,.35)';
    ctx.lineWidth = 1;
    ctx.strokeRect(x0 + 0.5, y0 + 0.5, ww - 1, wh - 1);
  };

  Viewport.prototype.drawGrid = function (x0, y0, ww, wh, s) {
    const ctx = this.ctx;
    ctx.save();
    ctx.beginPath();
    ctx.rect(x0, y0, ww, wh);
    ctx.clip();
    ctx.strokeStyle = 'rgba(120,140,180,.10)';
    ctx.lineWidth = 1;
    const step = 64 * s;
    if (step > 6) {
      for (let x = x0; x <= x0 + ww; x += step) {
        ctx.beginPath(); ctx.moveTo(x, y0); ctx.lineTo(x, y0 + wh); ctx.stroke();
      }
      for (let y = y0; y <= y0 + wh; y += step) {
        ctx.beginPath(); ctx.moveTo(x0, y); ctx.lineTo(x0 + ww, y); ctx.stroke();
      }
    }
    ctx.restore();
  };

  Viewport.prototype.toScreen = function (xf, s) {
    return { x: this.panX + xf.x * s, y: this.panY + xf.y * s };
  };

  Viewport.prototype.drawNode = function (rec, s) {
    const ctx = this.ctx;
    const n = rec.node;
    const xf = rec.xf;
    if (n.visible === false) return;
    const p = this.toScreen(xf, s);
    const rad = (xf.angle || 0) * Math.PI / 180;
    const img = n.image ? this.images[n.image] : null;
    const info = U.typeInfo(n.type);
    const selected = n.id === this.selectedNode;

    if (n.type === 'label') {
      const txt = n.text || '(空文字)';
      const size = Math.max(8, (+n.textSize || 16) * Math.abs(xf.sy) * s);
      ctx.save();
      ctx.font = size + 'px "Microsoft YaHei", sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillStyle = n.textColor || '#e8eeff';
      ctx.translate(p.x, p.y);
      ctx.rotate(rad);
      ctx.fillText(txt, 0, 0);
      ctx.restore();
      if (selected) {
        const w = ctx.measureText(txt).width;
        ctx.strokeStyle = '#4f8cff';
        ctx.setLineDash([3, 3]);
        ctx.strokeRect(p.x - w / 2 - 2, p.y - size / 2 - 2, w + 4, size + 4);
        ctx.setLineDash([]);
      }
      return;
    }

    if (n.type === 'anim') {
      // 动画节点：只画当前组的第一帧 + 虚框，避免把整张图集糊在画布上
      const clips = n.anims || [];
      const c0 = clips[0];
      const ac = Math.max(1, Math.round(n.cols || 1));
      const ar = Math.max(1, Math.round(n.rows || 1));
      let fw = 0, fh = 0;
      if (img && img.complete && img.naturalWidth) {
        fw = img.naturalWidth / ac;
        fh = img.naturalHeight / ar;
        const f = Math.max(0, Math.min(ac * ar - 1, c0 ? (+c0.from || 0) : 0));
        const sx = (f % ac) * fw, sy = Math.floor(f / ac) * fh;
        ctx.save();
        ctx.translate(p.x, p.y);
        ctx.rotate(rad);
        ctx.scale(xf.sx * s, xf.sy * s);
        ctx.globalAlpha = n.alpha === undefined ? 1 : (+n.alpha);
        ctx.drawImage(img, sx, sy, fw, fh, -fw / 2, -fh / 2, fw, fh);
        ctx.restore();
        ctx.globalAlpha = 1;
      }
      const bw = (fw || 12) * Math.abs(xf.sx) * s;
      const bh = (fh || 12) * Math.abs(xf.sy) * s;
      ctx.save();
      ctx.strokeStyle = selected ? '#4f8cff' : 'rgba(176,124,240,.8)';
      ctx.lineWidth = 1;
      ctx.setLineDash([4, 3]);
      ctx.strokeRect(p.x - bw / 2, p.y - bh / 2, bw, bh);
      ctx.setLineDash([]);
      ctx.restore();
      return;
    }

    if (img && img.complete && img.naturalWidth) {
      const iw = img.naturalWidth, ih = img.naturalHeight;
      ctx.save();
      ctx.translate(p.x, p.y);
      ctx.rotate(rad);
      ctx.scale(xf.sx * s, xf.sy * s);
      ctx.globalAlpha = n.alpha === undefined ? 1 : (+n.alpha);
      ctx.drawImage(img, -iw / 2, -ih / 2, iw, ih);
      ctx.restore();
      ctx.globalAlpha = 1;
    } else {
      const size = U.sizeOf(n, null);
      const dw = size.w * Math.abs(xf.sx) * s;
      const dh = size.h * Math.abs(xf.sy) * s;
      ctx.save();
      ctx.translate(p.x, p.y);
      ctx.rotate(rad);
      ctx.globalAlpha = n.alpha === undefined ? 1 : Math.max(0.25, +n.alpha || 0);
      if (n.type === 'actor') {
        ctx.fillStyle = 'rgba(90,160,240,.85)';
        roundRect(ctx, -dw / 2, -dh / 2, dw, dh, Math.max(2, 5 * s));
        ctx.fill();
      } else if (n.type === 'area') {
        ctx.fillStyle = 'rgba(38,198,218,.10)';
        ctx.fillRect(-dw / 2, -dh / 2, dw, dh);
        ctx.strokeStyle = 'rgba(38,198,218,.55)';
        ctx.setLineDash([5, 4]);
        ctx.lineWidth = 1;
        ctx.strokeRect(-dw / 2, -dh / 2, dw, dh);
        ctx.setLineDash([]);
      } else if (n.type === 'camera') {
        ctx.strokeStyle = 'rgba(176,124,240,.9)';
        ctx.lineWidth = 1.4;
        ctx.beginPath();
        ctx.moveTo(-9, 0); ctx.lineTo(9, 0);
        ctx.moveTo(0, -9); ctx.lineTo(0, 9);
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(0, 0, 11, 0, Math.PI * 2);
        ctx.stroke();
        ctx.setLineDash([3, 3]);
        ctx.strokeRect(-dw / 2, -dh / 2, dw, dh);
        ctx.setLineDash([]);
      } else if (n.type === 'shape') {
        // 碰撞箱节点：按真实形状画线框，方便直接拖
        const isCircle = (n.kind || 'rect') === 'circle';
        ctx.fillStyle = 'rgba(255,209,102,.20)';
        ctx.strokeStyle = n.enabled === false ? 'rgba(150,150,150,.5)' : 'rgba(255,209,102,.95)';
        ctx.lineWidth = 1.2;
        if (n.trigger) ctx.setLineDash([4, 3]);
        if (isCircle) {
          ctx.beginPath();
          ctx.arc(0, 0, Math.max(1, dw / 2), 0, Math.PI * 2);
          ctx.fill();
          ctx.stroke();
        } else {
          ctx.fillRect(-dw / 2, -dh / 2, dw, dh);
          ctx.strokeRect(-dw / 2, -dh / 2, dw, dh);
        }
        ctx.setLineDash([]);
      } else if (n.type === 'collision') {
        // 碰撞容器：只画一个包住所有子的虚线框，提示它是个分组
        const ba = U.collisionBounds ? U.collisionBounds(n) : null;
        const bw = Math.max(8, ba ? ba.w : 8) * Math.abs(xf.sx) * s;
        const bh = Math.max(8, ba ? ba.h : 8) * Math.abs(xf.sy) * s;
        ctx.strokeStyle = 'rgba(255,159,90,.65)';
        ctx.lineWidth = 1;
        ctx.setLineDash([3, 4]);
        ctx.strokeRect(-bw / 2, -bh / 2, bw, bh);
        ctx.setLineDash([]);
      } else {
        ctx.strokeStyle = selected ? 'rgba(140,190,255,.9)' : 'rgba(139,147,167,.45)';
        ctx.lineWidth = 1;
        ctx.setLineDash([4, 4]);
        ctx.strokeRect(-dw / 2, -dh / 2, dw, dh);
        ctx.setLineDash([]);
      }
      ctx.restore();
      ctx.globalAlpha = 1;
      if (n.type === 'actor' && dw > 26 && dh > 14) {
        ctx.fillStyle = 'rgba(255,255,255,.92)';
        ctx.font = Math.max(9, Math.min(13, 10 * s)) + 'px "Microsoft YaHei", sans-serif';
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        ctx.fillText(n.name || n.type, p.x, p.y);
      }
    }

    // 名字标签
    if (s > 0.35) {
      const size = U.sizeOf(n, img && img.naturalWidth ? img : null);
      ctx.fillStyle = selected ? '#bcd8ff' : 'rgba(200,214,240,.72)';
      ctx.font = '10px "Microsoft YaHei", sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'top';
      ctx.fillText(n.name || n.type, p.x, p.y + size.h * Math.abs(xf.sy) * s / 2 + 3);
    }
    void info;
  };

  // 画瓦片地图（和引擎一致：节点中心对齐地图中心）
  Viewport.prototype.drawTilemap = function (rec, s) {
    const n = rec.node;
    if (!n || n.type !== 'tilemap' || n.visible === false) return;
    const img = n.tileset ? this.images[n.tileset] : null;
    if (!img || !img.complete || !img.naturalWidth) return;
    const tw = +n.tileW || 32, th = +n.tileH || 32;
    const cols = +n.cols || 0, rows = +n.rows || 0;
    if (!cols || !rows) return;
    const data = n.data || [];
    const sheetCols = Math.max(1, Math.floor(img.naturalWidth / tw));
    const ctx = this.ctx;
    const p = this.toScreen(rec.xf, s);
    const sc = s * (rec.xf.sx || 1);
    const sr = s * (rec.xf.sy || 1);
    const x0 = p.x - (cols * tw / 2) * sc;
    const y0 = p.y - (rows * th / 2) * sr;
    ctx.save();
    for (let r = 0; r < rows; r++) {
      for (let c = 0; c < cols; c++) {
        const idx = data[r * cols + c] | 0;
        if (idx <= 0) continue;
        const rc = U.tileRect(idx, sheetCols, tw, th);
        ctx.drawImage(img, rc.sx, rc.sy, tw, th, x0 + c * tw * sc, y0 + r * th * sr, tw * sc, th * sr);
      }
    }
    // 网格线：放大时看得清格子，方便对齐
    if (s > 0.45) {
      ctx.strokeStyle = 'rgba(120,200,180,.18)';
      ctx.lineWidth = 1;
      ctx.beginPath();
      for (let c = 0; c <= cols; c++) { ctx.moveTo(x0 + c * tw * sc, y0); ctx.lineTo(x0 + c * tw * sc, y0 + rows * th * sr); }
      for (let r = 0; r <= rows; r++) { ctx.moveTo(x0, y0 + r * th * sr); ctx.lineTo(x0 + cols * tw * sc, y0 + r * th * sr); }
      ctx.stroke();
    }
    // 画笔高亮当前格子
    if (this.hoverCell && this.hoverCell.nodeId === n.id) {
      ctx.strokeStyle = '#4fd1a5';
      ctx.lineWidth = 2;
      ctx.strokeRect(x0 + this.hoverCell.col * tw * sc, y0 + this.hoverCell.row * th * sr, tw * sc, th * sr);
    }
    ctx.restore();
  };

  // 屏幕坐标 → 某个瓦片地图的格子
  Viewport.prototype.cellAt = function (rec, s, sx, sy) {
    const n = rec.node;
    const tw = +n.tileW || 32, th = +n.tileH || 32;
    const cols = +n.cols || 0, rows = +n.rows || 0;
    const p = this.toScreen(rec.xf, s);
    const sc = s * (rec.xf.sx || 1), sr = s * (rec.xf.sy || 1);
    const x0 = p.x - (cols * tw / 2) * sc;
    const y0 = p.y - (rows * th / 2) * sr;
    const col = Math.floor((sx - x0) / (tw * sc));
    const row = Math.floor((sy - y0) / (th * sr));
    if (col < 0 || row < 0 || col >= cols || row >= rows) return null;
    return { nodeId: n.id, col: col, row: row };
  };

  // 画笔目标：只在指定的那张瓦片地图上生效
  Viewport.prototype.paintTargetAt = function (sx, sy) {
    if (!this.paint) return null;
    const rec = this.idx.byId[this.paint.nodeId];
    if (!rec || rec.node.type !== 'tilemap') return null;
    const s = this.zoom || 1;
    return this.cellAt(rec, s, sx, sy);
  };

  Viewport.prototype.paintAt = function (cell, idx) {
    if (!cell) return;
    const rec = this.idx.byId[cell.nodeId];
    if (!rec) return;
    const n = rec.node;
    const cols = +n.cols || 0;
    if (!n.data) n.data = [];
    const k = cell.row * cols + cell.col;
    while (n.data.length <= k) n.data.push(0);
    // 同一块瓦片也允许重画：自动拼接要靠这一步把角/边换成对的
    const same = (n.data[k] === idx);
    if (same && !(this.paint && this.paint.autotile && n.terrain)) return;
    n.data[k] = idx;

    // 自动拼接：画完这一格，重新按邻接关系给它和四周换图块。
    // 顺序很重要——先把格子填上，再算掩码，否则算出来的是填之前的状态。
    if (this.paint && this.paint.autotile && n.terrain && idx > 0) {
      this.autoTileAt(n, cell.col, cell.row);
      this.autoTileAt(n, cell.col - 1, cell.row);
      this.autoTileAt(n, cell.col + 1, cell.row);
      this.autoTileAt(n, cell.col, cell.row - 1);
      this.autoTileAt(n, cell.col, cell.row + 1);
    }

    if (this.opts.onPaintTile) this.opts.onPaintTile(n, cell.col, cell.row, idx);
    this.draw();
  };

  // 按四周有没有同地形，把这一个格子换成对应的「角/边/内部」瓦片
  Viewport.prototype.autoTileAt = function (n, col, row) {
    const cols = +n.cols || 0, rows = +n.rows || 0;
    if (col < 0 || row < 0 || col >= cols || row >= rows) return;
    const data = n.data || [];
    if ((data[row * cols + col] | 0) <= 0) return;
    const mask = U.terrainMask(n, col, row);
    const t = U.terrainTile(n, mask);
    if (t > 0) data[row * cols + col] = t;
  };

  Viewport.prototype.setPaint = function (paint) {
    this.paint = paint || null;
    if (!this.paint) { this.hoverCell = null; }
  };

  Viewport.prototype.drawShapes = function (rec, s) {
    const ctx = this.ctx;
    const n = rec.node;
    if (n.visible === false) return;
    const shapes = n.shapes || [];
    for (let i = 0; i < shapes.length; i++) {
      const sh = shapes[i];
      const isSel = sh.id === this.selectedShape;
      const xf = U.shapeXf(rec.xf, sh);
      const px = this.panX + xf.cx * s;
      const py = this.panY + xf.cy * s;
      const rad = xf.ang * Math.PI / 180;
      let color = '#ffd166';
      if (sh.trigger) color = '#26c6da';
      else if (sh.solid === false) color = '#9aa4b8';
      if (sh.enabled === false) color = '#5b6272';
      ctx.save();
      ctx.translate(px, py);
      ctx.rotate(rad);
      ctx.lineWidth = isSel ? 2 : 1;
      ctx.setLineDash(sh.trigger || sh.enabled === false ? [5, 4] : []);
      ctx.strokeStyle = isSel ? '#ffffff' : hexA(color, 0.85);
      ctx.fillStyle = hexA(color, isSel ? 0.20 : 0.10);
      if (xf.circle) {
        ctx.beginPath();
        ctx.arc(0, 0, Math.max(1, xf.r * s), 0, Math.PI * 2);
        ctx.fill();
        ctx.stroke();
        ctx.beginPath();
        ctx.moveTo(-3, 0); ctx.lineTo(3, 0);
        ctx.moveTo(0, -3); ctx.lineTo(0, 3);
        ctx.stroke();
      } else {
        const hw = Math.max(1, xf.hw * s), hh = Math.max(1, xf.hh * s);
        ctx.fillRect(-hw, -hh, hw * 2, hh * 2);
        ctx.strokeRect(-hw, -hh, hw * 2, hh * 2);
        if (isSel) {
          ctx.setLineDash([]);
          ctx.fillStyle = '#ffffff';
          [[-hw, -hh], [hw, -hh], [-hw, hh], [hw, hh]].forEach(function (pt) {
            ctx.fillRect(pt[0] - 2.5, pt[1] - 2.5, 5, 5);
          });
        }
      }
      ctx.restore();
    }
  };

  Viewport.prototype.drawLinks = function (s) {
    const rec = this.idx.byId[this.selectedNode];
    if (!rec) return;
    const ctx = this.ctx;
    ctx.save();
    ctx.strokeStyle = 'rgba(79,140,255,.35)';
    ctx.lineWidth = 1;
    ctx.setLineDash([3, 4]);
    const p = this.toScreen(rec.xf, s);
    if (rec.parent) {
      const pp = this.toScreen(this.idx.byId[rec.parent.id].xf, s);
      ctx.beginPath();
      ctx.moveTo(pp.x, pp.y);
      ctx.lineTo(p.x, p.y);
      ctx.stroke();
    }
    (rec.node.children || []).forEach(function (c) {
      const cr = this.idx.byId[c.id];
      if (!cr) return;
      const cp = this.toScreen(cr.xf, s);
      ctx.beginPath();
      ctx.moveTo(p.x, p.y);
      ctx.lineTo(cp.x, cp.y);
      ctx.stroke();
    }, this);
    ctx.restore();
  };

  Viewport.prototype.drawSelection = function (rec, s) {
    const ctx = this.ctx;
    const n = rec.node;
    const xf = rec.xf;
    const size = U.sizeOf(n, n.image && this.images[n.image] && this.images[n.image].naturalWidth ? this.images[n.image] : null);
    const p = this.toScreen(xf, s);
    const dw = size.w * Math.abs(xf.sx) * s;
    const dh = size.h * Math.abs(xf.sy) * s;
    ctx.save();
    ctx.translate(p.x, p.y);
    ctx.rotate((xf.angle || 0) * Math.PI / 180);
    ctx.strokeStyle = '#4f8cff';
    ctx.lineWidth = 1.5;
    ctx.setLineDash([5, 4]);
    ctx.strokeRect(-dw / 2 - 3, -dh / 2 - 3, dw + 6, dh + 6);
    ctx.setLineDash([]);
    ctx.fillStyle = '#4f8cff';
    [[-dw / 2 - 3, -dh / 2 - 3], [dw / 2 + 3, -dh / 2 - 3],
     [-dw / 2 - 3, dh / 2 + 3], [dw / 2 + 3, dh / 2 + 3]].forEach(function (pt) {
      ctx.fillRect(pt[0] - 2.5, pt[1] - 2.5, 5, 5);
    });
    // 朝向指示（旋转手柄）
    ctx.beginPath();
    ctx.moveTo(0, -dh / 2 - 3);
    ctx.lineTo(0, -dh / 2 - 18);
    ctx.strokeStyle = 'rgba(79,140,255,.7)';
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(0, -dh / 2 - 20, 3.5, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();

    // 世界坐标提示
    ctx.fillStyle = 'rgba(79,140,255,.95)';
    ctx.font = '11px "Microsoft YaHei", sans-serif';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(Math.round(xf.x) + ', ' + Math.round(xf.y), p.x + dw / 2 + 8, p.y - dh / 2 - 6);
  };

  /* ---------------- 交互 ---------------- */
  Viewport.prototype.bind = function () {
    const self = this;
    const cv = this.canvas;

    cv.addEventListener('mousedown', function (e) {
      const box = cv.getBoundingClientRect();
      const sx = e.clientX - box.left, sy = e.clientY - box.top;
      if (e.button === 1) {
        self.drag = { mode: 'pan', sx: sx, sy: sy, panX: self.panX, panY: self.panY };
        e.preventDefault();
        return;
      }
      // 瓦片画笔优先：左键画、右键擦，Shift+拖动画直线
      if (self.paint) {
        const target = self.paintTargetAt(sx, sy);
        if (target) {
          self.drag = { mode: 'paint', last: target, erase: e.button === 2 };
          self.paintAt(target, e.button === 2 ? 0 : self.paint.tile);
          e.preventDefault();
          return;
        }
      }
      const w = self.toWorld(sx, sy);
      const hit = U.hitTest(self.idx, w.x, w.y, function (path) { return path ? self.images[path] : null; });
      if (!hit) {
        self.select('', '');
        if (self.opts.onSelect) self.opts.onSelect('', '');
        self.draw();
        return;
      }
      const rec = self.idx.byId[hit.node.id];
      const selectedRec = self.idx.byId[self.selectedNode];
      self.selectedNode = hit.node.id;
      self.selectedShape = hit.shapeId || '';
      if (self.opts.onSelect) self.opts.onSelect(hit.node.id, self.selectedShape);

      if (e.shiftKey && rec) {
        // 旋转：按鼠标相对节点中心的角度算
        const dx = w.x - rec.xf.x, dy = w.y - rec.xf.y;
        const base = (rec.parent ? self.idx.byId[rec.parent.id].xf.angle : 0);
        self.drag = { mode: 'rotate', id: hit.node.id, start: Math.atan2(dy, dx) * 180 / Math.PI, baseAngle: +hit.node.angle || 0, base: base };
      } else if (e.altKey && hit.shape) {
        // 拖碰撞箱：记住「鼠标 - 箱子偏移」的差值，拖起来才不会跳
        const loc = shapeLocal(rec, w.x, w.y);
        self.drag = {
          mode: 'shape', id: hit.node.id, shapeId: hit.shape.id,
          grabX: loc.x - (+hit.shape.ox || 0), grabY: loc.y - (+hit.shape.oy || 0)
        };
      } else if (rec) {
        self.drag = { mode: 'move', id: hit.node.id, dx: w.x - rec.xf.x, dy: w.y - rec.xf.y };
      }
      self.draw();
    });

    cv.addEventListener('mousemove', function (e) {
      const box = cv.getBoundingClientRect();
      const sx = e.clientX - box.left, sy = e.clientY - box.top;
      if (self.paint && !self.drag) {
        const t = self.paintTargetAt(sx, sy);
        const changed = JSON.stringify(t) !== JSON.stringify(self.hoverCell);
        self.hoverCell = t;
        if (changed) self.draw();
      }
      if (!self.drag) return;
      if (self.drag.mode === 'paint') {
        const t = self.paintTargetAt(sx, sy);
        if (t) {
          // 两点之间补上中间的格子，快速拖也不留缝
          const from = self.drag.last || t;
          const steps = Math.max(Math.abs(t.col - from.col), Math.abs(t.row - from.row));
          for (let i = 1; i <= steps; i++) {
            const cc = Math.round(from.col + (t.col - from.col) * i / steps);
            const rr = Math.round(from.row + (t.row - from.row) * i / steps);
            self.paintAt({ nodeId: t.nodeId, col: cc, row: rr }, self.drag.erase ? 0 : self.paint.tile);
          }
          self.drag.last = t;
        }
        return;
      }
      const w = self.toWorld(sx, sy);
      const d = self.drag;
      if (d.mode === 'pan') {
        self.panX = d.panX + (sx - d.sx);
        self.panY = d.panY + (sy - d.sy);
        self.draw();
        return;
      }
      const rec = self.idx.byId[d.id];
      if (!rec) return;
      if (d.mode === 'move') {
        const local = U.worldToLocal(self.idx, d.id, w.x - d.dx, w.y - d.dy);
        rec.node.x = Math.round(local.x);
        rec.node.y = Math.round(local.y);
        self.rebuild();
        self.draw();
        if (self.opts.onMove) self.opts.onMove(d.id, rec.node.x, rec.node.y);
      } else if (d.mode === 'rotate') {
        const cur = Math.atan2(w.y - rec.xf.y, w.x - rec.xf.x) * 180 / Math.PI;
        let ang = d.baseAngle + (cur - d.start);
        if (e.ctrlKey) ang = Math.round(ang / 15) * 15;
        rec.node.angle = Math.round(ang * 10) / 10;
        self.rebuild();
        self.draw();
        if (self.opts.onMove) self.opts.onMove(d.id, rec.node.x, rec.node.y);
      } else if (d.mode === 'shape') {
        const sh = (rec.node.shapes || []).filter(function (x) { return x.id === d.shapeId; })[0];
        if (!sh) return;
        const loc = shapeLocal(rec, w.x, w.y);
        sh.ox = Math.round(loc.x - d.grabX);
        sh.oy = Math.round(loc.y - d.grabY);
        self.draw();
        if (self.opts.onShapeMove) self.opts.onShapeMove(d.id, sh.id, sh.ox, sh.oy);
      }
    });

    global.addEventListener('mouseup', function () {
      const d = self.drag;
      self.drag = null;
      if (!d) return;
      if (d.mode === 'paint') { if (self.opts.onPaintEnd) self.opts.onPaintEnd(); return; }
      if (d.mode === 'shape' && self.opts.onShapeMoveEnd) self.opts.onShapeMoveEnd(d.id, d.shapeId);
      else if (d.mode === 'move' && self.opts.onMoveEnd) self.opts.onMoveEnd(d.id);
      else if (d.mode === 'rotate' && self.opts.onMoveEnd) self.opts.onMoveEnd(d.id);
    });

    cv.addEventListener('contextmenu', function (e) {
      if (self.paint) e.preventDefault();
    });

    cv.addEventListener('wheel', function (e) {
      e.preventDefault();
      const box = cv.getBoundingClientRect();
      const sx = e.clientX - box.left, sy = e.clientY - box.top;
      const before = self.toWorld(sx, sy);
      const k = e.deltaY < 0 ? 1.12 : 1 / 1.12;
      self.zoom = Math.min(6, Math.max(0.2, self.zoom * k));
      const ns = self.scale();
      self.panX = sx - before.x * ns;
      self.panY = sy - before.y * ns;
      self.syncZoomLabel();
      self.draw();
    }, { passive: false });

    cv.addEventListener('dblclick', function (e) {
      const box = cv.getBoundingClientRect();
      const w = self.toWorld(e.clientX - box.left, e.clientY - box.top);
      const hit = U.hitTest(self.idx, w.x, w.y, function (path) { return path ? self.images[path] : null; });
      if (hit && self.opts.onOpenScript) self.opts.onOpenScript(hit.node.id);
    });
  };

  Viewport.prototype.select = function (nodeId, shapeId) {
    this.selectedNode = nodeId || '';
    this.selectedShape = shapeId || '';
    this.draw();
  };

  Viewport.prototype.setScreenshot = function (img) {
    this.shot = img || null;
    this.syncEmpty();
    this.draw();
  };

  Viewport.prototype.setGrid = function (on) {
    this.showGrid = !!on;
    this.draw();
  };

  Viewport.prototype.setShapesVisible = function (on) {
    this.showShapes = !!on;
    this.draw();
  };

  /* ---------------- 小工具 ---------------- */
  // 世界坐标 -> 节点本地偏移（抵消父/自身旋转和缩放），用于拖碰撞箱
  function shapeLocal(rec, wx, wy) {
    const dx = wx - rec.xf.x, dy = wy - rec.xf.y;
    const rad = -(rec.xf.angle || 0) * Math.PI / 180;
    const ca = Math.cos(rad), sa = Math.sin(rad);
    return {
      x: (dx * ca - dy * sa) / (rec.xf.sx || 1),
      y: (dx * sa + dy * ca) / (rec.xf.sy || 1)
    };
  }

  function roundRect(ctx, x, y, w, h, r) {
    r = Math.min(r, Math.abs(w) / 2, Math.abs(h) / 2);
    ctx.beginPath();
    if (ctx.roundRect) { ctx.roundRect(x, y, w, h, r); return; }
    ctx.moveTo(x + r, y);
    ctx.lineTo(x + w - r, y);
    ctx.quadraticCurveTo(x + w, y, x + w, y + r);
    ctx.lineTo(x + w, y + h - r);
    ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
    ctx.lineTo(x + r, y + h);
    ctx.quadraticCurveTo(x, y + h, x, y + h - r);
    ctx.lineTo(x, y + r);
    ctx.quadraticCurveTo(x, y, x + r, y);
  }

  function hexA(hex, a) {
    const h = hex.replace('#', '');
    const r = parseInt(h.substring(0, 2), 16);
    const g = parseInt(h.substring(2, 4), 16);
    const b = parseInt(h.substring(4, 6), 16);
    return 'rgba(' + r + ',' + g + ',' + b + ',' + a + ')';
  }

  global.GGSViewport = {
    create: function (canvas, opts) { return new Viewport(canvas, opts); }
  };
})(window);
