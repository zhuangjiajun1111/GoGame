# misc —— 开发验证脚本

这些脚本是我做引擎/编辑器自动化验证时用的，不影响游戏运行，可以整个删掉。

- `cdp.js`：无依赖的 Chrome DevTools Protocol 客户端（Node 22+，用内置 WebSocket）
- `make_test_projects.py`：生成测试用项目（dragtest / runtest2）
- `drag1.js`：积木拖拽落点验证（跨函数、同容器换序、拖进自己身体、调色板拖入、单击参数）
- `run1.js`：运行按钮 + 控制台实时输出 + 退出码
- `check1.js`：语法检查错误行高亮 + 导出 exe + 导出文件可运行
- `newproj.js`：新建项目（模板）、新建文件、视图切换、快速上手
- `apkui.js`：导出菜单的 `.apk` 项、外部项目的「外」标记与移出叉、新建弹窗的文件夹选择

用法：

```bat
:: 1. 启动编辑器服务
启动编辑器.bat

:: 2. 用调试模式开一个 Edge（新窗口，端口 9222）
"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe" --headless=new --remote-debugging-port=9222 http://127.0.0.1:8613/

:: 3. 生成测试项目并跑
python misc\make_test_projects.py
node misc\drag1.js
```

脚本里的坐标是按 1600×1000 视口写的，窗口大小不同时可能需要微调。

`apkui.js` 会自己调 `/api/newproject` 在 `build/exttest` 建个临时项目再登记成外部项目，
跑完记得删掉（它不自动清理，方便你肉眼看界面）。
