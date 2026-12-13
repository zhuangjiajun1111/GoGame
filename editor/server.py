#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""GoGame Studio 编辑器本地服务

只依赖 Python 标准库（3.8+），不需要 pip 安装任何东西。

分工：
  引擎  engine/bin/ggplayer.exe   负责编译/运行/导出（C++）
  本服务                           负责文件读写、进程托管、Git、联网下载
  前端  editor/web/                纯 HTML/CSS/JS（Blockly + Monaco 已内置到 web/vendor）

所有接口都在本文件内，前端只跟它通信，方便以后换 UI 或做远程编辑。
"""
import json
import os
import sys
import threading
import time
import subprocess
import base64
import mimetypes
import hashlib
import tempfile
import urllib.request
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.abspath(__file__))
GAME_ROOT = os.path.dirname(ROOT)
PROJECTS = os.path.join(GAME_ROOT, 'projects')
PLAYER = os.path.join(GAME_ROOT, 'engine', 'bin', 'ggplayer.exe')
WEB = os.path.join(ROOT, 'web')
PORT = int(os.environ.get('GGS_PORT', '8613'))

TEXT_EXT = {'.ggs', '.txt', '.md', '.json', '.csv', '.scene'}
IMAGE_EXT = {'.png', '.bmp', '.tga', '.jpg', '.jpeg', '.gif'}
AUDIO_EXT = {'.wav', '.mp3', '.ogg'}
DOWNLOAD_EXT = IMAGE_EXT | AUDIO_EXT | {'.txt', '.json', '.md'}

SPAWN_LOCK = threading.Lock()

# Windows: 不继承/不新建控制台窗口。宿主控制台可能已经关闭，
# 那时子进程会以 rc=5（拒绝访问）直接退出；同时也能避免游戏启动时闪黑框。
NO_WINDOW = 0x08000000 if os.name == 'nt' else 0


def popen(cmd, **kw):
    """串行启动子进程：Windows 下多线程同时 CreateProcess 会抢句柄（rc=5 且无输出）"""
    if kw.get('creationflags') is None:
        kw['creationflags'] = NO_WINDOW
    if kw.get('stdin') is None:
        kw['stdin'] = subprocess.DEVNULL
    with SPAWN_LOCK:
        return subprocess.Popen(cmd, **kw)


def _spawn_with_output(cmd, cwd, out_path, timeout, hide):
    """启动一次，stdout 落到文件。hide=True 用 CREATE_NO_WINDOW，
    否则用 STARTUPINFO 的隐藏窗口（宿主没有控制台时更稳）。"""
    kw = {'cwd': cwd, 'stdout': None, 'stderr': subprocess.STDOUT, 'stdin': subprocess.DEVNULL}
    if os.name == 'nt':
        if hide:
            kw['creationflags'] = NO_WINDOW
        else:
            si = subprocess.STARTUPINFO()
            si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            si.wShowWindow = 0          # SW_HIDE
            kw['startupinfo'] = si
    with open(out_path, 'wb') as fo:
        kw['stdout'] = fo
        p = popen(cmd, **kw)
        p.wait(timeout=timeout)
    with open(out_path, 'rb') as fi:
        return p.returncode, fi.read()


def run_capture(cmd, cwd=None, timeout=60):
    """运行子进程并收集输出。用临时文件而不是管道：
    在无控制台的宿主进程里，Windows 管道偶发失效。
    宿主控制台被关掉时子进程会直接 rc=5（拒绝访问、无输出），
    所以失败就换一种启动方式再试几轮，不要一次失败就当真的失败。"""
    tmp = None
    try:
        fd, tmp = tempfile.mkstemp(prefix='ggs_out_', suffix='.txt')
        os.close(fd)
        code, data = 0, b''
        # 尝试序列：先无控制台，再隐藏窗口，交替几轮
        for attempt, hide in enumerate((True, False, True, False)):
            try:
                code, data = _spawn_with_output(cmd, cwd, tmp, timeout, hide)
            except Exception as e:
                sys.stderr.write('run_capture 第 %d 次失败 %s: %r\n' % (attempt + 1, cmd, e))
                sys.stderr.flush()
                code, data = -1, b''
            if code == 0 and data:
                return code, data.decode('utf-8', 'replace')
            if code not in (5, -1) or data:
                break                   # 真的报错了（有输出），不用再试
            time.sleep(0.15)
        return code, data.decode('utf-8', 'replace')
    except Exception as e:
        sys.stderr.write('run_capture 失败 %s: %r\n' % (cmd, e))
        sys.stderr.flush()
        return -1, str(e)
    finally:
        if tmp:
            try:
                os.remove(tmp)
            except Exception:
                pass


def ensure_dirs():
    if not os.path.isdir(PROJECTS):
        os.makedirs(PROJECTS)


def safe_project_dir(name):
    if not name:
        return None
    name = name.replace('\\', '/').strip('/')
    if '..' in name or name.startswith('.') or '/' in name:
        return None
    p = os.path.join(PROJECTS, name)
    if not os.path.isdir(p):
        return None
    return p


# ---------------------------------------------------------------- 外部项目
# projects/ 里的项目直接用目录名当键；磁盘上任意位置的项目用 "ext-哈希" 当键，
# 真实路径记在 editor/.external.json 里。这样前端不用关心项目到底在哪。
EXTERNAL_FILE = os.path.join(ROOT, '.external.json')


def load_external():
    try:
        with open(EXTERNAL_FILE, 'r', encoding='utf-8') as f:
            d = json.load(f)
        if not isinstance(d, dict):
            return {}
    except Exception:
        return {}
    # 目录没了（U 盘拔了 / 手动删了）就别再挂在列表里，顺手把登记表清干净
    alive = {k: v for k, v in d.items() if isinstance(v, str) and os.path.isdir(v)}
    if len(alive) != len(d):
        save_external(alive)
    return alive


def save_external(d):
    try:
        with open(EXTERNAL_FILE, 'w', encoding='utf-8') as f:
            json.dump(d, f, ensure_ascii=False, indent=1)
    except Exception:
        pass


EXTERNAL = load_external()


def project_key(path):
    """磁盘路径 -> 项目键。projects/ 里面返回目录名，外面返回 ext-xxx"""
    ap = os.path.abspath(path)
    base = os.path.abspath(PROJECTS)
    rel = None
    try:
        rel = os.path.relpath(ap, base)
    except Exception:
        rel = None
    if rel and not rel.startswith('..') and os.sep not in rel and rel != '.':
        return rel
    key = 'ext-' + hashlib.md5(ap.lower().encode('utf-8')).hexdigest()[:10]
    EXTERNAL[key] = ap
    save_external(EXTERNAL)
    return key


def resolve_project(key):
    if not key:
        return None
    if key in EXTERNAL:
        p = EXTERNAL[key]
        return p if os.path.isdir(p) else None
    return safe_project_dir(key)


def looks_like_project(d):
    return os.path.isfile(os.path.join(d, 'project.json')) or os.path.isfile(os.path.join(d, 'main.ggs'))


def list_drives():
    out = []
    if os.name == 'nt':
        for c in 'CDEFGHIJKLMNOPQRSTUVWXYZ':
            p = c + ':\\'
            if os.path.isdir(p):
                out.append({'name': p, 'path': p})
    else:
        out.append({'name': '/', 'path': '/'})
    return out



def safe_rel(path):
    if path is None:
        return None
    path = path.replace('\\', '/')
    while path.startswith('./'):
        path = path[2:]
    path = path.strip('/')
    if '..' in path.split('/'):
        return None
    return path


class Runner(object):
    def __init__(self):
        self.proc = None
        self.lines = []
        self.lock = threading.Lock()
        self.cwd = None
        self.started = 0

    def _reader(self, proc):
        try:
            while True:
                raw = proc.stdout.readline()
                if not raw:
                    break
                try:
                    text = raw.decode('utf-8', 'replace')
                except Exception:
                    text = str(raw)
                text = text.rstrip('\r\n')
                with self.lock:
                    self.lines.append(text)
                    if len(self.lines) > 3000:
                        del self.lines[:1000]
        except Exception:
            pass
        try:
            proc.stdout.close()
        except Exception:
            pass

    def start(self, cmd, cwd):
        self.stop()
        with self.lock:
            self.lines = []
        env = dict(os.environ)
        env['PYTHONIOENCODING'] = 'utf-8'
        self.proc = popen(cmd, cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, env=env)
        self.cwd = cwd
        self.started = time.time()
        t = threading.Thread(target=self._reader, args=(self.proc,))
        t.daemon = True
        t.start()
        return True

    def stop(self):
        if self.proc is not None:
            try:
                if self.proc.poll() is None:
                    self.proc.terminate()
                    try:
                        self.proc.wait(timeout=2)
                    except Exception:
                        self.proc.kill()
            except Exception:
                pass
            self.proc = None
        return True

    def state(self):
        running = self.proc is not None and self.proc.poll() is None
        code = None
        if self.proc is not None and self.proc.poll() is not None:
            code = self.proc.returncode
        with self.lock:
            lines = list(self.lines)
        return running, code, lines


RUNNER = Runner()
SYMBOLS_CACHE = [None]
SYMBOLS_MTIME = [None]
AST_CACHE = {}
SHOT_CACHE = {}


# ---------------------------------------------------------------- 项目清单
DEFAULT_MANIFEST = {
    'name': 'project',
    'engine': '1.0.0',
    'window': {'width': 960, 'height': 600, 'title': '我的游戏', 'fps': 60},
    'background': {'image': '', 'mode': 'repeat'},
    'splash': {'text': '', 'duration': 0, 'fade': 0.3},
    'encrypt': True,
    'files': [],
    'nodes': [],
    'startScene': '',
}


def manifest_path(d):
    return os.path.join(d, 'project.json')


NODE_DEFAULTS = {
    'id': '', 'name': '', 'type': 'actor',
    'x': 0, 'y': 0, 'angle': 0, 'z': 0, 'alpha': 1, 'scale': 1,
    'visible': True, 'fixedScreen': False,
    'image': '', 'script': '', 'tag': '', 'w': 0, 'h': 0,
    'body': '', 'mass': 1, 'restitution': 0, 'friction': 0.2,
    'gravityScale': 1, 'solid': False, 'speed': 0,
    'text': '', 'textSize': 16, 'textColor': '',
    'shapes': [], 'children': [], 'scene': '',
}

SHAPE_DEFAULTS = {
    'id': '', 'name': 'body', 'kind': 'rect',
    'w': 32, 'h': 32, 'r': 16, 'ox': 0, 'oy': 0, 'angle': 0,
    'enabled': True, 'solid': True, 'trigger': False,
    'layer': 1, 'mask': 2147483647,
}

_node_seq = [0]


def _new_id(prefix):
    _node_seq[0] += 1
    return '%s%d' % (prefix, _node_seq[0])


def _norm_shape(sh):
    out = dict(SHAPE_DEFAULTS)
    for k, v in (sh or {}).items():
        out[k] = v
    if not out.get('id'):
        out['id'] = _new_id('s')
    return out


def _norm_node(n):
    out = dict(NODE_DEFAULTS)
    for k, v in (n or {}).items():
        out[k] = v
    if not out.get('id'):
        out['id'] = _new_id('n')
    if not isinstance(out.get('shapes'), list):
        out['shapes'] = []
    out['shapes'] = [_norm_shape(x) for x in out['shapes'] if isinstance(x, dict)]
    # 碰撞箱节点：补上自己的字段（不写进其它类型的节点，免得 JSON 里到处是没用的键）
    if out.get('type') == 'shape':
        given = (n or {})
        out.setdefault('kind', 'rect')
        out.setdefault('enabled', True)
        out.setdefault('trigger', False)
        if 'solid' not in given:                      # 箱子默认是挡人的
            out['solid'] = not out.get('trigger', False)
        out.setdefault('layer', 1)
        out.setdefault('mask', 2147483647)
        out['w'] = out.get('w') or 32
        out['h'] = out.get('h') or (out['w'] if out.get('kind') == 'circle' else 16)
    if not isinstance(out.get('children'), list):
        out['children'] = []
    out['children'] = [_norm_node(c) for c in out['children'] if isinstance(c, dict)]
    return out


def walk_nodes(nodes, parent=None, out=None):
    """深度优先展开成 [{node, parent}]，parent 是父节点的 id（根为 None）"""
    if out is None:
        out = []
    for n in nodes or []:
        out.append({'node': n, 'parent': parent})
        walk_nodes(n.get('children'), n.get('id'), out)
    return out


def find_node_entry(nodes, node_id):
    for e in walk_nodes(nodes):
        if e['node'].get('id') == node_id:
            return e
    return None


def find_node_list(nodes, node_id):
    """返回 (兄弟数组, 下标)；找不到返回 (None, -1)"""
    for i, n in enumerate(nodes or []):
        if n.get('id') == node_id:
            return nodes, i
        sub, idx = find_node_list(n.get('children'), node_id)
        if idx >= 0:
            return sub, idx
    return None, -1


def all_node_names(nodes, out=None):
    if out is None:
        out = set()
    for n in nodes or []:
        nm = (n.get('name') or '').strip()
        if nm:
            out.add(nm)
        all_node_names(n.get('children'), out)
    return out


def count_nodes(nodes):
    return len(walk_nodes(nodes))


def read_manifest(d):
    """读 project.json；没有就按目录里的 .ggs 生成一份（兼容老项目）"""
    p = manifest_path(d)
    m = json.loads(json.dumps(DEFAULT_MANIFEST))   # deep copy
    m['name'] = os.path.basename(d)
    if os.path.isfile(p):
        try:
            with open(p, 'r', encoding='utf-8') as f:
                data = json.load(f)
            if isinstance(data, dict):
                for k, v in data.items():
                    m[k] = v
        except Exception as e:
            sys.stderr.write('project.json 解析失败：%s\n' % e)
    # 补齐字段
    win = m.get('window') or {}
    for k, v in DEFAULT_MANIFEST['window'].items():
        win.setdefault(k, v)
    m['window'] = win
    for key in ('background', 'splash'):
        obj = m.get(key) or {}
        for k, v in DEFAULT_MANIFEST[key].items():
            obj.setdefault(k, v)
        m[key] = obj
    if not isinstance(m.get('files'), list):
        m['files'] = []

    # ---- 老项目迁移：扁平的 actors -> 节点树 ----
    old_actors = m.pop('actors', None)
    if not isinstance(m.get('nodes'), list):
        m['nodes'] = []
    if isinstance(old_actors, list) and not m['nodes']:
        for a in old_actors:
            if not isinstance(a, dict):
                continue
            n = {'type': 'actor', 'name': a.get('name', '')}
            for k in ('x', 'y', 'z', 'speed', 'visible', 'solid', 'tag', 'image', 'script'):
                if k in a:
                    n[k] = a[k]
            if a.get('solid'):
                n['shapes'] = [{'name': 'body', 'kind': 'rect', 'w': 32, 'h': 32}]
            m['nodes'].append(n)
    m['nodes'] = [_norm_node(n) for n in m['nodes'] if isinstance(n, dict)]

    # 目录里存在但清单没登记的脚本，自动补进来
    known = set()
    for f in m['files']:
        if isinstance(f, dict):
            known.add(f.get('path'))
    for base, dirs, files in os.walk(d):
        dirs[:] = [x for x in dirs if not x.startswith('.') and x not in ('build', 'dist')]
        for name in sorted(files):
            if not name.endswith('.ggs'):
                continue
            rel = os.path.relpath(os.path.join(base, name), d).replace('\\', '/')
            if rel not in known:
                m['files'].append({'path': rel, 'actor': '', 'bc': ''})
    if not m['files']:
        m['files'].append({'path': 'main.ggs', 'actor': '', 'bc': ''})
    for f in m['files']:
        f.setdefault('actor', '')
        f.setdefault('bc', '')
    # 场景文件列表（编辑器用来展示）
    m['sceneNames'] = list_scenes(d)
    return m


def list_scenes(d):
    out = []
    sd = os.path.join(d, 'scenes')
    if os.path.isdir(sd):
        for name in sorted(os.listdir(sd)):
            if name.endswith('.scene'):
                out.append(name[:-6])
    return out


def read_scene(d, name):
    rel = safe_rel('scenes/%s.scene' % name)
    if not rel:
        return None
    full = os.path.join(d, rel)
    if not os.path.isfile(full):
        return None
    with open(full, 'r', encoding='utf-8') as f:
        data = json.load(f)
    data.setdefault('name', name)
    data['nodes'] = [_norm_node(x) for x in data.get('nodes', []) if isinstance(x, dict)]
    return data


def write_scene(d, name, data):
    rel = safe_rel('scenes/%s.scene' % name)
    if not rel:
        return False
    full = os.path.join(d, rel)
    parent = os.path.dirname(full)
    if parent and not os.path.isdir(parent):
        os.makedirs(parent)
    with open(full, 'w', encoding='utf-8') as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
        f.write('\n')
    return True


def write_manifest(d, m):
    out = dict(m)
    out.pop('sceneNames', None)     # 这是给界面看的派生字段，不写进文件
    with open(manifest_path(d), 'w', encoding='utf-8') as f:
        json.dump(out, f, ensure_ascii=False, indent=2)
        f.write('\n')


# ---------------------------------------------------------------- 节点树操作
def _clone_node(n):
    """深拷贝一个节点，给里面每个 id 重新编号"""
    out = json.loads(json.dumps(n))
    out['id'] = _new_id('n')
    # 碰撞箱也要重新编号，否则复制出来的节点会和原节点共用箱 id
    out['shapes'] = []
    for s in n.get('shapes', []):
        s2 = _norm_shape(s)
        s2['id'] = _new_id('s')
        out['shapes'].append(s2)
    out['children'] = [_clone_node(c) for c in out.get('children', [])]
    return out


def apply_node_op(doc, body, files=None):
    """在 doc['nodes'] 上执行一次节点操作。

    doc 可以是 project.json 的清单，也可以是场景文件，两者结构一样。
    files 只有项目根节点树才传：用来同步「脚本 ↔ 节点」的绑定表。
    返回 {'ok':True,...} 或 {'error':...}。
    """
    nodes = doc.setdefault('nodes', [])
    op = body.get('op')
    node = body.get('node') or {}
    node_id = body.get('nodeId') or node.get('id') or ''
    parent_id = body.get('parentId') or ''

    def sync_script_path(new_name, path):
        """把脚本绑到某个节点名下（场景文件没有 files 表，跳过）"""
        if files is None or not path:
            return
        hit = False
        for f in files:
            if f.get('path') == path:
                # 这个文件已经绑了多个节点（files[].actors）：并进去，别覆盖掉整组
                acts = f.get('actors')
                if isinstance(acts, list) and acts:
                    if new_name and new_name not in acts:
                        acts.append(new_name)
                    f['actor'] = ''
                else:
                    f['actor'] = new_name
                hit = True
        if not hit:
            files.append({'path': path, 'actor': new_name, 'bc': ''})

    if op == 'add':
        parent_list, parent_idx = find_node_list(nodes, parent_id) if parent_id else (None, -1)
        if parent_id and parent_idx < 0:
            return {'error': '找不到父节点'}
        siblings = parent_list[parent_idx].setdefault('children', []) if parent_id else nodes
        name = (node.get('name') or '').strip() or 'node'
        # 同一父节点下重名自动加序号
        names = set(x.get('name') for x in siblings)
        base, k = name, 2
        while name in names:
            name = '%s%d' % (base, k)
            k += 1
        node = dict(node)
        node['name'] = name
        node['id'] = node.get('id') or _new_id('n')
        newnode = _norm_node(node)
        siblings.append(newnode)
        sync_script_path(name, newnode.get('script'))
        return {'ok': True, 'id': newnode['id']}

    if op == 'update':
        entry = find_node_entry(nodes, node_id)
        if not entry:
            return {'error': '找不到节点'}
        target = entry['node']
        old_name = target.get('name')
        old_script = target.get('script')
        for k, v in node.items():
            if k in ('children', 'id'):
                continue
            target[k] = v
        # 改名时同步脚本绑定表
        if files is not None and target.get('name') != old_name:
            for f in files:
                if f.get('actor') == old_name:
                    f['actor'] = target.get('name')
        if files is not None and target.get('script') != old_script:
            for f in files:
                if f.get('actor') == target.get('name'):
                    f['actor'] = ''
            sync_script_path(target.get('name'), target.get('script'))
        return {'ok': True, 'id': target.get('id')}

    if op == 'delete':
        lst, idx = find_node_list(nodes, node_id)
        if idx >= 0:
            gone = lst[idx]
            if files is not None:
                for e in walk_nodes([gone]):
                    if e['node'].get('script'):
                        for f in files:
                            if f.get('actor') == e['node'].get('name'):
                                f['actor'] = ''
            del lst[idx]
        return {'ok': True}

    if op == 'duplicate':
        lst, idx = find_node_list(nodes, node_id)
        if idx < 0:
            return {'error': '找不到节点'}
        copy = _clone_node(lst[idx])
        names = set(x.get('name') for x in lst)
        base, k = copy.get('name') or 'node', 2
        while copy.get('name') in names:
            copy['name'] = '%s%d' % (base, k)
            k += 1
        copy['script'] = ''      # 复制出来的节点不抢原脚本
        lst.insert(idx + 1, copy)
        return {'ok': True, 'id': copy['id']}

    if op == 'reparent':
        lst, idx = find_node_list(nodes, node_id)
        if idx < 0:
            return {'error': '找不到节点'}
        # 不能挂到自己的子孙下面，否则树会成环
        if parent_id:
            for e in walk_nodes([lst[idx]]):
                if e['node'].get('id') == parent_id:
                    return {'error': '不能把节点挂到它自己的子节点下'}
        moved = lst.pop(idx)
        if parent_id:
            plist, pidx = find_node_list(nodes, parent_id)
            if pidx < 0:
                lst.insert(idx, moved)
                return {'error': '找不到父节点'}
            plist[pidx].setdefault('children', []).append(moved)
        else:
            nodes.append(moved)
        return {'ok': True}

    if op == 'shape':
        # 碰撞箱增删改：直接在节点上编辑 shapes 数组
        entry = find_node_entry(nodes, node_id)
        if not entry:
            return {'error': '找不到节点'}
        target = entry['node']
        shapes = target.setdefault('shapes', [])
        sub = body.get('shapeOp') or 'update'
        sid = body.get('shapeId') or ''
        shape = body.get('shape') or {}
        if sub == 'add':
            sh = _norm_shape(shape)
            if not shape.get('name'):
                sh['name'] = 'body%d' % (len(shapes) + 1)
            shapes.append(sh)
            return {'ok': True, 'shapeId': sh['id']}
        idx = -1
        for i, s in enumerate(shapes):
            if s.get('id') == sid:
                idx = i
        if idx < 0:
            return {'error': '找不到碰撞箱'}
        if sub == 'delete':
            del shapes[idx]
            return {'ok': True}
        for k, v in shape.items():
            if k == 'id':
                continue
            shapes[idx][k] = v
        return {'ok': True, 'shapeId': sid}

    return {'error': '未知操作'}


# ---------------------------------------------------------------- Git
def git_cmd(args, cwd):
    return ['git', '-c', 'core.quotepath=false',
            '-c', 'user.name=GoGame Studio',
            '-c', 'user.email=gogame@local'] + args


def git_available():
    try:
        rc, out = run_capture(['git', '--version'], None, 10)
        return rc == 0
    except Exception:
        return False


def git_run(d, args, timeout=30):
    rc, out = run_capture(git_cmd(args, d), d, timeout)
    return rc, out.strip()


def git_status(d):
    info = {'ok': True, 'repo': os.path.isdir(os.path.join(d, '.git')), 'files': [],
            'branch': '', 'log': [], 'message': ''}
    if not info['repo']:
        info['message'] = '还不是 Git 仓库'
        return info
    rc, out = git_run(d, ['status', '--porcelain'])
    if rc == 0:
        for line in out.splitlines():
            if not line.strip():
                continue
            code = line[:2].strip() or '?'
            path = line[3:].strip()
            info['files'].append({'code': code, 'path': path})
    rc, out = git_run(d, ['rev-parse', '--abbrev-ref', 'HEAD'])
    if rc == 0:
        info['branch'] = out.splitlines()[0] if out else ''
    rc, out = git_run(d, ['log', '--oneline', '-15', '--no-decorate'])
    if rc == 0:
        for line in out.splitlines():
            parts = line.split(' ', 1)
            if len(parts) == 2:
                info['log'].append({'hash': parts[0], 'subject': parts[1]})
    return info


GITIGNORE = """# GoGame Studio
build/
dist/
*.exe
*.ggb
ggsave.txt
__pycache__/
"""


# ---------------------------------------------------------------- 静态文件 / JSON
class Handler(BaseHTTPRequestHandler):
    server_version = 'GoGameStudio/2.0'

    def log_message(self, fmt, *args):
        pass

    def _send(self, code, body, ctype='application/json; charset=utf-8'):
        if isinstance(body, str):
            body = body.encode('utf-8')
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        try:
            self.wfile.write(body)
        except Exception:
            pass

    def _json(self, obj, code=200):
        self._send(code, json.dumps(obj, ensure_ascii=False))

    def _read_json(self):
        try:
            n = int(self.headers.get('Content-Length', '0'))
        except Exception:
            n = 0
        if n <= 0:
            return {}
        raw = self.rfile.read(n)
        # 有些老客户端（或 Windows 命令行）按本地代码页发字节，这里多试几种编码
        for enc in ('utf-8-sig', 'utf-8', 'gbk'):
            try:
                return json.loads(raw.decode(enc))
            except Exception:
                continue
        return {}

    # ---------------- GET ----------------
    def do_GET(self):
        path = self.path.split('?')[0]
        query = {}
        if '?' in self.path:
            for kv in self.path.split('?', 1)[1].split('&'):
                if '=' in kv:
                    k, v = kv.split('=', 1)
                    query[k] = urllib.parse.unquote(v)

        if path == '/api/projects':
            ensure_dirs()
            out = []
            for name in sorted(os.listdir(PROJECTS)):
                d = os.path.join(PROJECTS, name)
                if not os.path.isdir(d) or name.startswith('.'):
                    continue
                m = read_manifest(d)
                scripts = [f['path'] for f in m['files']]
                out.append({'name': name, 'hasMain': os.path.isfile(os.path.join(d, 'main.ggs')),
                            'scripts': len(scripts), 'actors': count_nodes(m['nodes']),
                            'mtime': int(os.path.getmtime(d)), 'external': False})
            # 外部项目（磁盘上别的位置）：只列还存在的
            for key, ap in list(EXTERNAL.items()):
                if not os.path.isdir(ap):
                    continue
                try:
                    m = read_manifest(ap)
                    out.append({'name': key, 'label': os.path.basename(ap.rstrip('\\/')) or ap,
                                'path': ap, 'hasMain': os.path.isfile(os.path.join(ap, 'main.ggs')),
                                'scripts': len(m['files']), 'actors': count_nodes(m['nodes']),
                                'mtime': int(os.path.getmtime(ap)), 'external': True})
                except Exception:
                    continue
            return self._json(out)

        if path == '/api/fslist':
            raw = (query.get('path') or '').strip()
            if not raw:
                return self._json({'path': '', 'parent': None, 'dirs': [], 'drives': list_drives()})
            ap = os.path.abspath(raw)
            if not os.path.isdir(ap):
                return self._json({'error': '目录不存在：' + ap}, 404)
            dirs = []
            try:
                for nm in sorted(os.listdir(ap), key=lambda s: s.lower()):
                    fp = os.path.join(ap, nm)
                    if nm.startswith('.') or nm.startswith('$') or not os.path.isdir(fp):
                        continue
                    dirs.append({'name': nm, 'path': fp, 'isProject': looks_like_project(fp)})
            except OSError as e:
                return self._json({'error': '读不了这个目录：%s' % e}, 403)
            parent = os.path.dirname(ap.rstrip('\\/'))
            if not parent or parent == ap or len(ap.rstrip('\\/')) <= 2:
                parent = None
            return self._json({'path': ap, 'parent': parent, 'dirs': dirs,
                               'isProject': looks_like_project(ap)})

        if path == '/api/manifest':
            d = resolve_project(query.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            return self._json(read_manifest(d))

        if path == '/api/scene':
            d = resolve_project(query.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            name = (query.get('name') or '').strip()
            sc = read_scene(d, name) if name else None
            if sc is None:
                return self._json({'error': '场景不存在'}, 404)
            return self._json(sc)

        if path == '/api/scenes':
            d = resolve_project(query.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            return self._json(list_scenes(d))

        if path == '/api/files':
            d = resolve_project(query.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            return self._json(project_files(d))

        if path == '/api/file':
            d = resolve_project(query.get('project'))
            rel = safe_rel(query.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            full = os.path.join(d, rel)
            if not os.path.isfile(full):
                return self._json({'error': '文件不存在'}, 404)
            with open(full, 'rb') as f:
                data = f.read()
            ext = os.path.splitext(full)[1].lower()
            if ext in TEXT_EXT or ext == '':
                return self._json({'content': data.decode('utf-8', 'replace')})
            ctype = mimetypes.guess_type(full)[0] or 'application/octet-stream'
            return self._send(200, data, ctype)

        if path == '/api/symbols':
            return self._json(player_symbols())

        if path == '/api/ast':
            d = resolve_project(query.get('project'))
            rel = safe_rel(query.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            full = os.path.join(d, rel)
            if not os.path.isfile(full):
                return self._json({'error': '文件不存在'}, 404)
            try:
                st = os.stat(full)
                ckey = (full, st.st_mtime_ns, st.st_size)
                if ckey in AST_CACHE:
                    return self._send(200, AST_CACHE[ckey], 'application/json; charset=utf-8')
                rc, text = run_capture([PLAYER, '--ast', full], None, 20)
                text = text.strip()
            except Exception as e:
                return self._json({'error': str(e)}, 500)
            if text:
                if len(AST_CACHE) > 40:
                    AST_CACHE.clear()
                AST_CACHE[ckey] = text
            return self._send(200, text if text else 'null', 'application/json; charset=utf-8')

        if path == '/api/console':
            since = int(query.get('since', '0'))
            running, code, lines = RUNNER.state()
            return self._json({'running': running, 'exit': code,
                               'lines': lines[since:], 'total': len(lines)})

        if path == '/api/check':
            d = resolve_project(query.get('project'))
            rel = safe_rel(query.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            full = os.path.join(d, rel)
            code, out = run_capture([PLAYER, '--check', full], d, 30)
            return self._json({'ok': code == 0, 'message': out.strip()})

        if path == '/api/git':
            d = resolve_project(query.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            if not git_available():
                return self._json({'ok': False, 'repo': False, 'message': '没有找到 git，请先安装 Git'})
            return self._json(git_status(d))

        if path == '/api/net/search':
            q = query.get('q', '').strip()
            if not q:
                return self._json({'ok': True, 'items': []})
            return self._json(net_search(q))

        if path == '/api/shot':
            d = resolve_project(query.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            res = make_shot(d)
            if not res.get('ok'):
                return self._json({'error': res.get('message', '截图失败')}, 500)
            with open(res['file'], 'rb') as f:
                data = f.read()
            return self._send(200, data, 'image/png')

        if path == '/api/debug':
            info = {'player': PLAYER, 'exists': os.path.isfile(PLAYER),
                    'git': git_available(), 'cwd': os.getcwd()}
            return self._json(info)

        if path.startswith('/web/') or path == '/' or path.startswith('/css') or path.startswith('/js') \
                or path.startswith('/vendor') or path == '/favicon.ico':
            self.serve_static(path)
            return

        self._json({'error': 'not found'}, 404)

    def serve_static(self, path):
        if path == '/':
            path = '/index.html'
        if path == '/favicon.ico':
            self._send(404, b'', 'image/x-icon')
            return
        rel = path.lstrip('/')
        full = os.path.join(WEB, rel.replace('/', os.sep))
        full = os.path.abspath(full)
        if not full.startswith(os.path.abspath(WEB)) or not os.path.isfile(full):
            self._send(404, 'not found', 'text/plain; charset=utf-8')
            return
        with open(full, 'rb') as f:
            data = f.read()
        ctype = mimetypes.guess_type(full)[0] or 'application/octet-stream'
        if ctype.startswith('text/') or ctype in ('application/javascript', 'application/json'):
            ctype += '; charset=utf-8'
        self._send(200, data, ctype)

    # ---------------- POST ----------------
    def do_POST(self):
        path = self.path.split('?')[0]
        body = self._read_json()

        if path == '/api/save':
            d = resolve_project(body.get('project'))
            rel = safe_rel(body.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            full = os.path.join(d, rel)
            parent = os.path.dirname(full)
            if parent and not os.path.isdir(parent):
                os.makedirs(parent)
            with open(full, 'wb') as f:
                f.write(body.get('content', '').encode('utf-8'))
            return self._json({'ok': True})

        if path == '/api/manifest':
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            m = body.get('manifest')
            if not isinstance(m, dict):
                return self._json({'error': '清单格式错误'}, 400)
            write_manifest(d, m)
            return self._json({'ok': True})

        if path in ('/api/node', '/api/actor'):
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            scene = (body.get('scene') or '').strip()
            if scene:
                # 编辑的是某个场景文件里的节点树
                sdoc = read_scene(d, scene)
                if sdoc is None:
                    return self._json({'error': '场景不存在'}, 404)
                res = apply_node_op(sdoc, body)
                if res.get('error'):
                    return self._json(res, 400)
                write_scene(d, scene, sdoc)
                res['nodes'] = sdoc['nodes']
                return self._json(res)
            m = read_manifest(d)
            res = apply_node_op(m, body, m.get('files'))
            if res.get('error'):
                return self._json(res, 400)
            write_manifest(d, m)
            res['manifest'] = m
            res['nodes'] = m['nodes']
            return self._json(res)

        if path == '/api/scene':
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            name = (body.get('name') or '').strip()
            if not name:
                return self._json({'error': '场景名不能为空'}, 400)
            op = body.get('op') or 'save'
            if op == 'delete':
                full = os.path.join(d, 'scenes', name + '.scene')
                if os.path.isfile(full):
                    os.remove(full)
                # 启动场景没了就清掉，免得运行时找不到
                m = read_manifest(d)
                if m.get('startScene') == name:
                    m['startScene'] = ''
                    write_manifest(d, m)
                return self._json({'ok': True})
            if op == 'create':
                if read_scene(d, name) is not None:
                    return self._json({'error': '场景已存在'}, 400)
                nodes = (body.get('scene') or {}).get('nodes') or []
                write_scene(d, name, {'name': name, 'nodes': [_norm_node(x) for x in nodes]})
                return self._json({'ok': True, 'name': name})
            if op == 'duplicate':
                src = (body.get('from') or '').strip()
                sdoc = read_scene(d, src) if src else None
                if sdoc is None:
                    return self._json({'error': '源场景不存在'}, 400)
                if read_scene(d, name) is not None:
                    return self._json({'error': '场景已存在'}, 400)
                sdoc['name'] = name
                write_scene(d, name, sdoc)
                return self._json({'ok': True, 'name': name})
            if op == 'rename':
                src = (body.get('from') or '').strip()
                if not src or read_scene(d, src) is None:
                    return self._json({'error': '源场景不存在'}, 400)
                if read_scene(d, name) is not None:
                    return self._json({'error': '场景已存在'}, 400)
                sdoc = read_scene(d, src)
                sdoc['name'] = name
                write_scene(d, name, sdoc)
                os.remove(os.path.join(d, 'scenes', src + '.scene'))
                m = read_manifest(d)
                if m.get('startScene') == src:
                    m['startScene'] = name
                    write_manifest(d, m)
                return self._json({'ok': True, 'name': name})
            scene = body.get('scene') or {}
            write_scene(d, name, {'name': name, 'nodes': scene.get('nodes', [])})
            return self._json({'ok': True})

        if path == '/api/newproject':
            ensure_dirs()
            name = (body.get('name') or '').strip()
            name = ''.join(c for c in name if c not in '\\/:*?"<>|').strip()
            if not name:
                return self._json({'error': '项目名不能为空'}, 400)
            base = (body.get('dir') or '').strip()
            if base:
                base = os.path.abspath(base)
                if not os.path.isdir(base):
                    return self._json({'error': '目标文件夹不存在：' + base}, 400)
                d = os.path.join(base, name)
            else:
                d = os.path.join(PROJECTS, name)
            if os.path.isdir(d):
                return self._json({'error': '项目已存在'}, 400)
            os.makedirs(d)
            tpl = body.get('template', 'empty')
            files = TEMPLATES.get(tpl, TEMPLATES['empty'])
            for rel, content in files.items():
                full = os.path.join(d, rel)
                parent = os.path.dirname(full)
                if parent and not os.path.isdir(parent):
                    os.makedirs(parent)
                with open(full, 'w', encoding='utf-8') as f:
                    f.write(content)
            if tpl in ('player', 'platform', 'multifile'):
                for src in ('hero.png', 'coin.png', 'coin.wav', 'bg.png', 'jump.wav'):
                    sp = os.path.join(GAME_ROOT, 'assets', src)
                    if os.path.isfile(sp):
                        with open(sp, 'rb') as fi:
                            data = fi.read()
                        with open(os.path.join(d, src), 'wb') as fo:
                            fo.write(data)
            m = read_manifest(d)
            m['name'] = name
            m['window']['title'] = name
            write_manifest(d, m)
            return self._json({'ok': True, 'name': project_key(d), 'path': d})

        if path == '/api/attach':
            # 打开磁盘上任意位置的项目
            raw = (body.get('path') or '').strip().strip('"')
            if not raw:
                return self._json({'error': '路径不能为空'}, 400)
            ap = os.path.abspath(raw)
            if not os.path.isdir(ap):
                return self._json({'error': '这文件夹不存在：' + ap}, 404)
            if not looks_like_project(ap):
                return self._json({'error': '这文件夹里没有 project.json 或 main.ggs，不像 GoGame 项目'}, 400)
            key = project_key(ap)
            return self._json({'ok': True, 'project': key, 'path': ap,
                               'name': os.path.basename(ap.rstrip('\\/')) or ap})

        if path == '/api/detach':
            # 只是从列表里拿掉，不删磁盘上的东西
            key = (body.get('project') or '').strip()
            if key in EXTERNAL:
                EXTERNAL.pop(key, None)
                save_external(EXTERNAL)
                return self._json({'ok': True})
            return self._json({'error': '只有外部项目才能移出列表'}, 400)

        if path == '/api/deletefile':
            d = resolve_project(body.get('project'))
            rel = safe_rel(body.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            full = os.path.join(d, rel)
            if os.path.isfile(full):
                os.remove(full)
                if rel.endswith('.ggs'):
                    m = read_manifest(d)
                    m['files'] = [f for f in m['files'] if f['path'] != rel]
                    for e in walk_nodes(m['nodes']):
                        if e['node'].get('script') == rel:
                            e['node']['script'] = ''
                    write_manifest(d, m)
                return self._json({'ok': True})
            return self._json({'error': '文件不存在'}, 404)

        if path == '/api/renamefile':
            d = resolve_project(body.get('project'))
            old = safe_rel(body.get('from'))
            new = safe_rel(body.get('to'))
            if not d or not old or not new:
                return self._json({'error': '参数错误'}, 400)
            a = os.path.join(d, old)
            b = os.path.join(d, new)
            if not os.path.isfile(a):
                return self._json({'error': '文件不存在'}, 404)
            if os.path.exists(b):
                return self._json({'error': '目标已存在'}, 400)
            os.rename(a, b)
            if old.endswith('.ggs'):
                m = read_manifest(d)
                for f in m['files']:
                    if f['path'] == old:
                        f['path'] = new
                # 节点上的 script 引用要跟着改（1.0 的 actors 已在 read_manifest 里迁移掉）
                for x in m.get('nodes', []):
                    if isinstance(x, dict) and x.get('script') == old:
                        x['script'] = new
                write_manifest(d, m)
            return self._json({'ok': True})

        if path == '/api/newfile':
            d = resolve_project(body.get('project'))
            rel = safe_rel(body.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            full = os.path.join(d, rel)
            if os.path.exists(full):
                return self._json({'error': '文件已存在'}, 400)
            parent = os.path.dirname(full)
            if parent and not os.path.isdir(parent):
                os.makedirs(parent)
            with open(full, 'w', encoding='utf-8') as f:
                f.write(body.get('content', ''))
            if rel.endswith('.ggs'):
                m = read_manifest(d)
                if not any(f['path'] == rel for f in m['files']):
                    m['files'].append({'path': rel, 'actor': body.get('actor', ''), 'bc': ''})
                    write_manifest(d, m)
            return self._json({'ok': True})

        if path == '/api/upload':
            d = resolve_project(body.get('project'))
            rel = safe_rel(body.get('path'))
            if not d or not rel:
                return self._json({'error': '参数错误'}, 400)
            try:
                data = base64.b64decode(body.get('data', ''))
            except Exception:
                return self._json({'error': '数据错误'}, 400)
            full = os.path.join(d, rel)
            parent = os.path.dirname(full)
            if parent and not os.path.isdir(parent):
                os.makedirs(parent)
            with open(full, 'wb') as f:
                f.write(data)
            return self._json({'ok': True})

        if path == '/api/run':
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            only = safe_rel(body.get('path'))
            if only and body.get('single'):
                full = os.path.join(d, only)
                if not os.path.isfile(full):
                    return self._json({'error': '找不到文件 %s' % only}, 400)
                RUNNER.start([PLAYER, '--run', full], d)
            else:
                RUNNER.start([PLAYER, '--run', d], d)
            return self._json({'ok': True})

        if path == '/api/stop':
            RUNNER.stop()
            return self._json({'ok': True})

        if path == '/api/export':
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            m = read_manifest(d)
            name = (body.get('name') or m.get('name') or 'game').strip()
            name = ''.join(c for c in name if c not in '\\/:*?"<>|') or 'game'
            mode = body.get('mode') or 'single'
            # 是否保留黑色控制台窗口：None 表示按 project.json 的 console 字段
            console = body.get('console')
            if console is None:
                console = m.get('console', True)
            cflag = '1' if console else '0'
            if mode == 'folder':
                out = os.path.join(d, 'dist', name)
                code, msg = run_capture([PLAYER, '--export-folder', out, d, cflag], d, 180)
                ok = code == 0 and os.path.isdir(out)
                files = []
                size = 0
                if ok:
                    for f in sorted(os.listdir(out)):
                        fp = os.path.join(out, f)
                        if os.path.isfile(fp):
                            sz = os.path.getsize(fp)
                            size += sz
                            files.append({'name': f, 'size': sz})
                return self._json({'ok': ok, 'message': msg.strip(), 'mode': 'folder',
                                   'dir': os.path.relpath(out, GAME_ROOT).replace('\\', '/'),
                                   'files': files, 'size': size})
            if mode == 'ggp':
                # 项目包：一个独立文件，谁有 ggplayer.exe 谁就能跑（含 ESP32 移植版）
                if not name.lower().endswith('.ggp'):
                    name += '.ggp'
                out = os.path.join(d, 'dist', name)
                if not os.path.isdir(os.path.dirname(out)):
                    os.makedirs(os.path.dirname(out))
                code, msg = run_capture([PLAYER, '--export-ggp', out, d, '1' if m.get('encrypt', True) else '0'], d, 180)
                ok = code == 0 and os.path.isfile(out)
                size = os.path.getsize(out) if ok else 0
                return self._json({'ok': ok, 'message': msg.strip(), 'mode': 'ggp',
                                   'file': 'dist/' + name, 'size': size,
                                   'abs': out})
            if mode == 'apk':
                # Android 安装包：先导出 .ggp，再交给 tools/build_apk.py 走 NDK + aapt2 + apksigner
                # 桌面上显示的名字：优先开场文字（一般就是中文游戏名），其次窗口标题
                label = (m.get('splash') or {}).get('text') or (m.get('window') or {}).get('title') or name
                if not name.lower().endswith('.apk'):
                    name += '.apk'
                out = os.path.join(d, 'dist', name)
                if not os.path.isdir(os.path.dirname(out)):
                    os.makedirs(os.path.dirname(out))
                script = os.path.join(GAME_ROOT, 'tools', 'build_apk.py')
                code, msg = run_capture([sys.executable, script, d, out, label], d, 1200)
                ok = code == 0 and os.path.isfile(out)
                size = os.path.getsize(out) if ok else 0
                if ok:
                    msg = '已生成 %s（%.1f MB），传手机安装即可运行' % (name, size / 1048576.0)
                return self._json({'ok': ok, 'message': msg.strip(), 'mode': 'apk',
                                   'file': 'dist/' + name, 'size': size, 'abs': out})
            if not name.lower().endswith('.exe'):
                name += '.exe'
            out = os.path.join(d, name)
            code, msg = run_capture([PLAYER, '--export', out, d, cflag], d, 180)
            ok = code == 0 and os.path.isfile(out)
            size = os.path.getsize(out) if ok else 0
            return self._json({'ok': ok, 'message': msg.strip(), 'mode': 'single',
                               'file': name, 'size': size})

        if path == '/api/openfolder':
            d = resolve_project(body.get('project'))
            if d:
                target = d
                sub = safe_rel(body.get('sub'))
                if sub:
                    cand = os.path.join(d, sub)
                    if os.path.isdir(cand):
                        target = cand
                try:
                    os.startfile(target)
                except Exception:
                    pass
            return self._json({'ok': True})

        if path == '/api/git':
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            if not git_available():
                return self._json({'ok': False, 'message': '没有找到 git，请先安装 Git'})
            op = body.get('op')
            if op == 'init':
                rc, out = git_run(d, ['init'])
                if rc == 0:
                    with open(os.path.join(d, '.gitignore'), 'w', encoding='utf-8') as f:
                        f.write(GITIGNORE)
                return self._json({'ok': rc == 0, 'message': out or '仓库已创建'})
            if op == 'commit':
                msg = (body.get('message') or '').strip() or '更新 %s' % time.strftime('%Y-%m-%d %H:%M')
                git_run(d, ['add', '-A'])
                rc, out = git_run(d, ['commit', '-m', msg])
                if rc != 0 and ('nothing to commit' in out or '无文件要提交' in out or '没有要提交' in out):
                    return self._json({'ok': True, 'message': '没有需要提交的改动'})
                return self._json({'ok': rc == 0, 'message': out})
            if op == 'pull':
                rc, out = git_run(d, ['pull', '--ff-only'], 120)
                return self._json({'ok': rc == 0, 'message': out})
            if op == 'push':
                rc, out = git_run(d, ['push'], 120)
                return self._json({'ok': rc == 0, 'message': out})
            if op == 'remote':
                url = (body.get('url') or '').strip()
                rc, out = git_run(d, ['remote', 'add', 'origin', url] if url else ['remote', '-v'])
                return self._json({'ok': rc == 0, 'message': out})
            if op == 'checkout':
                branch = (body.get('branch') or '').strip()
                if not branch:
                    return self._json({'error': '缺少分支名'}, 400)
                rc, out = git_run(d, ['checkout', branch])
                return self._json({'ok': rc == 0, 'message': out})
            return self._json({'error': '未知 Git 操作'}, 400)

        if path == '/api/net/download':
            d = resolve_project(body.get('project'))
            if not d:
                return self._json({'error': '项目不存在'}, 404)
            url = (body.get('url') or '').strip()
            rel = safe_rel(body.get('path')) or ''
            return self._json(net_download(d, url, rel))

        self._json({'error': 'not found'}, 404)


# ---------------------------------------------------------------- 辅助功能
def project_files(proj_dir):
    items = []
    for base, dirs, files in os.walk(proj_dir):
        dirs[:] = [d for d in dirs if not d.startswith('.') and d not in ('build', 'dist')]
        for f in sorted(files):
            if f.startswith('.'):
                continue
            full = os.path.join(base, f)
            rel = os.path.relpath(full, proj_dir).replace('\\', '/')
            ext = os.path.splitext(f)[1].lower()
            if ext in TEXT_EXT:
                kind = 'text'
            elif ext in IMAGE_EXT:
                kind = 'image'
            elif ext in AUDIO_EXT:
                kind = 'audio'
            else:
                kind = 'other'
            try:
                size = os.path.getsize(full)
            except Exception:
                size = 0
            items.append({'path': rel, 'name': f, 'kind': kind, 'size': size})
    return items


def player_symbols():
    # 缓存按 ggplayer.exe 的 mtime 失效：重新编译引擎后补全和函数库能立刻看到新函数，
    # 不用重启编辑器
    try:
        stamp = os.path.getmtime(PLAYER)
    except OSError:
        stamp = 0
    if SYMBOLS_CACHE[0] is not None and SYMBOLS_MTIME[0] == stamp:
        return SYMBOLS_CACHE[0]
    try:
        rc, out = run_capture([PLAYER, '--symbols'], None, 30)
        SYMBOLS_CACHE[0] = json.loads(out)
        SYMBOLS_MTIME[0] = stamp
    except Exception:
        SYMBOLS_CACHE[0] = []
    return SYMBOLS_CACHE[0]


def make_shot(d, frames=30):
    """跑 30 帧截一张图，用于编辑器视口里的“看一眼”。按源码 mtime 缓存。"""
    try:
        newest = 0
        for base, dirs, files in os.walk(d):
            dirs[:] = [x for x in dirs if not x.startswith('.') and x not in ('build', 'dist')]
            for f in files:
                if f.endswith(('.ggs', '.json')):
                    newest = max(newest, os.path.getmtime(os.path.join(base, f)))
        key = (d, int(newest))
        cached = SHOT_CACHE.get(key)
        if cached and os.path.isfile(cached) and time.time() - os.path.getmtime(cached) < 20:
            return {'ok': True, 'file': cached}
        tmp = os.path.join(tempfile.gettempdir(), 'ggs_shot_%s.png' %
                           hashlib.md5(d.encode('utf-8')).hexdigest()[:10])
        rc, out = run_capture([PLAYER, '--shot', tmp, str(frames), d], d, 40)
        if rc != 0 or not os.path.isfile(tmp):
            return {'ok': False, 'message': out.strip() or '截图失败'}
        SHOT_CACHE.clear()
        SHOT_CACHE[key] = tmp
        return {'ok': True, 'file': tmp}
    except Exception as e:
        return {'ok': False, 'message': str(e)}


def net_search(q):
    """联网搜索素材：用维基共享资源的公开 API（不用申请 key）"""
    api = 'https://commons.wikimedia.org/w/api.php'
    params = {
        'action': 'query', 'format': 'json', 'generator': 'search',
        'gsrsearch': q, 'gsrnamespace': '6', 'gsrlimit': '16',
        'prop': 'imageinfo', 'iiprop': 'url|mime|size', 'iiurlwidth': '320',
    }
    url = api + '?' + urllib.parse.urlencode(params)
    req = urllib.request.Request(url, headers={
        'User-Agent': 'GoGameStudio/2.0 (local educational game engine)'})
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            data = json.loads(r.read().decode('utf-8'))
    except Exception as e:
        return {'ok': False, 'items': [], 'message': '联网失败：%s' % e}
    pages = ((data.get('query') or {}).get('pages') or {})
    items = []
    for _, p in pages.items():
        ii = (p.get('imageinfo') or [{}])[0]
        mime = ii.get('mime', '')
        if not mime.startswith('image/'):
            continue
        items.append({
            'title': p.get('title', '').replace('File:', ''),
            'thumb': ii.get('thumburl') or ii.get('url'),
            'url': ii.get('url'),
            'width': ii.get('width'), 'height': ii.get('height'),
            'mime': mime,
        })
    return {'ok': True, 'items': items}


def net_download(d, url, rel):
    """把网上的文件下载到项目里（只允许图片/音频/文本，10MB 以内）"""
    if not url.lower().startswith(('http://', 'https://')):
        return {'ok': False, 'message': '只支持 http/https 链接'}
    if not rel:
        name = urllib.parse.unquote(url.split('/')[-1].split('?')[0]) or 'download.bin'
        rel = 'assets/' + name
    ext = os.path.splitext(rel)[1].lower()
    if ext not in DOWNLOAD_EXT:
        return {'ok': False, 'message': '不支持的文件类型：%s' % (ext or '未知')}
    rel = safe_rel(rel)
    if not rel:
        return {'ok': False, 'message': '保存路径不合法'}
    req = urllib.request.Request(url, headers={
        'User-Agent': 'GoGameStudio/2.0 (local educational game engine)'})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            data = r.read(10 * 1024 * 1024 + 1)
    except Exception as e:
        return {'ok': False, 'message': '下载失败：%s' % e}
    if len(data) > 10 * 1024 * 1024:
        return {'ok': False, 'message': '文件超过 10MB，已取消'}
    full = os.path.join(d, rel)
    parent = os.path.dirname(full)
    if parent and not os.path.isdir(parent):
        os.makedirs(parent)
    with open(full, 'wb') as f:
        f.write(data)
    return {'ok': True, 'path': rel, 'size': len(data)}


# ---------------------------------------------------------------- 新建项目模板
TEMPLATES = {
    'empty': {
        'main.ggs': u'''// 新建游戏
setup() {
    createWindow(960, 600, "我的游戏");
}

loop() {
    clear(24, 26, 36);
    uiText("开始写你的游戏吧", 32, 32, 22, 220, 230, 255);
}
''',
    },
    'player': {
        'main.ggs': u'''// 角色移动
setup() {
    createWindow(960, 600, "跑起来");
    setBackground("bg.png");
    bgMode("repeat", 0.6);
    hero = actor("hero.png", 480, 300);
    automove(hero, 260);
}

loop() {
    uiText("用方向键 / WASD 移动", 24, 20, 18, 235, 242, 255);
}
''',
    },
    'platform': {
        'main.ggs': u'''// 背景滚动（角色不动，世界在动）
setup() {
    createWindow(960, 600, "大世界");
    hero = actor("hero.png", 480, 300);
    autobackgroundmove(hero, "bg.png", "repeat", 1.0);
    automove(hero, 300);
}

loop() {
    uiText("坐标 " + int(hero.x) + ", " + int(hero.y), 24, 20, 18, 235, 242, 255);
}
''',
    },
    'multifile': {
        'project.json': u'''{
  "name": "multifile",
  "engine": "1.0.0",
  "window": { "width": 960, "height": 600, "title": "多脚本示例", "fps": 60 },
  "background": { "image": "bg.png", "mode": "repeat" },
  "splash": { "text": "GoGame Studio", "duration": 1.0, "fade": 0.3 },
  "encrypt": true,
  "files": [
    { "path": "main.ggs", "actor": "" },
    { "path": "player.ggs", "actor": "player" },
    { "path": "drifter.ggs", "actor": "drifter" }
  ],
  "actors": [
    { "name": "player", "image": "hero.png", "script": "player.ggs", "x": 300, "y": 300, "speed": 280 },
    { "name": "drifter", "image": "coin.png", "script": "drifter.ggs", "x": 700, "y": 300 }
  ]
}
''',
        'main.ggs': u'''// 主脚本：窗口、背景、HUD（不绑定角色）
setup() {
    setBackground("bg.png");
    bgMode("repeat", 0.5);
}

loop() {
    uiText("每个 .ggs 管一个角色", 24, 18, 20, 235, 242, 255);
    uiText("方向键 / WASD 移动小人", 24, 46, 16, 150, 175, 205);
    uiText("得分 " + getShared("hits", 0), 24, 82, 28, 255, 220, 120);
}
''',
        'player.ggs': u'''// 玩家脚本：me 就是清单里绑定的 player
setup() {
    automove(me, 280);
}

loop() {
    automove(me, 280);
    let coin = findActor("drifter");
    if (coin) {
        if (collide(me, coin)) {
            setShared("hits", getShared("hits", 0) + 1);
            sound("jump.wav");
            me.x = 300;
            me.y = 300;
        }
    }
}
''',
        'drifter.ggs': u'''// 金币脚本：只管自己绕圈
let t = 0;
let cx = 700;
let cy = 300;

setup() {
    cx = me.x;
    cy = me.y;
}

loop() {
    t = t + dt();
    me.x = cx + cos(t * 1.6) * 120;
    me.y = cy + sin(t * 2.2) * 90;
}
''',
    },
}


def port_alive(port):
    import socket
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(0.4)
    try:
        return s.connect_ex(('127.0.0.1', port)) == 0
    except Exception:
        return False
    finally:
        s.close()


def main():
    ensure_dirs()
    if not os.path.isfile(PLAYER):
        sys.stderr.write('找不到引擎：%s\n' % PLAYER)
    if port_alive(PORT):
        print('GoGame Studio 已经在运行： http://127.0.0.1:%d' % PORT)
        return 0
    srv = ThreadingHTTPServer(('127.0.0.1', PORT), Handler)
    print('GoGame Studio 已启动： http://127.0.0.1:%d' % PORT)
    print('（关闭这个窗口就会停止服务）')
    sys.stdout.flush()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == '__main__':
    sys.exit(main())
