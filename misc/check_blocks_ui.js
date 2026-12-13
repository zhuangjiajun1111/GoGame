/* 浏览器里验证积木真实渲染：打开项目 -> 切积木视图 -> 检查错误与渲染结果 */
'use strict';
const { connectPage, get } = require('./cdp.js');

const wait = ms => new Promise(r => setTimeout(r, ms));

(async () => {
  const cdp = await connectPage();
  await cdp.send('Runtime.enable');
  await cdp.send('Log.enable');
  await cdp.send('Network.enable');
  await cdp.send('Network.setCacheDisabled', { cacheDisabled: true });
  await cdp.send('Page.enable');
  await cdp.send('Page.addScriptToEvaluateOnNewDocument', {
    source: 'window.__errs=[];window.addEventListener("error",function(e){window.__errs.push(String(e.message))});' +
      'window.addEventListener("unhandledrejection",function(e){window.__errs.push("rej:"+e.reason)});'
  });
  await cdp.send('Page.reload', { ignoreCache: true });
  await wait(3500);

  const opened = await cdp.eval('(function(){var r=document.querySelector(\'.pl-row[data-p="snake"]\');if(!r)return false;r.click();return true})()');
  await wait(1800);
  const openedFile = await cdp.eval('(function(){var f=document.querySelector(\'.tnode[data-file="snake.ggs"]\');if(!f)return false;f.click();return true})()');
  await wait(1500);
  const switched = await cdp.eval('(function(){var b=document.querySelector(\'[data-mode="blocks"]\');if(!b)return false;b.click();return true})()');
  await wait(5000);

  const info = await cdp.eval(`(function(){
    var ws=document.querySelector('#blocklyDiv');
    var blocks=document.querySelectorAll('#blocklyDiv .blocklyDraggable');
    var texts=Array.prototype.map.call(document.querySelectorAll('#blocklyDiv .blocklyText'),function(e){return e.textContent});
    var raw=texts.filter(function(t){return t.indexOf('原始代码')>=0}).length;
    return {
      openedTitle:(document.querySelector('#projPillName')||{}).textContent||'',
      hostDisplay:(document.querySelector('#blocklyHost')||{}).style.display,
      svgCount:document.querySelectorAll('#blocklyDiv svg.blocklySvg').length,
      blocks:blocks.length,
      rawText:raw,
      hasExpr:!!texts.filter(function(t){return t.indexOf('调用')>=0||t.indexOf('参数')>=0}).length,
      errs:window.__errs||[],
      scriptState:(document.querySelector('#scriptState')||{}).textContent||''
    };
  })()`);
  console.log('打开项目:', opened, '打开脚本:', openedFile, '切积木:', switched);
  console.log(JSON.stringify(info, null, 2));
  await cdp.shot(require('path').join(__dirname, 'blocks_view.png'));

  // 搜索链里的变量名（顶层散语句连成一条链，只看顶层块会漏）
  await cdp.eval(`(function(){var i=document.querySelector('#blockSearch');if(!i)return false;i.value='COLS';
    i.dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',bubbles:true}));return true})()`);
  await wait(600);

  // 点「从代码刷新」，再确认没有异常
  await cdp.eval('(function(){var b=document.querySelector("#btnBlockReload");if(b)b.click();return true})()');
  await wait(2500);
  const after = await cdp.eval('(function(){return {errs:window.__errs||[],blocks:document.querySelectorAll("#blocklyDiv .blocklyDraggable").length}})()');
  console.log('刷新后:', JSON.stringify(after));

  const ok = opened && switched && info.svgCount > 0 && info.blocks > 20 &&
    info.rawText === 0 && info.errs.length === 0 && after.errs.length === 0 && after.blocks > 20;
  console.log(ok ? '\nUI PASS' : '\nUI FAIL');
  process.exit(ok ? 0 : 1);
})().catch(e => { console.error('ERROR', e.message); process.exit(1); });
