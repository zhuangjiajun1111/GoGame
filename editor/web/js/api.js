/* 全局命名空间与通用工具 */
window.GGS = window.GGS || {};

(function (global) {
  const GGS = global.GGS;

  GGS.state = {
    project: null,
    manifest: null,
    files: [],
    symbols: [],
    tabs: [],          // { path, content, dirty, mode }
    activeTab: 'viewport',
    nodes: [],         // 当前正在编辑的节点树（项目根 或 场景文件）
    scenes: [],        // 场景文件名列表
    editScene: '',     // '' = 项目根节点树
    selectedNodeId: '',
    selectedShapeId: '',
    collapsed: {},     // 场景树折叠状态 id -> true
    running: false,
    consoleSince: 0,
    blockly: null,
    code: null,
    viewport: null,
    inspector: null
  };

  GGS.api = {
    get: function (url) {
      return fetch(url, { cache: 'no-store' }).then(function (r) { return r.json(); });
    },
    post: function (url, body) {
      return fetch(url, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(body || {})
      }).then(function (r) { return r.json(); });
    },
    postRaw: function (url, body) {
      return fetch(url, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(body || {})
      });
    }
  };

  GGS.toast = function (msg, kind, ms) {
    const el = document.createElement('div');
    el.className = 'toast ' + (kind || '');
    el.textContent = msg;
    const host = document.getElementById('toastHost');
    if (!host) return;
    host.appendChild(el);
    while (host.children.length > 4) host.removeChild(host.firstChild);
    setTimeout(function () {
      el.style.transition = 'opacity .3s';
      el.style.opacity = '0';
      setTimeout(function () { el.remove(); }, 320);
    }, ms || 2600);
  };

  GGS.modal = function (title, bodyHtml, onOk, okText) {
    const host = document.getElementById('modalHost');
    host.classList.remove('hidden');
    host.innerHTML = '<div class="modal"><h3>' + title + '</h3><div class="mbody">' + bodyHtml + '</div>' +
      '<div class="mfoot"><button class="btn" id="mCancel">取消</button>' +
      '<button class="btn primary" id="mOk">' + (okText || '确定') + '</button></div></div>';
    const close = function () { host.classList.add('hidden'); host.innerHTML = ''; };
    document.getElementById('mCancel').onclick = close;
    document.getElementById('mOk').onclick = function () {
      if (onOk && onOk(host) === false) return;
      close();
    };
    host.onclick = function (e) { if (e.target === host) close(); };
    const inp = host.querySelector('input[type=text]');
    if (inp) {
      inp.focus();
      inp.select();
      inp.onkeydown = function (e) { if (e.key === 'Enter') document.getElementById('mOk').click(); };
    }
    return { close: close, host: host };
  };

  GGS.consoleWrite = function (text, cls) {
    const body = document.getElementById('consoleBody');
    if (!body) return;
    const div = document.createElement('div');
    if (cls) div.className = cls;
    div.textContent = text;
    body.appendChild(div);
    while (body.children.length > 2000) body.removeChild(body.firstChild);
    body.scrollTop = body.scrollHeight;
  };

  GGS.setRunState = function (text, cls) {
    const el = document.getElementById('runState');
    if (!el) return;
    el.textContent = text;
    el.className = 'runstate ' + (cls || '');
  };

  GGS.escape = function (s) {
    return String(s === undefined || s === null ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  };
})(window);
