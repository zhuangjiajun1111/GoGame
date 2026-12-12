# -*- coding: utf-8 -*-
"""生成编辑器自动化验证用的测试项目。"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECTS = os.path.join(ROOT, 'projects')

DRAGTEST = '''setup() {
    print("A");
    if (true) {
        print("B1");
        print("B2");
    }
    print("C");
}

helper() {
}
'''

RUNTEST = '''setup() {
    print("游戏启动");
    after(0.5, mid);
    after(1.1, bye);
}

mid() {
    print("运行中…");
}

bye() {
    print("正常退出");
    quit();
}
'''


def write(project, name, text):
    d = os.path.join(PROJECTS, project)
    if not os.path.isdir(d):
        os.makedirs(d)
    with open(os.path.join(d, name), 'w', encoding='utf-8') as f:
        f.write(text)
    # 复制示例素材，方便拖拽/运行测试
    for asset in ('hero.png', 'coin.png', 'bg.png', 'bgm.wav', 'coin.wav'):
        src = os.path.join(ROOT, 'assets', asset)
        dst = os.path.join(d, asset)
        if os.path.isfile(src) and not os.path.isfile(dst):
            with open(src, 'rb') as fi, open(dst, 'wb') as fo:
                fo.write(fi.read())


def main():
    write('dragtest', 'main.ggs', DRAGTEST)
    write('runtest2', 'main.ggs', RUNTEST)
    print('测试项目已生成：projects/dragtest, projects/runtest2')


if __name__ == '__main__':
    main()
