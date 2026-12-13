#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把 GoGame 项目打成 Android APK。

流程（全部用 SDK 的命令行工具，不需要 Gradle / Android Studio）：
  1. ggplayer --export-ggp  ->  游戏包 .ggp
  2. CMake + NDK 编译         ->  lib/arm64-v8a/libggplayer.so（引擎本体，按需增量编译）
  3. aapt2 link              ->  带 AndroidManifest 的空 APK
  4. zipfile 塞进去           ->  lib/…/libggplayer.so + assets/game.ggp
  5. zipalign + apksigner    ->  签好名的 .apk

APK 里没有一行 Java：清单直接把 android.app.NativeActivity 当入口，
系统加载 libggplayer.so 后调用 android_main()。
"""
import os
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLAYER = os.path.join(ROOT, 'engine', 'bin', 'ggplayer.exe')
ANDROID_DIR = os.path.join(ROOT, 'engine', 'android')
BUILD_DIR = os.path.join(ROOT, 'build', 'android')
KEYSTORE = os.path.join(ROOT, 'build', 'gogame-debug.jks')
ABI = 'arm64-v8a'
API = '21'


def find_sdk():
    for env in ('ANDROID_HOME', 'ANDROID_SDK_ROOT'):
        p = os.environ.get(env)
        if p and os.path.isdir(p):
            return p
    for p in ('D:/android-sdk', os.path.expanduser('~/Android/Sdk'),
              'C:/Android/Sdk', os.path.expanduser('~/AppData/Local/Android/Sdk')):
        if os.path.isdir(os.path.join(p, 'build-tools')):
            return p
    return None


def find_jdk():
    """找 JDK 的 bin 目录（keytool / java 都在里面）。
    Android Studio 自带的 jbr 也能用，所以一起找。"""
    cands = []
    for env in ('JAVA_HOME', 'JDK_HOME'):
        p = os.environ.get(env)
        if p:
            cands.append(p)
    if os.name == 'nt':
        for base in ('C:/Program Files/Java', 'C:/Program Files/Eclipse Adoptium',
                     'C:/Program Files/Microsoft', 'C:/Program Files/Android/Android Studio'):
            if not os.path.isdir(base):
                continue
            for name in ('jbr', 'jre'):
                cands.append(os.path.join(base, name))
            for name in sorted(os.listdir(base)):
                cands.append(os.path.join(base, name))
    for p in cands:
        exe = os.path.join(p, 'bin', 'keytool.exe' if os.name == 'nt' else 'keytool')
        if os.path.isfile(exe):
            return os.path.join(p, 'bin')
    return None


def newest(sdk, kind):
    d = os.path.join(sdk, kind)
    if not os.path.isdir(d):
        return None
    items = sorted(os.listdir(d))
    return os.path.join(d, items[-1]) if items else None


def run(cmd, cwd=None, quiet=False):
    if not quiet:
        print('  $', ' '.join(str(c) for c in cmd[:4]), '…' if len(cmd) > 4 else '')
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = p.stdout.decode('utf-8', 'replace')
    if p.returncode != 0:
        sys.stderr.write(out)
        raise SystemExit('命令失败（%d）：%s' % (p.returncode, ' '.join(str(c) for c in cmd)))
    return out


def build_so(sdk, jobs):
    """编译 libggplayer.so，已经编译过且源码没变就直接复用"""
    ndk = newest(sdk, 'ndk')
    if not ndk:
        raise SystemExit('SDK 里没有 NDK，先装：sdkmanager "ndk;27.2.12479018"')
    out_dir = os.path.join(BUILD_DIR, ABI)
    so = os.path.join(out_dir, 'libggplayer.so')
    srcs = []
    for d in (os.path.join(ROOT, 'engine', 'src'), ANDROID_DIR):
        for f in os.listdir(d):
            if f.endswith(('.cpp', '.h')):
                srcs.append(os.path.join(d, f))
    newest_src = max(os.path.getmtime(f) for f in srcs)
    if os.path.isfile(so) and os.path.getmtime(so) > newest_src:
        print('  .so 还是新的，跳过编译')
        return so

    toolchain = os.path.join(ndk, 'build', 'cmake', 'android.toolchain.cmake')
    if not os.path.isdir(out_dir):
        os.makedirs(out_dir)
    run(['cmake', '-S', ANDROID_DIR, '-B', out_dir, '-G', 'Ninja',
         '-DCMAKE_TOOLCHAIN_FILE=' + toolchain,
         '-DCMAKE_BUILD_TYPE=Release',
         '-DANDROID_ABI=' + ABI,
         '-DANDROID_PLATFORM=android-' + API,
         '-DANDROID_STL=c++_static',
         '-DCMAKE_MAKE_PROGRAM=ninja'], quiet=True)
    run(['cmake', '--build', out_dir, '--target', 'ggplayer', '-j', str(jobs)], quiet=True)
    if not os.path.isfile(so):
        raise SystemExit('编译完了却找不到 ' + so)
    return so


def ensure_keystore(jdk_bin):
    if os.path.isfile(KEYSTORE):
        return
    if not os.path.isdir(os.path.dirname(KEYSTORE)):
        os.makedirs(os.path.dirname(KEYSTORE))
    run([os.path.join(jdk_bin, 'keytool'), '-genkeypair', '-v', '-keystore', KEYSTORE, '-alias', 'gogame',
         '-keyalg', 'RSA', '-keysize', '2048', '-validity', '10000',
         '-storepass', 'android', '-keypass', 'android',
         '-dname', 'CN=GoGame, OU=Dev, O=GoGame, L=CN, ST=CN, C=CN'], quiet=True)


def build(project, out_path, title=None, sdk=None, jobs=4, keep=False):
    sdk = sdk or find_sdk()
    if not sdk:
        raise SystemExit('找不到 Android SDK（设 ANDROID_HOME 或放到 D:/android-sdk）')
    bt = newest(sdk, 'build-tools')
    plat = newest(sdk, 'platforms')
    if not bt or not plat:
        raise SystemExit('SDK 里缺 build-tools / platforms')
    aapt2 = os.path.join(bt, 'aapt2.exe' if os.name == 'nt' else 'aapt2')
    zipalign = os.path.join(bt, 'zipalign.exe' if os.name == 'nt' else 'zipalign')
    apksigner = os.path.join(bt, 'lib', 'apksigner.jar')
    android_jar = os.path.join(plat, 'android.jar')

    work = os.path.join(BUILD_DIR, 'work')
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work)

    # 1) 游戏包
    print('[1/5] 导出游戏包…')
    ggp = os.path.join(work, 'game.ggp')
    run([PLAYER, '--export-ggp', ggp, project], quiet=True)
    print('      %.1f KB' % (os.path.getsize(ggp) / 1024.0))

    # 2) .so
    print('[2/5] 编译 libggplayer.so…')
    so = build_so(sdk, jobs)
    print('      %.1f MB' % (os.path.getsize(so) / 1048576.0))

    # 3) 清单 + 空 APK
    print('[3/5] 打包资源…')
    tpl = open(os.path.join(ANDROID_DIR, 'AndroidManifest.xml'), encoding='utf-8').read()
    safe_title = (title or os.path.basename(os.path.abspath(project))) or 'GoGame'
    manifest = os.path.join(work, 'AndroidManifest.xml')
    with open(manifest, 'w', encoding='utf-8') as f:
        f.write(tpl.replace('@GAME_TITLE@', safe_title))
    base_apk = os.path.join(work, 'base.apk')
    run([aapt2, 'link', '-o', base_apk, '--manifest', manifest, '-I', android_jar], quiet=True)

    # 4) 塞进 .so 和游戏包
    with zipfile.ZipFile(base_apk, 'a', zipfile.ZIP_DEFLATED) as z:
        z.write(so, 'lib/%s/libggplayer.so' % ABI)
        z.write(ggp, 'assets/game.ggp')

    # 5) 对齐 + 签名
    print('[4/5] 对齐…')
    aligned = os.path.join(work, 'aligned.apk')
    run([zipalign, '-f', '4', base_apk, aligned], quiet=True)
    print('[5/5] 签名…')
    jdk_bin = find_jdk()
    if not jdk_bin:
        raise SystemExit('找不到 JDK（签名要 java / keytool）。设 JAVA_HOME 或装个 JDK 8+')
    ensure_keystore(jdk_bin)
    java = os.path.join(jdk_bin, 'java')
    if not os.path.isdir(os.path.dirname(os.path.abspath(out_path))):
        os.makedirs(os.path.dirname(os.path.abspath(out_path)))
    if os.path.isfile(out_path):
        os.remove(out_path)
    run([java, '-jar', apksigner, 'sign',
         '--ks', KEYSTORE, '--ks-pass', 'pass:android', '--key-pass', 'pass:android',
         '--ks-key-alias', 'gogame', '--out', out_path, aligned], quiet=True)
    verify = run([java, '-jar', apksigner, 'verify', '--print-certs', out_path], quiet=True)
    if 'Signer #1 certificate DN' not in verify:
        raise SystemExit('签名校验没通过：\n' + verify)
    if not keep:
        shutil.rmtree(work, ignore_errors=True)
    print('OK APK %s（%.1f MB，%s）' % (out_path, os.path.getsize(out_path) / 1048576.0, ABI))
    return out_path


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print('用法：python tools/build_apk.py 项目目录 输出.apk [标题] [--sdk 路径]')
        return 1
    project, out_path = args[0], args[1]
    title = args[2] if len(args) > 2 and not args[2].startswith('--') else None
    sdk = None
    if '--sdk' in args:
        sdk = args[args.index('--sdk') + 1]
    build(project, out_path, title, sdk)
    return 0


if __name__ == '__main__':
    sys.exit(main())
