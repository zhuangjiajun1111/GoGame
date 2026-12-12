// Monaco worker 入口
// 注意 baseUrl 要指向 vs 的“上一级”：worker 内部按 vs/xxx 找模块
self.MonacoEnvironment = { baseUrl: '/vendor/monaco/' };
importScripts('/vendor/monaco/vs/base/worker/workerMain.js');
